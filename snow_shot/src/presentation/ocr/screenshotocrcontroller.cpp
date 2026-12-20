#include <QWidget>
#include <QCursor>
#include "widgets/message.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/network/baidupaddleocrclient.h"
#include "snow_shot/network/communitycloudocrsettings.h"
#include "snow_shot/presentation/screenshotocrcontroller.h"
#include "snow_shot/presentation/screenshotclipboardcontent.h"
#include "snow_shot/presentation/screenshotclipboardservice.h"
#include "snow_shot/presentation/screenshotdocumentformatting.h"
#include <QTextDocument>

#include "snow_shot/app/editionfeatures.h"

#include "snow_shot/presentation/screenshotcapturestate.h"
#include "snow_shot/presentation/screenshotdisplaysession.h"
#include "snow_shot/presentation/screenshotgeometry.h"
#include "snow_shot/presentation/screenshotocrpresentation.h"
#include "snow_shot/presentation/screenshotrecognitionsessioncontroller.h"
#include "screenshotrecognitiontoolbaractions.h"
#include "snow_shot/presentation/screenshotrecognitionwindow.h"
#include "snow_shot/presentation/screenshotoverlaycoordinator.h"
#include "snow_shot/presentation/screenshotoverlaywindow.h"
#include "snow_shot/presentation/screenshotselectionmodel.h"
#include "snow_shot/presentation/screenshotsourceimagecomposer.h"
#include "snow_shot/presentation/screenshottableeditor.h"
#include "snow_shot/presentation/screenshottoolbarwindow.h"

#include "theme/theme_manager.h"

#include "snow_draw_qt/snow_canvas_widget.h"

#include "snow_shot/diagnostics/diagnostics.h"
#include <QElapsedTimer>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QMimeData>
#include <QScreen>
#include <QTimer>
#include <QUrl>

#include <utility>

namespace {
constexpr auto kRecognitionMessageKey = "screenshot-ocr-recognition";
constexpr auto kModelDownloadMessageKey = "screenshot-ocr-model-download";
constexpr auto kStatusMessageKey = "screenshot-ocr-status";

QRect recognitionGeometryForDisplay(const ScreenshotGeometryMapper& geometry,
                                    const CapturedDisplayModel& display,
                                    const QRectF& canvasSelection) {
    const QRectF canvasRect = ScreenshotGeometryMapper::displayCanvasRect(display);
    if (!canvasRect.isValid() || canvasRect.isEmpty() || !display.logicalRect.isValid() ||
        display.logicalRect.isEmpty() || !canvasSelection.isValid() || canvasSelection.isEmpty()) {
        return {};
    }
    return QRectF(geometry.logicalPositionForCanvasPoint(display, canvasSelection.topLeft()),
                  geometry.logicalPositionForCanvasPoint(display, canvasSelection.bottomRight()))
        .normalized()
        .toAlignedRect();
}
} // namespace

ScreenshotOcrController::ScreenshotOcrController(ScreenshotOcrControllerContext context,
                                                 QObject* parent)
    : QObject(parent), m_context(std::move(context)),
      m_messages(std::make_unique<ScreenshotMessageService>(
          m_context.displaySession, m_context.geometry, m_context.selection,
          [this]() { return m_context.overlayCoordinator.toolbar(); })) {
    createSession();
}

