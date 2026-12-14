#include "snow_shot/network/baidupaddleocrclient.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QHostAddress>
#include <QImage>
#include <QNetworkProxy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <memory>
#include <utility>

namespace {
void require(bool condition, const char* message) {
    if (!condition)
        qFatal("PaddleOCR API contract failure: %s", message);
}

enum class ReplyMode {
    Success,
    Unauthorized,
    RateLimited,
    PollRateLimitedThenSuccess,
    VendorQuota,
    FailedJob,
    InvalidJsonl,
    OversizedResult,
    ResultRedirect,
    ResultRedirectWithUserInfo,
    ResultRedirectLoop,
    InvalidParameters,
    SuccessWithoutCode,
    MissingState,
    InvalidStateType,
    UnknownState,
    QueueFullThenSuccess,
    AutoQuotaThenSuccess,
    AutoAllQuota,
    AutoAuthFailure
};

struct RunResult {
    QString markdown;
    QString error;
    bool finished = false;
    bool submitAuthenticated = false;
    bool pollAuthenticated = false;
    bool downloadIsAnonymous = false;
    int polls = 0;
    int downloads = 0;
    QStringList requests;
    QStringList pollResponses;
    QStringList submittedModels;
};

RunResult runCase(const QString& model, ReplyMode mode,
                  const QString& output = QStringLiteral("markdown"),
                  int repetitions = 1) {
    // Keep each independent case isolated from the client's process-wide quota cache.
    // Repetitions within one case deliberately share the same endpoint and token.
    static int caseNumber = 0;
    const QString token = QStringLiteral("test-token-%1").arg(++caseNumber);
    const QByteArray expectedAuthorization = "authorization: bearer " + token.toUtf8();
    QTcpServer server;
    require(server.listen(QHostAddress::LocalHost), "local fake AI Studio server listens");
    const QString root = QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    RunResult outcome;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        while (auto* socket = server.nextPendingConnection()) {
            auto payload = std::make_shared<QByteArray>();
            auto responded = std::make_shared<bool>(false);
            // A Windows readyRead notification can arrive after the response has
            // been queued. Consume each Connection: close request exactly once.
            const auto readRequest = [&, socket, payload, responded, root] {
                if (*responded) {
                    socket->readAll();
                    return;
                }
                payload->append(socket->readAll());
                const qsizetype divide = payload->indexOf("\r\n\r\n");
                if (divide < 0)
                    return;
                const QByteArray headers = payload->left(divide);
                const QByteArray lower = headers.toLower();
                qsizetype expected = 0;
                const qsizetype lengthPos = lower.indexOf("content-length:");
                if (lengthPos >= 0) {
                    const QByteArray length = lower.mid(lengthPos).split('\n').first()
                                              .mid(QByteArray("content-length:").size()).trimmed();
                    expected = length.toLongLong();
                }
                if (payload->size() - divide - 4 < expected)
                    return;
                *responded = true;
                outcome.requests.append(QString::fromLatin1(headers.split('\n').first().trimmed()));
                const bool bearer = lower.split('\n').contains(expectedAuthorization + '\r');
                QByteArray body;
                QByteArray status = "200 OK";
                QByteArray extraHeaders;
                if (headers.startsWith("POST /api/v2/ocr/jobs ")) {
                    QString actual = model;
                    if (model == QStringLiteral("auto")) {
                        for (const auto& candidate : {QStringLiteral("PaddleOCR-VL-1.6"),
                                                      QStringLiteral("PP-StructureV3"),
                                                      QStringLiteral("PP-OCRv6")}) {
                            if (payload->contains(candidate.toUtf8()))
                                actual = candidate;
                        }
                    }
                    outcome.submittedModels.append(actual);
                    outcome.submitAuthenticated = bearer &&
                        payload->contains("name=\"model\"") &&
                        payload->contains(actual.toUtf8()) &&
                        payload->contains("name=\"file\"") &&
                        payload->contains("name=\"optionalPayload\"") &&
                        payload->contains(actual == QStringLiteral("PP-OCRv6")
                            ? R"({"useDocOrientationClassify":false,"useDocUnwarping":false,"useTextlineOrientation":false})"
                            : R"({"useChartRecognition":false,"useDocOrientationClassify":false,"useDocUnwarping":false})");
                    if (mode == ReplyMode::InvalidParameters) {
                        status = "400 Bad Request";
                        body = R"({"code":10008,"msg":"optionalPayload invalid"})";
                    } else if (mode == ReplyMode::QueueFullThenSuccess &&
                               outcome.submittedModels.size() == 1) {
                        status = "400 Bad Request";
                        body = R"({"code":10010,"msg":"queue full"})";
                    } else if (mode == ReplyMode::AutoAllQuota ||
                               (mode == ReplyMode::AutoQuotaThenSuccess &&
                                outcome.submittedModels.size() == 1)) {
                        status = "403 Forbidden";
                        body = R"({"code":12001,"msg":"daily quota exhausted"})";
                    } else if (mode == ReplyMode::Unauthorized || mode == ReplyMode::AutoAuthFailure) {
                        status = "401 Unauthorized";
                        body = R"({"code":401,"msg":"token invalid"})";
                    } else if (mode == ReplyMode::RateLimited) {
                        status = "429 Too Many Requests";
                        body = R"({"code":12002,"msg":"frequency too high"})";
                    } else if (mode == ReplyMode::VendorQuota) {
                        // The service sometimes encodes a quota error in a
                        // syntactically successful HTTP 200 JSON envelope.
                        body = R"({"code":12001,"msg":"daily quota exhausted"})";
                    } else if (mode == ReplyMode::SuccessWithoutCode) {
                        body = R"({"data":{"jobId":"job-123"}})";
                    } else {
                        body = R"({"code":0,"data":{"jobId":"job-123"}})";
                    }
                } else if (headers.startsWith("GET /api/v2/ocr/jobs/job-123 ")) {
                    outcome.pollAuthenticated = bearer;
                    ++outcome.polls;
                    if (mode == ReplyMode::PollRateLimitedThenSuccess && outcome.polls == 1) {
                        status = "429 Too Many Requests";
                        body = R"({"code":12002,"msg":"poll frequency too high"})";
                    } else if (mode == ReplyMode::MissingState) {
                        body = R"({"data":{}})";
                    } else if (mode == ReplyMode::InvalidStateType) {
                        body = R"({"data":{"state":123}})";
                    } else if (mode == ReplyMode::UnknownState) {
                        body = R"({"data":{"state":"unexpected"}})";
                    } else if (mode == ReplyMode::SuccessWithoutCode && outcome.polls == 1) {
                        body = R"({"data":{"state":"pending"}})";
                    } else if (mode == ReplyMode::SuccessWithoutCode && outcome.polls == 2) {
                        body = R"({"data":{"state":"running"}})";
                    } else if (mode == ReplyMode::SuccessWithoutCode) {
                        body = QStringLiteral(
                            R"({"data":{"state":"done","resultUrl":{"jsonUrl":"%1/result"}}})")
                            .arg(root).toUtf8();
                    } else if (outcome.polls == 1) {
                        body = R"({"code":0,"data":{"state":"running"}})";
                    } else if (mode == ReplyMode::FailedJob) {
                        body = R"({"code":0,"data":{"state":"failed","errorMsg":"unreadable image"}})";
                    } else {
                        body = QStringLiteral(
                            R"({"code":0,"data":{"state":"done","resultUrl":{"jsonUrl":"%1/result"}}})")
                            .arg(root).toUtf8();
                    }
                    outcome.pollResponses.append(QString::fromUtf8(body));
                } else if (headers.startsWith("GET /result ") ||
                           headers.startsWith("GET /redirected-result?signature=fixture ")) {
                    ++outcome.downloads;
                    outcome.downloadIsAnonymous = !lower.contains("authorization:") &&
                        (outcome.downloads == 1 || outcome.downloadIsAnonymous);
                    if (mode == ReplyMode::ResultRedirect && outcome.downloads == 1) {
                        status = "302 Found";
                        extraHeaders = "Location: /redirected-result?signature=fixture\r\n";
                    } else if (mode == ReplyMode::ResultRedirectWithUserInfo) {
                        status = "302 Found";
                        extraHeaders = "Location: http://fixture-user@127.0.0.1:" +
                            QByteArray::number(server.serverPort()) + "/result\r\n";
                    } else if (mode == ReplyMode::ResultRedirectLoop) {
                        status = "302 Found";
                        extraHeaders = "Location: /result\r\n";
                    } else if (mode == ReplyMode::OversizedResult) {
                        body = QByteArray(8 * 1024 * 1024 + 1, 'x');
                    } else if (mode == ReplyMode::InvalidJsonl) {
                        body = "{not-valid-json}";
                    } else if (mode == ReplyMode::SuccessWithoutCode) {
                        body = R"({"result":{"layoutParsingResults":[{"markdown":{"text":"# Page 1"}}]}})";
                        body += "\n";
                        body += R"({"result":{"layoutParsingResults":[{"markdown":{"text":"# Page 2"}}]}})";
                    } else if (outcome.submittedModels.last() == QStringLiteral("PP-OCRv6")) {
                        body = R"({"result":{"ocrResults":[{"prunedResult":{"rec_texts":["Hello OCR","Total 42"]}}]}})";
                    } else if (outcome.submittedModels.last() == QStringLiteral("PP-StructureV3")) {
                        body = R"({"result":{"layoutParsingResults":[{"markdown":{"text":"# Invoice\n\n| Item | Price |\n| --- | --- |\n| Book | 42 |\n\n$$E=mc^2$$"}}]}})";
                    } else {
                        body = R"({"result":{"layoutParsingResults":[{"markdown":{"text":"# Mixed Layout\n\nChinese and English\n\n| X | Y |\n| --- | --- |\n| 3 | 4 |\n\n$\\frac{a}{b}$"}}]}})";
                    }
                } else {
                    status = "404 Not Found";
                    body = R"({"code":11001,"msg":"missing job"})";
                }
                const QByteArray response = "HTTP/1.1 " + status +
                    "\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " +
                    QByteArray::number(body.size()) + "\r\n" + extraHeaders + "\r\n" + body;
                require(socket->write(response) == response.size(), "fixture queues a complete HTTP response");
                // Qt drains pending bytes before the graceful close. No forced
                // flush or abort while the HTTP body is still being delivered.
                socket->disconnectFromHost();
            };
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            QObject::connect(socket, &QTcpSocket::readyRead, socket, readRequest);
            // Data may already have arrived before newConnection is handled.
            if (socket->bytesAvailable() > 0)
                readRequest();
        }
    });

    QImage image(48, 32, QImage::Format_RGBA8888);
    image.fill(Qt::white);
    QEventLoop loop;
    QTimer deadline;
    deadline.setSingleShot(true);
    QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
    for (int run = 0; run < repetitions; ++run) {
        snow_shot::network::BaiduPaddleOcrClient client;
        outcome.finished = false;
        outcome.polls = 0;
        outcome.downloads = 0;
        outcome.pollAuthenticated = false;
        outcome.downloadIsAnonymous = false;
        outcome.submitAuthenticated = false;
        outcome.error.clear();
        outcome.markdown.clear();
        outcome.requests.clear();
        outcome.pollResponses.clear();
        client.recognize(image, {root, token, model, output},
                         [&](QString markdown, QString error) {
            outcome.finished = true;
            outcome.markdown = std::move(markdown);
            outcome.error = std::move(error);
            loop.quit();
        });
        if (!outcome.finished) {
            deadline.start(4000);
            loop.exec();
            deadline.stop();
        }
        if (!outcome.finished || !outcome.submitAuthenticated)
            qCritical("PaddleOCR fixture: mode=%d finished=%d submit=%d polls=%d downloads=%d error=%s requests=%s",
                      static_cast<int>(mode), int(outcome.finished), int(outcome.submitAuthenticated),
                      outcome.polls, outcome.downloads, qPrintable(outcome.error),
                      qPrintable(outcome.requests.join(QStringLiteral(" | "))));
        require(outcome.finished, "OCR request completes, never hangs");
        require(outcome.submitAuthenticated, "POST uses the configured token and model");
    }
    return outcome;
}

