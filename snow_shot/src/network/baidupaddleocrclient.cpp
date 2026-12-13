#include "snow_shot/network/baidupaddleocrclient.h"
#include "snow_shot/network/communitycloudocrendpoint.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDebug>
#include <QHash>
#include <QHttpMultiPart>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QUrl>

#include <memory>
#include <utility>
#include <QStringList>

namespace snow_shot::network {
namespace {
constexpr int kTimeoutMs = 30000;
// Follow AI Studio's 5s polling guidance; wait at most ten minutes.
constexpr int kPollIntervalMs = 5000;
constexpr int kMaxPolls = 120;
constexpr qsizetype kMaxResultBytes = 8 * 1024 * 1024;
// No quota-query/reset-time endpoint is documented. Remember explicit
// exhaustion briefly in this process only, then allow a fresh server check.
constexpr qint64 kQuotaCooldownMs = 15 * 60 * 1000;
constexpr qsizetype kMaxQuotaEntries = 128;

QHash<QByteArray, QDeadlineTimer>& exhaustedModels() {
    static thread_local QHash<QByteArray, QDeadlineTimer> entries;
    for (auto it = entries.begin(); it != entries.end();) {
        if (it.value().hasExpired())
            it = entries.erase(it);
        else
            ++it;
    }
    return entries;
}

QByteArray quotaKey(const QUrl& endpoint, const QString& token, const QString& model) {
    return QCryptographicHash::hash(endpoint.toEncoded() + '\n' + token.toUtf8() + '\n' +
                                        model.toUtf8(),
                                    QCryptographicHash::Sha256);
}

bool quotaCoolingDown(const QUrl& endpoint, const QString& token, const QString& model) {
    return exhaustedModels().contains(quotaKey(endpoint, token, model));
}

void rememberQuotaExhaustion(const QUrl& endpoint, const QString& token, const QString& model) {
    auto& entries = exhaustedModels();
    if (entries.size() >= kMaxQuotaEntries)
        entries.clear();
    entries.insert(quotaKey(endpoint, token, model), QDeadlineTimer(kQuotaCooldownMs));
}

QString responseError(const QJsonObject& object) {
    const auto data = object.value(QStringLiteral("data")).toObject();
    const QString detail = data.value(QStringLiteral("errorMsg")).toString();
    if (!detail.isEmpty())
        return detail;
    QString message = object.value(QStringLiteral("msg")).toString();
    if (message.isEmpty())
        message = object.value(QStringLiteral("message")).toString();
    return message;
}

QString parseJsonlToMarkdown(const QByteArray& body, QString* error) {
    QStringList parts;
    int pages = 0;
    for (const QByteArray& line : body.split('\n')) {
        if (line.trimmed().isEmpty())
            continue;
        QJsonParseError parseError;
        const QJsonDocument json = QJsonDocument::fromJson(line.trimmed(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !json.isObject()) {
            *error = QCoreApplication::translate("BaiduPaddleOcrClient", "Invalid PaddleOCR JSONL document");
            return {};
        }
        const QJsonObject root = json.object();
        const QJsonObject result = root.value(QStringLiteral("result")).toObject();
        const QJsonArray docPages = result.value(QStringLiteral("layoutParsingResults")).toArray();
        for (const QJsonValue& value : docPages) {
            const QString markdown = value.toObject()
                .value(QStringLiteral("markdown")).toObject()
                .value(QStringLiteral("text")).toString().trimmed();
            if (!markdown.isEmpty()) {
                parts.append(markdown);
                ++pages;
            }
        }
        const QJsonArray ocrPages = result.value(QStringLiteral("ocrResults")).toArray();
        for (const QJsonValue& value : ocrPages) {
            const QJsonArray texts = value.toObject()
                .value(QStringLiteral("prunedResult")).toObject()
                .value(QStringLiteral("rec_texts")).toArray();
            QStringList lines;
            for (const QJsonValue& text : texts) {
                if (text.isString())
                    lines.append(text.toString());
            }
            if (!lines.isEmpty()) {
                parts.append(lines.join(u'\n'));
                ++pages;
            }
        }
    }
    if (!pages)
        *error = QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR JSONL has no recognized text or document Markdown");
    return parts.join(QStringLiteral("\n\n"));
}

QString httpFailure(int status, const QByteArray& body, const QString& networkError) {
    const QJsonObject result = QJsonDocument::fromJson(body).object();
    const int code = result.value(QStringLiteral("code")).toInt(-1);
    // The asynchronous v2 business code is authoritative, not the HTTP status alone.
    if (code == 12001)
        return QCoreApplication::translate("BaiduPaddleOcrClient", "AI Studio daily OCR quota exhausted (12001 / HTTP 403)");
    if (code == 10010)
        return QCoreApplication::translate("BaiduPaddleOcrClient", "AI Studio job queue is full (10010); retry later");
    if (code == 12002)
        return QCoreApplication::translate("BaiduPaddleOcrClient", "AI Studio rate limit (12002 / HTTP 429), retry later");
    if (status == 401 || code == 401)
        return QCoreApplication::translate("BaiduPaddleOcrClient", "AI Studio Access Token rejected (HTTP 401)");
    if (code == 10007)
        return QCoreApplication::translate("BaiduPaddleOcrClient", "AI Studio does not support the selected model (10007)");
    const QString providerError = responseError(result);
    return QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR API failed (HTTP %1, code %2): %3")
        .arg(status).arg(code)
        .arg(!providerError.isEmpty() ? providerError
             : status > 0 ? QCoreApplication::translate("BaiduPaddleOcrClient", "The PaddleOCR service returned an error")
                          : networkError);
}
} // namespace

BaiduPaddleOcrClient::BaiduPaddleOcrClient(QObject* parent) : QObject(parent) {
    m_pollTimer.setSingleShot(true);
    m_pollTimer.setInterval(kPollIntervalMs);
    connect(&m_pollTimer, &QTimer::timeout, this, [this] {
        if (m_jobId.isEmpty())
            submit();
        else
            poll();
    });
}

BaiduPaddleOcrClient::~BaiduPaddleOcrClient() {
    cancel();
}

bool BaiduPaddleOcrClient::acceptableUrl(const QUrl& url) {
    return acceptableCommunityCloudOcrResultUrl(url);
}

void BaiduPaddleOcrClient::cancel() {
    ++m_generation;
    m_pollTimer.stop();
    m_completion = {};
    m_token.clear();
    m_jobId.clear();
    m_pendingPng.clear();
    m_actualModel.clear();
    m_candidates.clear();
    m_submitRetries = 0;
    if (m_reply) {
        auto* reply = m_reply.data();
        m_reply.clear();
        reply->abort();
        reply->deleteLater();
    }
    m_rateLimitRetries = 0;
}

void BaiduPaddleOcrClient::finish(QString markdown, QString error) {
    m_pollTimer.stop();
    if (!m_token.isEmpty())
        error.replace(m_token, QStringLiteral("[redacted]"));
    m_token.clear();
    m_jobId.clear();
    m_pendingPng.clear();
    auto completion = std::move(m_completion);
    m_completion = {};
    if (completion)
        completion(std::move(markdown), std::move(error));
}

void BaiduPaddleOcrClient::requestFinished(
    QNetworkReply* reply, std::function<void(int, QByteArray, QString)> handler) {
    m_reply = reply;
    const quint64 generation = m_generation;
    // Bound both the Qt unread buffer and our accumulated payload. Reject as
    // soon as the limit is exceeded, even when Content-Length is absent.
    reply->setReadBufferSize(64 * 1024);
    auto body = std::make_shared<QByteArray>();
    const auto consume = [reply, body] {
        if (body->size() <= kMaxResultBytes && reply->bytesAvailable() > 0)
            body->append(reply->read(kMaxResultBytes + 1 - body->size()));
        return body->size() <= kMaxResultBytes;
    };
    connect(reply, &QNetworkReply::readyRead, this, [this, reply, generation, consume] {
        if (generation == m_generation && m_completion && !consume())
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, generation, body, consume, handler = std::move(handler)]() mutable {
                reply->deleteLater();
                if (generation != m_generation || !m_completion)
                    return;
                if (m_reply == reply)
                    m_reply.clear();
                if (!consume()) {
                    finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR response exceeds 8 MiB"));
                    return;
                }
                const int status = reply->attribute(
                    QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QString error = reply->error() == QNetworkReply::NoError
                                          ? QString{} : reply->errorString();
                handler(status, std::move(*body), error);
            });
}

void BaiduPaddleOcrClient::recognize(const QImage& image, Options options,
                                     Completion completion) {
    cancel();
    m_completion = std::move(completion);
    m_attempts = 0;
    if (!m_completion)
        return;
    if (image.isNull() || options.accessToken.trimmed().isEmpty()) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "A screenshot and PaddleOCR Access Token are required"));
        return;
    }
    m_automatic = options.model == QStringLiteral("auto");
    m_outputFormat = options.outputFormat;
    if (m_outputFormat != QStringLiteral("markdown") && m_outputFormat != QStringLiteral("text") &&
        m_outputFormat != QStringLiteral("jsonl") && m_outputFormat != QStringLiteral("html")) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "Unsupported PaddleOCR output format"));
        return;
    }
    if (!m_automatic && options.model != QStringLiteral("PP-OCRv6") &&
        options.model != QStringLiteral("PP-StructureV3") &&
        options.model != QStringLiteral("PaddleOCR-VL-1.6")) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "Unsupported PaddleOCR model"));
        return;
    }

    // Structured formats must not silently degrade to unstructured OCR.
    // An explicitly selected OCRv6 still supports plain-text Markdown for
    // legacy/MCP callers; the interactive settings offers text or JSONL.
    if (m_automatic) {
        if (m_outputFormat == QStringLiteral("text") || m_outputFormat == QStringLiteral("jsonl"))
            m_candidates.append(QStringLiteral("PP-OCRv6"));
        m_candidates.append(QStringLiteral("PaddleOCR-VL-1.6"));
        m_candidates.append(QStringLiteral("PP-StructureV3"));
    } else {
        m_candidates.append(options.model);
    }
    m_candidateIndex = 0;
    m_submitRetries = 0;
    const auto endpoint = communityCloudOcrJobsUrl(options.apiUrl);
    if (!endpoint) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR API URL must be HTTPS (or localhost for testing)"));
        return;
    }
    m_endpoint = *endpoint;
    // Loopback fake-server contract tests must not wait five seconds per job.
    m_pollIntervalMs = m_endpoint.scheme() == u"http" ? 10 : kPollIntervalMs;
    m_pollTimer.setInterval(m_pollIntervalMs);
    QByteArray png;
    QBuffer buffer(&png);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG") ||
        png.size() > 15 * 1024 * 1024) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "Unable to prepare PNG image (15 MiB limit)"));
        return;
    }
    m_token = options.accessToken.trimmed();
    m_pendingPng = std::move(png);
    submit();
}