void ScreenshotOcrController::createSession() {
    const auto toolbarPalette = [this]() -> ScreenshotToolPalette* {
        const auto* toolbar = m_context.overlayCoordinator.toolbar();
        return toolbar ? toolbar->palette() : nullptr;
    };
    auto actions = makeScreenshotRecognitionToolbarActions(toolbarPalette);
    actions.ensureContent = [this]() -> ScreenshotRecognitionWindow* {
        if (m_context.captureState.presentationSuppressed)
            return nullptr;
        return ensureRecognitionWindow() ? m_recognitionWindow.get() : nullptr;
    };
    actions.applyOcrBackground = [this](std::shared_ptr<ScreenshotOcrPresentation> presentation) {
        applyOcrBackgroundToOverlays(presentation);
    };
    // The overlay displays formatted text itself. Suppress the standalone view fallback.
    actions.applyFormattedText = [](std::shared_ptr<QTextDocument>) {};
    actions.clearOcrBackground = [this]() { clearOcrBackgroundFromOverlays(); };
    // The capture interaction owns the active tool, including the two text modes.
    actions.setRecognitionTextState = [this, toolbarPalette](const auto& text) {
        if (text.translating() && m_active && m_mode == Mode::Text &&
            m_context.interaction.activeTool() == ScreenshotActiveTool::Ocr) {
            m_context.commitTool(ScreenshotActiveTool::TextTranslation);
        }
        if (auto* palette = toolbarPalette())
            palette->setRecognitionTextState(text);
    };
    actions.setRecognitionProgress =
        [toolbarPalette](const ScreenshotRecognitionProgress& progress) {
            if (auto* palette = toolbarPalette())
                palette->setRecognitionProgress(progress);
        };
    actions.hideLoading = [this]() {
        m_messages->destroy(QString::fromLatin1(kRecognitionMessageKey));
    };
    actions.showStatus = [this](const QString& message, bool error) { showStatus(message, error); };
    actions.translationSettingsOwner = [this]() -> QWidget* {
        const QRectF selection = m_context.selection.normalizedSelection();
        const CapturedDisplayModel* display =
            m_context.geometry.displayForCanvasPoint(m_context.displaySession, selection.center());
        if (display == nullptr) {
            display = m_context.geometry.displayForCanvasRect(m_context.displaySession, selection);
        }
        return m_context.displaySession.overlayForDisplay(display);
    };
    actions.showModelDownload = [this](const QString& message) {
        if (m_context.captureState.presentationSuppressed)
            return;
        m_messages->loading(QString::fromLatin1(kModelDownloadMessageKey), message, {},
                            m_recognitionWindow.get());
    };
    actions.showRecognition = [this](const QString& message) {
        if (m_context.captureState.presentationSuppressed)
            return;
        m_messages->loading(QString::fromLatin1(kRecognitionMessageKey), message, {},
                            m_recognitionWindow.get());
    };
    actions.hideModelDownload = [this]() {
        m_messages->destroy(QString::fromLatin1(kModelDownloadMessageKey));
    };
    actions.ocrBackgroundColor = [this]() {
        if (m_recognitionWindow) {
            const auto theme =
                adqt::theme::ThemeManager::instance().resolveTheme(m_recognitionWindow.get());
            return theme.colorBgContainer.isValid() ? theme.colorBgContainer : QColor(Qt::white);
        }
        return QColor(Qt::white);
    };
    actions.applyOcrBackgroundImage =
        [this](std::shared_ptr<ScreenshotOcrPresentation> presentation, QImage filteredImage,
               QRectF filteredImageCanvasRect) {
            applyOcrBackgroundToOverlays(presentation, std::move(filteredImage),
                                         filteredImageCanvasRect);
        };
    actions.updateOcrLines = [this](const auto&, const QVector<int>& indices,
                                    ScreenshotOcrLineChange) {
        if (m_recognitionWindow)
            m_recognitionWindow->refreshOcrLines(indices);
    };
    actions.setShowOriginalImage = [this, toolbarPalette](bool show) {
        if (auto* palette = toolbarPalette())
            palette->setShowOriginalImage(show);
        m_context.displaySession.forEachOverlay(
            [show](qsizetype, ScreenshotOverlayWindow* overlay) {
                if (overlay != nullptr) {
                    overlay->setScreenshotOcrVisible(!show);
                }
            });
    };
    actions.translationCopySnapshot =
        [this]() -> std::optional<ScreenshotRecognitionImageSnapshot> {
        if (!m_recognitionWindow)
            return {};
        return m_session->translationImageSnapshot(m_filteredImage, m_filteredCanvasRect);
    };
    actions.translationSettingsModality = Qt::ApplicationModal;
    actions.requestCopy = [this](ScreenshotRecognitionCopy intent) {
        if (intent == ScreenshotRecognitionCopy::Result)
            return m_context.copyResultAndEndCapture && m_context.copyResultAndEndCapture();
        return copyRecognitionToClipboard(intent);
    };

    m_session = std::make_unique<ScreenshotRecognitionSessionController>(
        &m_context.recognition, m_context.qrRecognition, m_context.tableRecognition,
        std::move(actions), this);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::textEditingChanged, this,
            &ScreenshotOcrController::textEditingChanged);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::textResultChanged, this,
            &ScreenshotOcrController::textResultChanged);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::textDraftChanged, this,
            &ScreenshotOcrController::textDraftChanged);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::workflowStateChanged, this,
            &ScreenshotOcrController::workflowStateChanged);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::recognitionResultsChanged,
            this, &ScreenshotOcrController::workflowStateChanged);
    connect(m_session.get(), &ScreenshotRecognitionSessionController::markdownCopied,
            this, &ScreenshotOcrController::markdownCopied);
}

ScreenshotOcrController::~ScreenshotOcrController() {
    if (m_backgroundOcr)
        m_backgroundOcr->cancel();
    delete m_backgroundMessageHost.data();
    invalidateSession();
}

std::optional<ScreenshotRecognitionImageSnapshot> ScreenshotOcrController::imageSnapshot() const {
    if (!m_active || !m_recognitionWindow)
        return std::nullopt;
    return m_session->imageExportSnapshot(m_session->targetImage(currentCacheKey()),
                                          QRectF(m_context.selection.pixelSelection()),
                                          m_filteredImage, m_filteredCanvasRect);
}

bool ScreenshotOcrController::active() const {
    return m_active;
}

bool ScreenshotOcrController::ownsTextEditorInput(const QWidget* widget) const {
    return m_active && m_mode == Mode::Text && editing() && m_recognitionWindow && widget &&
           m_recognitionWindow->isAncestorOf(widget);
}

ScreenshotOcrController::Mode ScreenshotOcrController::mode() const {
    return m_mode;
}

bool ScreenshotOcrController::tableModeActive() const {
    return m_session->tableModeActive();
}

bool ScreenshotOcrController::latexModeActive() const {
    return m_session->active() && m_session->mode() == Mode::Latex;
}

bool ScreenshotOcrController::qrModeActive() const {
    return m_session->qrModeActive();
}

void ScreenshotOcrController::setRecognitionModel(const QString& selection) {
    m_session->setRecognitionModel(selection);
}

namespace {
QImage clipRecognitionSelection(QImage image, const std::optional<ScreenshotResultStyle>& style,
                                int selectionWidth) {
    if (image.isNull() || !style)
        return image;
    const qreal scale = qreal(image.width()) / selectionWidth;
    auto scaled = ScreenshotResultCompositor::scaledStyle(*style, scale);
    scaled.shadowWidth = 0;
    scaled.borderWidth = 0;
    scaled.backgroundOpacityPercent = 0;
    return ScreenshotResultCompositor::compose(image, scaled);
}

std::optional<ScreenshotResultStyle>
recognitionClipStyle(const ScreenshotSelectionModel& selection) {
    return selection.rectangular() ? std::nullopt : std::optional(selection.resultStyle());
}

QImage clipRecognitionSelection(QImage image, const ScreenshotSelectionModel& selection) {
    return clipRecognitionSelection(std::move(image), recognitionClipStyle(selection),
                                    selection.pixelSelection().width());
}
} // namespace