void checkSuccessfulModels() {
    auto asynchronous = runCase(QStringLiteral("PaddleOCR-VL-1.6"),
                                ReplyMode::SuccessWithoutCode);
    if (!asynchronous.error.isEmpty() || asynchronous.polls != 3 ||
        !asynchronous.pollAuthenticated || !asynchronous.downloadIsAnonymous ||
        asynchronous.downloads != 1 ||
        asynchronous.markdown != QStringLiteral("# Page 1\n\n# Page 2")) {
        qCritical("PaddleOCR async fixture: error=%s polls=%d authenticated=%d downloads=%d anonymous=%d markdown=%s requests=%s responses=%s",
                  qPrintable(asynchronous.error), asynchronous.polls, int(asynchronous.pollAuthenticated),
                  asynchronous.downloads, int(asynchronous.downloadIsAnonymous),
                  qPrintable(asynchronous.markdown),
                  qPrintable(asynchronous.requests.join(QStringLiteral(" | "))),
                  qPrintable(asynchronous.pollResponses.join(QStringLiteral(" | "))));
        qFatal("PaddleOCR API contract failure: documented pending/running/done sequence works without an explicit code field");
    }

    auto ocr = runCase(QStringLiteral("PP-OCRv6"), ReplyMode::Success);
    require(ocr.error.isEmpty() && ocr.pollAuthenticated && ocr.downloadIsAnonymous,
            "PP-OCRv6 job authenticates poll but not result download");
    require(ocr.markdown == QStringLiteral("Hello OCR\nTotal 42"),
            "PP-OCRv6 JSONL rec_texts become complete plain Markdown text");

    auto structure = runCase(QStringLiteral("PP-StructureV3"), ReplyMode::Success);
    require(structure.error.isEmpty() && structure.downloadIsAnonymous &&
            structure.markdown.contains(QStringLiteral("| Book | 42 |")) &&
            structure.markdown.contains(QStringLiteral("$$E=mc^2$$")),
            "PP-StructureV3 JSONL preserves Markdown tables and formulas");

    auto mixed = runCase(QStringLiteral("PaddleOCR-VL-1.6"), ReplyMode::Success);
    require(mixed.error.isEmpty() && mixed.downloadIsAnonymous &&
            mixed.markdown.startsWith(QStringLiteral("# Mixed Layout")) &&
            mixed.markdown.contains(QStringLiteral("| 3 | 4 |")) &&
            mixed.markdown.contains(QStringLiteral("\\frac{a}{b}")),
            "PaddleOCR-VL-1.6 JSONL preserves mixed text/table/formula");
}