void BaiduPaddleOcrClient::submit() {
    if (!m_completion || m_pendingPng.isEmpty())
        return;
    while (m_automatic && m_candidateIndex < m_candidates.size() &&
           quotaCoolingDown(m_endpoint, m_token, m_candidates.at(m_candidateIndex)))
        ++m_candidateIndex;
    if (m_candidateIndex >= m_candidates.size()) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient",
                                                "All compatible PaddleOCR models reached their daily quota (12001)"));
        return;
    }
    m_actualModel = m_candidates.at(m_candidateIndex);
    auto* multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType);
    QHttpPart modelPart;
    modelPart.setHeader(QNetworkRequest::ContentDispositionHeader,
                        QVariant(QStringLiteral("form-data; name=\"model\"")));
    modelPart.setBody(m_actualModel.toUtf8());
    multipart->append(modelPart);

    // Match the AI Studio v2 local-file examples: optionalPayload is a JSON
    // string in multipart form data, not arbitrary pipeline configuration.
    QJsonObject pipeline{
        {QStringLiteral("useDocOrientationClassify"), false},
        {QStringLiteral("useDocUnwarping"), false},
    };
    pipeline.insert(m_actualModel == QStringLiteral("PP-OCRv6")
                        ? QStringLiteral("useTextlineOrientation")
                        : QStringLiteral("useChartRecognition"),
                    false);
    QHttpPart payloadPart;
    payloadPart.setHeader(QNetworkRequest::ContentDispositionHeader,
                          QVariant(QStringLiteral("form-data; name=\"optionalPayload\"")));
    payloadPart.setBody(QJsonDocument(pipeline).toJson(QJsonDocument::Compact));
    multipart->append(payloadPart);

    QHttpPart imagePart;
    imagePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                        QVariant(QStringLiteral("form-data; name=\"file\"; filename=\"screenshot.png\"")));
    imagePart.setHeader(QNetworkRequest::ContentTypeHeader, QVariant(QStringLiteral("image/png")));
    imagePart.setBody(m_pendingPng);
    multipart->append(imagePart);

    QNetworkRequest request(m_endpoint);
    request.setRawHeader("Authorization", "bearer " + m_token.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(kTimeoutMs);
    auto* reply = m_network.post(request, multipart);
    multipart->setParent(reply);
    requestFinished(reply, [this](int status, QByteArray body, QString error) {
        const QJsonDocument json = QJsonDocument::fromJson(body);
        const QJsonObject object = json.object();
        const int code = object.value(QStringLiteral("code")).toInt(-1);
        // Only explicit pre-admission refusals are safe to resubmit. Never
        // repeat an ambiguous timeout/network failure or a job with an ID.
        const bool refused = object.value(QStringLiteral("data")).toObject()
                                 .value(QStringLiteral("jobId")).toVariant().toString().isEmpty();
        if (refused && code == 12001) {
            rememberQuotaExhaustion(m_endpoint, m_token, m_actualModel);
            if (m_automatic) {
                ++m_candidateIndex;
                m_submitRetries = 0;
                m_pollTimer.start(m_pollIntervalMs);
                return;
            }
        }
        if (refused && (code == 10010 || code == 12002) && m_submitRetries < 3) {
            m_pollTimer.start(m_pollIntervalMs * (1 << m_submitRetries++));
            return;
        }
        if (status < 200 || status >= 300 || !error.isEmpty() || !json.isObject() ||
            (object.contains(QStringLiteral("code")) && code != 0)) {
            finish({}, httpFailure(status, body, error));
            return;
        }
        m_jobId = object.value(QStringLiteral("data")).toObject()
                      .value(QStringLiteral("jobId")).toVariant().toString();
        if (m_jobId.isEmpty()) {
            finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR response has no jobId"));
            return;
        }
        m_pendingPng.clear();
        m_pollTimer.start(m_pollIntervalMs);
    });
}