bool ScreenshotOcrController::backgroundOnlineOcrBusy() const {
    return !m_backgroundOcr.isNull();
}

void ScreenshotOcrController::showBackgroundOcrMessage(const QString& message,
                                                       BackgroundMessageKind kind,
                                                       QScreen* screen) {
    using adqt::widgets::AdMessage;
    using adqt::widgets::AdMessageService;
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;

    // AdMessage is window-scoped. A tray application may have no visible
    // content window once the capture overlay has closed. Give the same
    // component a passive, transparent desktop host, not a native balloon.
    if (!m_backgroundMessageHost) {
        auto* host = new QWidget(nullptr, Qt::Tool | Qt::FramelessWindowHint |
                                              Qt::WindowStaysOnTopHint |
                                              Qt::WindowDoesNotAcceptFocus |
                                              Qt::WindowTransparentForInput);
        host->setObjectName(QStringLiteral("backgroundOnlineOcrMessageHost"));
        host->setAttribute(Qt::WA_TranslucentBackground);
        host->setAttribute(Qt::WA_ShowWithoutActivating);
        m_backgroundMessageHost = host;
        if (auto* service = AdMessageService::instance(host)) {
            connect(service, &AdMessage::countChanged, host, [host](int count) {
                if (count == 0)
                    host->hide();
            });
        }
    }
    auto* host = m_backgroundMessageHost.data();
    const QRect available = screen->availableGeometry();
    const int width = std::min(available.width(), 760);
    const int height = std::min(available.height(), 180);
    host->setGeometry(available.center().x() - width / 2, available.top(), width, height);
    host->show();

    AdMessage::Request request;
    request.key = QStringLiteral("background-online-ocr");
    request.content = message;
    request.durationMs = std::max(1000, AdMessageService::config().defaultDurationMs);
    request.pauseOnHover = false;
    switch (kind) {
    case BackgroundMessageKind::Info:
        request.type = AdMessage::Type::Info;
        break;
    case BackgroundMessageKind::Success:
        request.type = AdMessage::Type::Success;
        break;
    case BackgroundMessageKind::Warning:
        request.type = AdMessage::Type::Warning;
        break;
    case BackgroundMessageKind::Error:
        request.type = AdMessage::Type::Error;
        break;
    }
    if (!AdMessageService::open(std::move(request), host))
        host->hide();
}

bool ScreenshotOcrController::startBackgroundOnlineOcr() {
    // Automated/hidden recognition still uses the existing result session.
    if (m_context.captureState.presentationSuppressed)
        return false;
    const auto settings = snow_shot::network::readCommunityCloudOcrSettings();
    if (settings.engine != QStringLiteral("paddleocr"))
        return false;
    if (m_backgroundOcr) {
        showStatus(tr("An online OCR job is already running in the background."), false);
        return true;
    }
    if (settings.accessToken.trimmed().isEmpty()) {
        showStatus(tr("Configure the PaddleOCR Access Token in Settings before online OCR."), true);
        return true;
    }
    const QRect selection = m_context.selection.pixelSelection();
    if (selection.isEmpty()) {
        showStatus(tr("Select an area to recognize"), false);
        return true;
    }
    QImage source = clipRecognitionSelection(
        composeScreenshotSourceSelection(m_context.displaySession, selection),
        m_context.selection);
    if (source.isNull()) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return true;
    }
    return startBackgroundOnlineOcrImage(std::move(source),
                                         ScreenshotClipboardService::reservePublication(), true);
}