void checkErrors() {
    const QString model = QStringLiteral("PP-OCRv6");
    auto parameters = runCase(model, ReplyMode::InvalidParameters);
    require(parameters.markdown.isEmpty() &&
            parameters.error.contains(QStringLiteral("10008")) &&
            parameters.error.contains(QStringLiteral("optionalPayload invalid")),
            "HTTP 400 retains provider business error instead of Qt Bad Request");
    auto auth = runCase(model, ReplyMode::Unauthorized);
    require(auth.markdown.isEmpty() && auth.error.contains(QStringLiteral("401")),
            "invalid Access Token is reported as HTTP 401");
    auto throttle = runCase(model, ReplyMode::RateLimited);
    require(throttle.markdown.isEmpty() &&
            throttle.error.contains(QStringLiteral("12002")),
            "rate-limit HTTP 429 and vendor code 12002 are actionable");
    auto pollThrottle = runCase(model, ReplyMode::PollRateLimitedThenSuccess);
    require(pollThrottle.error.isEmpty() && pollThrottle.polls >= 2 &&
                pollThrottle.markdown.contains(QStringLiteral("Hello OCR")),
            "poll-time HTTP 429 retries with backoff and then completes");
    auto quota = runCase(model, ReplyMode::VendorQuota);
    require(quota.markdown.isEmpty() &&
            quota.error.contains(QStringLiteral("12001")),
            "provider code 12001 is an actionable exhausted quota error");
    auto failed = runCase(model, ReplyMode::FailedJob);
    require(failed.markdown.isEmpty() &&
            failed.error.contains(QStringLiteral("unreadable image")),
            "failed job propagates data.errorMsg");
    for (const auto mode : {ReplyMode::MissingState, ReplyMode::InvalidStateType,
                            ReplyMode::UnknownState}) {
        const auto malformed = runCase(model, mode);
        require(!malformed.error.isEmpty() && malformed.markdown.isEmpty() &&
                    malformed.polls == 1 && malformed.downloads == 0,
                "missing, non-string and unknown states fail without another poll or download");
    }
    const auto oversized = runCase(model, ReplyMode::OversizedResult);
    require(oversized.markdown.isEmpty() && oversized.error.contains(QStringLiteral("8 MiB")),
            "oversized result is rejected before parsing or publication");
    const auto redirect = runCase(model, ReplyMode::ResultRedirect);
    require(redirect.error.isEmpty() && redirect.downloads == 2 && redirect.downloadIsAnonymous,
            "relative signed result redirect succeeds without API authorization");
    const auto unsafeRedirect = runCase(model, ReplyMode::ResultRedirectWithUserInfo);
    require(!unsafeRedirect.error.isEmpty() && unsafeRedirect.downloads == 1,
            "result redirect containing userinfo is rejected before dispatch");
    const auto redirectLoop = runCase(model, ReplyMode::ResultRedirectLoop);
    require(!redirectLoop.error.isEmpty() && redirectLoop.downloads == 6,
            "result redirects have a bounded hop count");

    auto invalid = runCase(model, ReplyMode::InvalidJsonl);
    require(invalid.markdown.isEmpty() &&
            invalid.error.contains(QStringLiteral("JSONL")),
            "malformed result never copies partial output");
}