void BaiduPaddleOcrClient::poll() {
    if (!m_completion)
        return;
    if (++m_attempts > kMaxPolls) {
        finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR job timed out"));
        return;
    }
    QUrl url(m_endpoint.toString() + u'/' +
             QString::fromLatin1(QUrl::toPercentEncoding(m_jobId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "bearer " + m_token.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(kTimeoutMs);
    requestFinished(m_network.get(request), [this](int status, QByteArray body, QString error) {
        if (status < 200 || status >= 300 || !error.isEmpty()) {
            if (QJsonDocument::fromJson(body).object()
                    .value(QStringLiteral("code")).toInt() == 12002 &&
                m_rateLimitRetries++ < 3) {
                m_pollTimer.start(m_pollIntervalMs * (1 << m_rateLimitRetries));
                return;
            }
            finish({}, httpFailure(status, body, error));
            return;
        }
        const QJsonDocument json = QJsonDocument::fromJson(body);
        const QJsonObject object = json.object();
        if (!json.isObject() || (object.contains(QStringLiteral("code")) &&
                                object.value(QStringLiteral("code")).toInt(-1) != 0)) {
            if (object.value(QStringLiteral("code")).toInt() == 12002 &&
                m_rateLimitRetries++ < 3) {
                m_pollTimer.start(m_pollIntervalMs * (1 << m_rateLimitRetries));
                return;
            }
            finish({}, httpFailure(status, body, {}));
            return;
        }
        // AI Studio's state names are exact ASCII protocol tokens. Use the
        // Latin-1 JSON key lookup and byte comparison rather than temporary
        // UTF-16 literal comparisons in the optimized Windows build.
        const QJsonValue dataValue = object.value(QLatin1StringView("data"));
        const QJsonObject data = dataValue.toObject();
        const QJsonValue stateValue = data.value(QLatin1StringView("state"));
        const QByteArray state = stateValue.toString().toUtf8();
        if (state == QByteArrayLiteral("pending") || state == QByteArrayLiteral("running")) {
            m_rateLimitRetries = 0;
            m_pollTimer.start(m_pollIntervalMs);
            return;
        }
        if (state != QByteArrayLiteral("done")) {
            // Never log a provider body or an unknown token: it might contain
            // credentials or user data. Type and length are enough to identify
            // missing/non-string state versus an unexpected protocol value.
            if (state != QByteArrayLiteral("failed"))
                qWarning("PaddleOCR unexpected poll state: dataType=%d stateType=%d stateBytes=%lld",
                         int(dataValue.type()), int(stateValue.type()),
                         static_cast<long long>(state.size()));
            const QString detail = responseError(object);
            finish({}, detail.isEmpty() ? QCoreApplication::translate("BaiduPaddleOcrClient", "The PaddleOCR service returned an error")
                                        : detail);
            return;
        }
        // Per AI Studio documentation, the durable job result is JSONL. For
        // PP-OCRv6 it contains ocrResults[].prunedResult.rec_texts; document
        // parsing models return layoutParsingResults[].markdown.text.
        const QJsonObject resultUrl = data.value(QStringLiteral("resultUrl")).toObject();
        const QUrl jsonUrl(resultUrl.value(QStringLiteral("jsonUrl")).toString());
        if (acceptableUrl(jsonUrl)) {
            downloadResult(jsonUrl, true);
            return;
        }
        // Some document-parsing API deployments only return Markdown links.
        const QUrl markdownUrl(resultUrl.value(QStringLiteral("markdownUrl")).toString());
        if (m_outputFormat == QStringLiteral("jsonl") || !acceptableUrl(markdownUrl)) {
            finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR returned no valid JSONL or Markdown URL"));
            return;
        }
        downloadResult(markdownUrl, false);
    });
}

void BaiduPaddleOcrClient::downloadResult(const QUrl& url, bool jsonl, int redirectsRemaining) {
    // Each anonymous result request, including redirect targets, must satisfy
    // the result URL contract. Never forward API credentials or downgrade HTTPS.
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(kTimeoutMs);
    auto* reply = m_network.get(request);
    requestFinished(reply, [this, reply, url, jsonl, redirectsRemaining](int status, QByteArray body, QString error) {
        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            const auto location =
                reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
            const auto target = url.resolved(location);
            if (redirectsRemaining <= 0 || location.isEmpty() || !acceptableUrl(target) ||
                (url.scheme() == u"https" && target.scheme() != u"https")) {
                finish({}, QCoreApplication::translate("BaiduPaddleOcrClient",
                    "PaddleOCR result download failed (HTTP %1): %2")
                    .arg(status).arg(QStringLiteral("Invalid result redirect")));
                return;
            }
            downloadResult(target, jsonl, redirectsRemaining - 1);
            return;
        }
        if (status < 200 || status >= 300 || !error.isEmpty()) {
            finish({}, QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR result download failed (HTTP %1): %2")
                           .arg(status).arg(error));
            return;
        }
        QString parseError;
        const QString markdown = jsonl ? parseJsonlToMarkdown(body, &parseError)
                                      : QString::fromUtf8(body);
        if (!parseError.isEmpty() || markdown.trimmed().isEmpty()) {
            finish({}, parseError.isEmpty()
                           ? QCoreApplication::translate("BaiduPaddleOcrClient", "PaddleOCR returned empty Markdown") : parseError);
            return;
        }
        finish(m_outputFormat == QStringLiteral("jsonl") && jsonl
                   ? QString::fromUtf8(body).trimmed() : markdown.trimmed(), {});
    });
}

} // namespace snow_shot::network