bool ScreenshotOcrController::startBackgroundOnlineOcrImage(QImage source, quint64 publication,
                                                            bool closeCapture) {
    const auto settings = snow_shot::network::readCommunityCloudOcrSettings();
    if (settings.engine != QStringLiteral("paddleocr"))
        return false;
    const QPointer<QScreen> screen(QGuiApplication::screenAt(QCursor::pos()));
    if (m_backgroundOcr) {
        showBackgroundOcrMessage(tr("An online OCR job is already running in the background."),
                                 BackgroundMessageKind::Warning, screen.data());
        return true;
    }
    if (settings.accessToken.trimmed().isEmpty()) {
        showBackgroundOcrMessage(tr("Configure the PaddleOCR Access Token in Settings before online OCR."),
                                 BackgroundMessageKind::Error, screen.data());
        return true;
    }
    if (source.isNull()) {
        showBackgroundOcrMessage(QCoreApplication::translate("HistoryEntryWidget",
                                                           "Unable to read the history screenshot"),
                                 BackgroundMessageKind::Error, screen.data());
        return true;
    }
    if (closeCapture)
        retainOcrImage(source, true);
    auto* job = new snow_shot::network::BaiduPaddleOcrClient(this);
    m_backgroundOcr = job;
    const QPointer<ScreenshotOcrController> controller(this);
    const QPointer<snow_shot::network::BaiduPaddleOcrClient> jobGuard(job);
    snow_shot::network::BaiduPaddleOcrClient::Options options{
        settings.apiUrl, settings.accessToken, settings.model, settings.outputFormat};

    // The selected pixels and provider configuration are now independent of
    // the overlays. Close the screenshot first; network/PNG work begins on
    // the next event-loop turn. invalidateSession() only cancels m_session.
    if (closeCapture)
        m_context.cancelCapture();
    if (!controller || !jobGuard)
        return true;
    QTimer::singleShot(0, job, [controller, jobGuard, screen, publication,
                                source = std::move(source),
                                options = std::move(options)]() mutable {
        if (!controller || !jobGuard)
            return;
        controller->showBackgroundOcrMessage(
            tr("Online OCR is running in the background. You can continue using Snow Shot."),
            BackgroundMessageKind::Info, screen.data());
        const QString outputFormat = options.outputFormat;
        jobGuard->recognize(source, std::move(options),
                            [controller, jobGuard, screen, publication, outputFormat](QString markdown,
                                                                        QString error) {
            if (!controller || !jobGuard)
                return;
            const auto complete = [controller, jobGuard, screen](const QString& message,
                                                                BackgroundMessageKind kind) {
                if (!controller || !jobGuard)
                    return;
                controller->m_backgroundOcr.clear();
                jobGuard->deleteLater();
                controller->showBackgroundOcrMessage(message, kind, screen.data());
            };
            if (!error.isEmpty()) {
                complete(tr("Online OCR failed: %1").arg(error.simplified().left(240)),
                         BackgroundMessageKind::Error);
                return;
            }
            if (!QApplication::clipboard()) {
                complete(tr("Online OCR completed, but the clipboard is unavailable."),
                         BackgroundMessageKind::Warning);
                return;
            }
            auto* mime = new QMimeData;
            if (outputFormat == QStringLiteral("html") ||
                (outputFormat == QStringLiteral("text") &&
                 jobGuard->actualModel() != QStringLiteral("PP-OCRv6"))) {
                // Derive alternate text representations locally from the same
                // recognition result. Do not send a second cloud request.
                // Qt parses the Markdown locally, including supported embedded
                // HTML tables; no remote image or file resource is loaded.
                class OutputDocument final : public QTextDocument {
                  protected:
                    QVariant loadResource(int, const QUrl&) override { return {}; }
                } document;
                document.setMarkdown(markdown, QTextDocument::MarkdownDialectGitHub);
                if (outputFormat == QStringLiteral("html")) {
                    const QString html = document.toHtml();
                    mime->setHtml(html);
                    mime->setText(html);
                } else {
                    mime->setText(document.toPlainText());
                }
            } else {
                mime->setText(markdown);
            }
            const QString actualModel = jobGuard->actualModel();
            static_cast<void>(ScreenshotClipboardService::commitMimeData(
                QApplication::clipboard(), jobGuard.data(), mime, publication,
                [complete, actualModel](ScreenshotClipboardCommitResult result) {
                    if (result.superseded) {
                        complete(tr("Online OCR completed. A newer copy operation was preserved."),
                                 BackgroundMessageKind::Warning);
                    } else if (!result.succeeded()) {
                        complete(tr("Online OCR completed, but copying failed: %1")
                                     .arg(result.errorString()),
                                 BackgroundMessageKind::Warning);
                    } else {
                        complete(tr("Online OCR completed (%1). The result was copied to the clipboard.")
                                     .arg(actualModel),
                                 BackgroundMessageKind::Success);
                    }
                }));
        });
    });
    return true;
}

void ScreenshotOcrController::retainOcrImage(const QImage& source, bool online) {
    if (source.isNull() || m_context.captureState.presentationSuppressed ||
        !m_context.recordOcrImage)
        return;
    static_cast<void>(m_historyRetention.recordIfNew(
        currentCacheKey(), source, online, m_context.recordOcrImage));
}

QString ScreenshotOcrController::currentCacheKey() const {
    const QRect selection = m_context.selection.pixelSelection();
    return QStringLiteral("%1:%2,%3,%4,%5")
        .arg(m_context.captureState.sessionId)
        .arg(selection.x())
        .arg(selection.y())
        .arg(selection.width())
        .arg(selection.height());
}

ScreenshotRecognitionTarget ScreenshotOcrController::selectionTarget(const QString& key,
                                                                     QImage image) const {
    return {key, std::move(image), QRectF(m_context.selection.pixelSelection()),
            key == m_importedTargetKey ? m_importedFormattedDocument : nullptr,
            key == m_importedTargetKey ? m_importedPlainText : QString()};
}

std::unique_ptr<ScreenshotRecognitionSessionController>
ScreenshotOcrController::takeCopySession(ScreenshotRecognitionCopy intent, bool translate,
                                         ScreenshotClipboardService::PublicationId publication,
                                         QString& error) {
    const auto key = currentCacheKey();
    const bool manual = intent == ScreenshotRecognitionCopy::Result;
    if (m_session->hasTarget(key)) {
        const QPointer<ScreenshotOcrController> self(this);
        const auto activation = m_activationId;
        if (manual && m_session->tableModeActive() && m_recognitionWindow)
            m_recognitionWindow->commitActiveTableEdit();
        if (!self || activation != m_activationId)
            return {};
        auto background = std::move(m_session);
        disconnect(background.get(), nullptr, this, nullptr);
        createSession();
        background->setParent(nullptr);
        background->detachForCopy(intent, translate, publication, m_filteredImage,
                                  m_filteredCanvasRect);
        return background;
    }
    if (manual) {
        error = tr("Unable to read the selected screenshot");
        return {};
    }

    const auto selection = m_context.selection.pixelSelection();
    auto source = snapshotScreenshotSourceSelection(m_context.displaySession, selection);
    if (!source.spec.isValid() || source.layers.isEmpty()) {
        error = tr("Unable to read the selected screenshot");
        return {};
    }
    if (!screenshotOcrImageWithinPixelLimit(source.spec.pixelSize)) {
        error = QCoreApplication::translate(
            "ScreenshotRecognitionSessionController",
            "Text recognition is unavailable for screenshots larger than 4K");
        return {};
    }
    auto background = std::make_unique<ScreenshotRecognitionSessionController>(
        &m_context.recognition, nullptr, m_context.tableRecognition,
        ScreenshotRecognitionSessionActions{});
    background->setTarget(selectionTarget(key, {}));
    background->reuseCachedTextFrom(*m_session);
    background->detachForCopy(intent, translate, publication);

    const auto pixels = source.spec.pixelSize;
    const qint64 rasterBytes = qint64(pixels.width()) * pixels.height() * 4;
    background->setCopySourceRenderer(
        [source = std::move(source)](const ScreenshotExportCancellation& cancellation) {
            if (cancellation.isCancellationRequested())
                return ScreenshotExportTaskResult::failure(ScreenshotExportFailureStage::Cancelled,
                                                           {});
            ScreenshotExportTaskResult result;
            result.image = source.render();
            return result;
        },
        rasterBytes);
    return background;
}