void checkAutomaticRouting() {
    const auto automatic = QStringLiteral("auto");
    const auto vl = QStringLiteral("PaddleOCR-VL-1.6");
    const auto structure = QStringLiteral("PP-StructureV3");
    const auto ocr = QStringLiteral("PP-OCRv6");
    const auto queue = runCase(automatic, ReplyMode::QueueFullThenSuccess);
    require(queue.error.isEmpty() && queue.submittedModels == QStringList{vl, vl},
            "10010 retries the same model, not a quota fallback");
    const auto quota = runCase(automatic, ReplyMode::AutoQuotaThenSuccess);
    require(quota.error.isEmpty() && quota.submittedModels == QStringList{vl, structure},
            "document quota fallback preserves document capabilities");
    const auto nextJob = runCase(automatic, ReplyMode::AutoQuotaThenSuccess,
                                 QStringLiteral("markdown"), 2);
    require(nextJob.error.isEmpty() && nextJob.submittedModels == QStringList{vl, structure, structure},
            "a new client skips the recently exhausted model for the same endpoint and token");
    const auto all = runCase(automatic, ReplyMode::AutoAllQuota);
    require(!all.error.isEmpty() && all.submittedModels == QStringList{vl, structure},
            "document requests never silently downgrade to generic OCR");
    const auto auth = runCase(automatic, ReplyMode::AutoAuthFailure);
    require(!auth.error.isEmpty() && auth.submittedModels == QStringList{vl},
            "invalid token never triggers model fallback");
    const auto text = runCase(automatic, ReplyMode::AutoQuotaThenSuccess, QStringLiteral("text"));
    require(text.error.isEmpty() && text.submittedModels == QStringList{ocr, vl},
            "text requests prefer generic OCR and can use document fallback");
    const auto raw = runCase(automatic, ReplyMode::Success, QStringLiteral("jsonl"));
    require(raw.error.isEmpty() && raw.submittedModels == QStringList{ocr} &&
                raw.markdown.contains(QStringLiteral("\"ocrResults\"")),
            "JSONL returns original validated result");
}

void checkUnsafeUrl() {
    snow_shot::network::BaiduPaddleOcrClient client;
    QImage image(10, 10, QImage::Format_RGBA8888);
    image.fill(Qt::white);
    for (const auto& endpoint : {QStringLiteral("http://example.com"),
                                 QStringLiteral("https://example.com?"),
                                 QStringLiteral("https://example.com#"),
                                 QStringLiteral("https://@example.com"),
                                 QStringLiteral("https://user@example.com"),
                                 QStringLiteral("https://example.com?key=value"),
                                 QStringLiteral("https://example.com/%zz")}) {
        bool finished = false;
        client.recognize(image, {endpoint, QStringLiteral("token"), QStringLiteral("PP-OCRv6")},
                         [&](QString data, QString error) {
                             finished = true;
                             require(data.isEmpty() && error.contains(QStringLiteral("HTTPS")),
                                     "unsafe API URL is rejected without sending credentials");
                         });
        require(finished, "unsafe URL reports a synchronous validation error");
        client.cancel();
    }
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    // This executable exclusively exercises local fake servers, never a proxy.
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    checkSuccessfulModels();
    checkErrors();
    checkAutomaticRouting();
    checkUnsafeUrl();
    return 0;
}