std::unique_ptr<ScreenshotRecognitionSessionController>
ScreenshotOcrController::takeResultCopySession(
    ScreenshotClipboardService::PublicationId publication, CopyPrepared prepared, QString& error) {
    const QPointer<ScreenshotOcrController> lifetime(this);
    const auto activation = m_activationId;
    auto* session = m_session.get();
    // A cached result may finish inside prepareClipboardCopyForExport. Deliver the
    // immutable payload after the caller has detached the capture in either case.
    auto deliver = [session, prepared = std::move(prepared)](std::unique_ptr<QMimeData> mime,
                                                             QString reason) {
        QTimer::singleShot(
            0, session,
            [session, prepared, mime = std::move(mime), reason = std::move(reason)]() mutable {
                prepared(session, std::move(mime), std::move(reason));
            });
    };
    const bool accepted = session->prepareClipboardCopyForExport(
        ScreenshotRecognitionCopy::Result, m_presentation.get(), publication, std::move(deliver));
    if (!lifetime || activation != m_activationId || m_session.get() != session)
        return {};
    if (!accepted) {
        error = session->clipboardUnavailableMessage();
        return {};
    }
    m_explicitCopyPublication = 0;
    session->cancelFullTextCopy();
    if (!lifetime || activation != m_activationId || m_session.get() != session)
        return {};
    return releaseSession();
}

void ScreenshotOcrController::activateImpl(
    ScreenshotActiveTool tool, ScreenshotClipboardService::PublicationId copyPublication) {
    if (tool == ScreenshotActiveTool::Markdown) {
        const auto settings = snow_shot::network::readCommunityCloudOcrSettings();
        if (settings.engine == QStringLiteral("vision")) {
            if (settings.outputFormat == QStringLiteral("html"))
                tool = ScreenshotActiveTool::Html;
#if SNOW_SHOT_ENABLE_LATEX_RECOGNITION
            if (settings.outputFormat == QStringLiteral("latex")) {
                const QString model =
                    snow_shot::storage::ScreenshotImageConversionSettings().visionModel();
                if (!model.isEmpty())
                    snow_shot::storage::ScreenshotRecognitionModelSettings().setLatexModel(model);
                tool = ScreenshotActiveTool::Latex;
            }
#endif
        }
    }
    const auto mode = recognitionModeForTool(tool);
    if (m_context.interaction.inactive() || !mode ||
        !snow_shot::app::editionRecognitionModeAvailable(static_cast<int>(*mode)) ||
        (tool == ScreenshotActiveTool::TextTranslation &&
         !snow_shot::app::edition::textTranslation))
        return;
    const QRect selection = m_context.selection.pixelSelection();
    if (selection.width() < 1 || selection.height() < 1) {
        showStatus(tr("Select an area to recognize"), false);
        return;
    }

    const auto key = currentCacheKey();
    const auto activation = ++m_activationId;
    const auto current = [self = QPointer(this), activation] {
        return self && activation == self->m_activationId;
    };
    if (!current())
        return;
    if (!m_active) {
        m_previousTool = m_context.interaction.activeTool();
        m_canvasStates.clear();
        m_context.displaySession.forEachOverlay(
            [this](qsizetype, ScreenshotOverlayWindow* overlay) {
                if (overlay == nullptr || overlay->canvas() == nullptr) {
                    return;
                }
                SnowCanvasWidget* canvas = overlay->canvas();
                m_canvasStates.push_back(
                    {canvas, canvas->canvasContentVisible(), canvas->interactionEnabled()});
                canvas->setInteractionEnabled(false);
                canvas->setCanvasContentVisible(false);
            });
        m_active = true;
        m_context.captureState.sessionState = ScreenshotSessionState::Editing;
        m_context.hideColorPicker();
        if (!current())
            return;
    }

    m_mode = *mode;
    clearOcrBackgroundFromOverlays();
    const bool ready = m_context.captureState.presentationSuppressed || ensureRecognitionWindow();
    // Showing the recognition window can synchronously cancel capture or switch tools.
    // In either case the newer transition owns both the tool and the window.
    if (!current())
        return;
    if (!ready || currentCacheKey() != key) {
        restorePreviousToolAfterFailure();
        return;
    }
    if (m_recognitionWindow) {
        m_recognitionWindow->clearOcrPresentation();
        m_recognitionWindow->clearTableSession();
        m_recognitionWindow->clearQrContents();
    }
    QElapsedTimer composition;
    composition.start();
    auto image = m_session->targetImage(key);
    if (image.isNull())
        image = composeScreenshotSourceSelection(m_context.displaySession, selection);
    auto target = selectionTarget(key, std::move(image));
    if (m_mode == Mode::Table) {
        snow_shot::diagnostics::logEvent(QStringLiteral("snow_shot.capture"),
                                         QStringLiteral("table.source_prepared"),
                                         {{QStringLiteral("composition_ms"), composition.elapsed()},
                                          {QStringLiteral("width"), target.image.width()},
                                          {QStringLiteral("height"), target.image.height()}});
    }
    if (!target.isValid()) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        if (current())
            restorePreviousToolAfterFailure();
        return;
    }

    // OCR and translation share a session mode, but the requested tool stays distinct.
    if (!current())
        return;
    m_context.commitTool(tool);
    if (!current())
        return;
    if (tool == ScreenshotActiveTool::Ocr)
        retainOcrImage(target.image, false);
    if (!current())
        return;
    m_session->setTarget(std::move(target));
    if (current())
        m_session->activate(*mode);
}

bool ScreenshotOcrController::copyRecognitionToClipboard(ScreenshotRecognitionCopy intent) {
    const auto displayed = m_session->displayedTextPresentation();
    return m_active && m_session->copyToClipboard(intent, displayed.get());
}

void ScreenshotOcrController::mergeTableSelection() {
    m_session->mergeTableSelection();
}

void ScreenshotOcrController::splitTableSelection() {
    m_session->splitTableSelection();
}

void ScreenshotOcrController::resetTable() {
    m_session->resetTable();
}

bool ScreenshotOcrController::openDocumentFile(std::function<void()> opened) {
    return m_session->openDocumentFile(std::move(opened));
}

bool ScreenshotOcrController::openSpreadsheetFile() {
    return m_session->openSpreadsheetFile();
}

void ScreenshotOcrController::undoTableEdit() {
    m_session->undoTableEdit();
}

void ScreenshotOcrController::redoTableEdit() {
    m_session->redoTableEdit();
}

void ScreenshotOcrController::undoTextEdit() {
    m_session->undoTextEdit();
}

void ScreenshotOcrController::redoTextEdit() {
    m_session->redoTextEdit();
}

void ScreenshotOcrController::setShowOriginalImage(bool show) {
    m_session->setShowOriginalImage(show);
}

void ScreenshotOcrController::beginTextEditing() {
    m_session->beginTextEditing();
}

void ScreenshotOcrController::toggleTextEditing() {
    m_session->toggleTextEditing();
}

void ScreenshotOcrController::beginTextTranslation() {
    m_session->beginTextTranslation();
}

void ScreenshotOcrController::endTextTranslation() {
    m_session->endTextTranslation();
}

void ScreenshotOcrController::openTranslationSettings() {
    m_session->openTranslationSettings();
}

void ScreenshotOcrController::resetTextEditing() {
    m_session->resetTextEditing();
}

void ScreenshotOcrController::applyTextFormatting(const QString& value) {
    m_session->applyTextFormatting(value);
}

void ScreenshotOcrController::applyTextTargetLanguage(const QString& language) {
    m_session->applyTextTargetLanguage(language);
}

void ScreenshotOcrController::requestTextTranslationServices() {
    m_session->requestTextTranslationServices();
}

void ScreenshotOcrController::applyTextTranslationService(const QString& service) {
    m_session->applyTextTranslationService(service);
}

void ScreenshotOcrController::applyTextPunctuation(const QString& value) {
    m_session->applyTextPunctuation(value);
}

bool ScreenshotOcrController::applyTextRecognitionModel(const QString& value, bool translate) {
    return m_session->applyTextRecognitionModel(value, translate);
}

bool ScreenshotOcrController::editing() const {
    return m_session->editing();
}

bool ScreenshotOcrController::translating() const {
    return m_session->translating();
}

bool ScreenshotOcrController::translationRequested() const {
    return m_session->translationRequested();
}

bool ScreenshotOcrController::hasTextResult() const {
    return m_session->hasTextResult();
}

QString ScreenshotOcrController::sourceTextDraft() const {
    return m_session->sourceTextDraft();
}

std::optional<ScreenshotRecognitionFileSnapshot> ScreenshotOcrController::fileExportSnapshot() {
    return m_session->fileExportSnapshot();
}

void ScreenshotOcrController::seedImportedResults(
    ScreenshotRecognitionResults results,
    const ScreenshotClipboardOriginalContent& originalContent) {
    const auto selection = m_context.selection.pixelSelection();
    if (selection.isEmpty())
        return;
    const auto key = currentCacheKey();
    auto image = composeScreenshotSourceSelection(m_context.displaySession, selection);
    if (image.isNull())
        return;
    m_importedTargetKey = key;
    m_importedPlainText = originalContent.text;
    m_importedFormattedDocument.reset();
    if (!originalContent.html.isEmpty() || !originalContent.text.isEmpty()) {
        m_importedFormattedDocument = std::make_shared<QTextDocument>();
        if (!originalContent.html.isEmpty())
            m_importedFormattedDocument->setHtml(originalContent.html);
        else if (originalContent.textFormat == snow_shot::storage::PinnedTextFormat::Markdown) {
            m_importedFormattedDocument =
                std::make_shared<snow_shot::presentation::ScreenshotInertDocument>();
            m_importedFormattedDocument->setMarkdown(originalContent.text,
                                                     QTextDocument::MarkdownDialectGitHub);
            m_importedPlainText = m_importedFormattedDocument->toPlainText();
        } else
            m_importedFormattedDocument->setPlainText(originalContent.text);
        if (m_importedPlainText.isEmpty())
            m_importedPlainText = m_importedFormattedDocument->toPlainText();
    }
    m_session->setTarget(selectionTarget(key, std::move(image)));
    results.key = key;
    m_session->seedRecognitionResults(results);
}

ScreenshotRecognitionResults ScreenshotOcrController::recognitionResultsSnapshot() const {
    if (!m_session->hasTarget(currentCacheKey()))
        return {};
    return m_session->recognitionResultsSnapshot();
}

void ScreenshotOcrController::setTextDraft(const QString& text) {
    m_session->setTextDraft(text);
}

void ScreenshotOcrController::handleQrLinkActivated(const QUrl& url) {
    const QString scheme = url.scheme().toLower();
    if (!qrModeActive() || !url.isValid() || url.isRelative() || url.host().isEmpty() ||
        (scheme != QStringLiteral("http") && scheme != QStringLiteral("https"))) {
        return;
    }
    if (!QDesktopServices::openUrl(url)) {
        showStatus(tr("Unable to open the recognized link"), true);
        return;
    }
    QTimer::singleShot(0, this, [this]() {
        if (qrModeActive()) {
            m_context.cancelCapture();
        }
    });
}

void ScreenshotOcrController::deactivate() {
    deactivateImpl(Deactivation::Hide);
}

void ScreenshotOcrController::deactivateForSelectionResize() {
    deactivateImpl(Deactivation::PreserveWindow);
}

void ScreenshotOcrController::deactivateImpl(Deactivation mode) {
    const auto activation = ++m_activationId;
    const QPointer<ScreenshotOcrController> self(this);
    if (mode == Deactivation::Invalidate)
        m_session->invalidate();
    else
        m_session->deactivate();
    if (!self || activation != m_activationId)
        return;
    if (!m_active && m_canvasStates.isEmpty() && !m_recognitionWindow) {
        return;
    }
    m_active = false;
    clearOcrBackgroundFromOverlays();
    if (mode != Deactivation::PreserveWindow) {
        m_recognitionWindow.reset();
        if (!self || activation != m_activationId)
            return;
    }
    m_context.displaySession.forEachOverlay([](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr && overlay->canvas() != nullptr) {
            overlay->canvas()->clearCursorForLayer(SnowCanvasCursorLayer::Host);
        }
    });
    for (const CanvasState& state : std::as_const(m_canvasStates)) {
        if (state.canvas != nullptr) {
            state.canvas->setCanvasContentVisible(state.contentVisible);
            state.canvas->setInteractionEnabled(state.interactionEnabled);
        }
    }
    m_canvasStates.clear();
}

void ScreenshotOcrController::invalidateSession() {
    m_importedTargetKey.clear();
    m_importedFormattedDocument.reset();
    m_importedPlainText.clear();
    deactivateImpl(Deactivation::Invalidate);
}

void ScreenshotOcrController::restorePreviousToolAfterFailure() {
    const ScreenshotActiveTool previousTool = m_previousTool;
    const QPointer<ScreenshotOcrController> self(this);
    deactivate();
    if (!self || m_active || m_context.interaction.inactive())
        return;
    // Only a failed switch from an existing recognition surface needs a tool change.
    if (isScreenshotRecognitionTool(m_context.interaction.activeTool()))
        m_context.commitTool(previousTool);
    if (self)
        updateOverlays();
}

void ScreenshotOcrController::updateOverlays() const {
    m_context.displaySession.forEachOverlay([](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr && overlay->canvas() != nullptr) {
            overlay->canvas()->update();
        }
    });
}

void ScreenshotOcrController::applyOcrBackgroundToOverlays(
    const std::shared_ptr<ScreenshotOcrPresentation>& presentation, QImage filteredImage,
    QRectF filteredImageCanvasRect) {
    if (m_backgroundPresentation != presentation) {
        m_filteredImage = {};
        m_filteredCanvasRect = {};
        m_backgroundPresentation = presentation;
    }
    if (!filteredImage.isNull()) {
        m_filteredImage = filteredImage;
        m_filteredCanvasRect =
            filteredImageCanvasRect.isValid() && !filteredImageCanvasRect.isEmpty()
                ? filteredImageCanvasRect.normalized()
                : (presentation != nullptr ? QRectF(presentation->selection) : QRectF());
    }
    m_context.displaySession.forEachOverlay([this, &presentation, &filteredImage,
                                             &filteredImageCanvasRect](
                                                qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr) {
            overlay->setScreenshotOcrVisible(!m_session->showOriginalImage());
            overlay->setScreenshotOcrBackground(presentation);
            if (!filteredImage.isNull()) {
                const QRectF canvasRect =
                    filteredImageCanvasRect.isValid() && !filteredImageCanvasRect.isEmpty()
                        ? filteredImageCanvasRect.normalized()
                        : (presentation != nullptr ? QRectF(presentation->selection) : QRectF());
                overlay->setScreenshotOcrFilteredImage(filteredImage, canvasRect);
            }
        }
    });
}

void ScreenshotOcrController::clearOcrBackgroundFromOverlays() {
    m_filteredImage = {};
    m_filteredCanvasRect = {};
    m_backgroundPresentation.reset();
    m_context.displaySession.forEachOverlay([](qsizetype, ScreenshotOverlayWindow* overlay) {
        if (overlay != nullptr) {
            overlay->clearScreenshotOcrBackground();
        }
    });
}

bool ScreenshotOcrController::ensureRecognitionWindow() {
    if (m_context.captureState.presentationSuppressed)
        return false;
    const QRect selection = m_context.selection.pixelSelection();
    const QString key = currentCacheKey();
    const QPointF center = QRectF(selection).center();
    const CapturedDisplayModel* display =
        m_context.geometry.displayForCanvasPoint(m_context.displaySession, center);
    if (display == nullptr) {
        display =
            m_context.geometry.displayForCanvasRect(m_context.displaySession, QRectF(selection));
    }
    if (display == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    ScreenshotOverlayWindow* overlay = m_context.displaySession.overlayForDisplay(display);
    if (overlay == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }
    QScreen* screen =
        ScreenshotGeometryMapper::screenForCaptureDisplay(display->name, display->physicalRect);
    if (screen == nullptr) {
        screen = overlay->screen();
    }
    if (screen == nullptr) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    const ScreenshotRecognitionWindow::Config config{
        .screen = screen,
        .transientOwner = overlay,
        .geometry = recognitionGeometryForDisplay(m_context.geometry, *display, QRectF(selection)),
        .canvasSelection = QRectF(selection),
        .screenshotToolbar = m_context.overlayCoordinator.toolbar(),
    };
    // Keep both new and reused windows alive through synchronous show/focus events.
    // A nested tool switch can retire this activation while present() is on the stack.
    const QPointer<ScreenshotOcrController> self(this);
    const auto activation = m_activationId;
    if (m_recognitionWindow && !m_session->hasTarget(key))
        m_recognitionWindow.reset();
    if (!self || activation != m_activationId)
        return false;
    auto window = std::move(m_recognitionWindow);
    if (!window)
        window = createRecognitionWindow();
    const bool presented = window->present(config);
    if (!self || activation != m_activationId)
        return false;
    if (!presented) {
        showStatus(tr("Unable to read the selected screenshot"), true);
        return false;
    }

    m_recognitionWindow = std::move(window);
    if (ScreenshotToolbarWindow* toolbar = m_context.overlayCoordinator.toolbar()) {
        toolbar->raise();
    }
    return true;
}

std::unique_ptr<ScreenshotRecognitionWindow> ScreenshotOcrController::createRecognitionWindow() {
    auto window = std::make_unique<ScreenshotRecognitionWindow>(
        ScreenshotRecognitionWindowActions{
            [this] {
                if (m_context.requestCancelViaShortcut)
                    m_context.requestCancelViaShortcut();
                else
                    m_context.cancelCapture();
            },
            [this](const QString& text) { setTextDraft(text); },
            [this](const ScreenshotTableCommandState& state) {
                m_session->handleTableCommandState(state);
            },
            [this](const QString& message) { showStatus(message, false); },
            [this](const QUrl& url) { handleQrLinkActivated(url); },
            [this]() { undoTextEdit(); },
            [this]() { redoTextEdit(); },
            [this](const QPointF& globalPosition) {
                return m_context.selectionResizeDragMode(
                    m_context.geometry.canvasPositionForLogicalPoint(m_context.displaySession,
                                                                     globalPosition));
            },
            [this](const QPointF& globalPosition) {
                return m_context.beginSelectionResize(
                    m_context.geometry.canvasPositionForLogicalPoint(m_context.displaySession,
                                                                     globalPosition));
            },
            [this](const QPointF& globalPosition) {
                m_context.updateSelectionResize(m_context.geometry.canvasPositionForLogicalPoint(
                    m_context.displaySession, globalPosition));
                updateRecognitionWindowGeometry();
            },
            [this](const QPointF& globalPosition) {
                m_context.finishSelectionResize(m_context.geometry.canvasPositionForLogicalPoint(
                    m_context.displaySession, globalPosition));
                updateRecognitionWindowGeometry();
            },
            []() {},
        },
        nullptr, ScreenshotRecognitionWindow::PresentationMode::TopLevelWindow,
        m_context.shortcutManager);
    window->setOriginalImagePreviewAboveSiblingProvider(
        [this]() -> QWidget* { return m_context.overlayCoordinator.toolbar(); });
    return window;
}

void ScreenshotOcrController::updateRecognitionWindowGeometry() {
    if (m_recognitionWindow == nullptr) {
        return;
    }
    const QRectF selection = m_context.selection.normalizedSelection();
    const CapturedDisplayModel* display =
        m_context.geometry.displayForCanvasPoint(m_context.displaySession, selection.center());
    if (display == nullptr) {
        display = m_context.geometry.displayForCanvasRect(m_context.displaySession, selection);
    }
    if (display == nullptr) {
        return;
    }
    static_cast<void>(m_recognitionWindow->updateSelectionGeometry(
        recognitionGeometryForDisplay(m_context.geometry, *display, selection), selection));
}

void ScreenshotOcrController::showStatus(const QString& message, bool error) const {
    if (m_context.captureState.presentationSuppressed)
        return;
    if (message.isEmpty()) {
        return;
    }
    if (error) {
        m_messages->error(QString::fromLatin1(kStatusMessageKey), message, {},
                          m_recognitionWindow.get());
    } else {
        m_messages->warning(QString::fromLatin1(kStatusMessageKey), message, {},
                            m_recognitionWindow.get());
    }
}

QJsonObject ScreenshotOcrController::workflowState() const {
    return m_session->workflowState();
}
QJsonObject ScreenshotOcrController::workflowResult() const {
    return m_session->workflowResult();
}
bool ScreenshotOcrController::editWorkflow(const QJsonObject& params) {
    return m_session->editWorkflow(params);
}
void ScreenshotOcrController::cancelWorkflow() {
    m_session->cancelWorkflow();
}
