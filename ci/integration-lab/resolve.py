"""Reviewed, path-specific first-pass resolutions; run only in the pinned CI merge."""
import json
import subprocess
from pathlib import Path

BASE = "bd5ea7d4fc3258703df307154dd840adddf1800f"


def git(*args):
    return subprocess.check_output(["git", *args], text=True)


def stages():
    entries = {}
    for line in git("ls-files", "-u").splitlines():
        meta, path = line.split("\t", 1)
        _, _, stage = meta.split()
        entries.setdefault(path, set()).add(int(stage))
    return entries


def write_resolution(path, content):
    assert stages().get(path) == {1, 2, 3}, path
    Path(path).write_text(content, encoding="utf-8")
    git("add", "--", path)
    print("Resolved reviewed documentation:", path)


policy = json.loads(git("show", f"{BASE}:.github/upstream-protection.json"))
for path in sorted(set(policy["deleted_files"]) & stages().keys()):
    # Only honor a previously documented deliberate Community deletion.
    assert stages()[path] == {1, 3}, path
    git("rm", "-f", "--", path)
    print("Preserved protected Community deletion:", path)

# Community publishes Inno only. No MSIX build or distribution is supported.
path = "docs/snow-shot-msix.md"
assert stages()[path] == {1, 3}
git("rm", "-f", "--", path)
print("Preserved Community non-MSIX documentation deletion:", path)

# Upstream README changes are official clone/build links and a translation
# acknowledgement. Keep Community links; carry the acknowledgement as upstream
# attribution without making a new provider or upstream service a dependency.
for path, note in (
    ("README.md", "\n## Acknowledgments\n\nThe upstream project acknowledges Bilibili's [Index Translate](https://index-translate.bilibili.com/) free translation API.\n"),
    ("README.zh-CN.md", "\n## 致谢\n\n上游项目感谢哔哩哔哩提供免费的翻译 API：[Index Translate](https://index-translate.bilibili.com/)。\n"),
):
    write_resolution(path, git("show", f":2:{path}").rstrip() + "\n" + note)

# Adopt the upstream drawing-module terminology but retain Community build,
# testing, CI, release, security and licensing requirements.
path = "AGENTS.md"
ours = git("show", f":2:{path}")
old = "- `snow_image/`, `ant_design_qt/`, `snow_draw_engine_qt/` – Qt/C++ libraries; each has its own `CMakeLists.txt`, `tests/`, and license file."
new = "- `snow_image/`, `ant_design_qt/`, `snow_draw_qt/` – Qt/C++ libraries; each has its own `CMakeLists.txt`, `tests/`, and license file.\n- `snow-draw-engine/` and `snow_draw_qt/` are sibling Git submodules. The first owns the Rust workspace and C API, the second owns the Qt canvas. Run focused drawing crate tests inside `snow-draw-engine/`."
assert ours.count(old) == 1
ours = ours.replace(old, new)
old = "`ant_design_qt/`, `snow_draw_engine_qt/`, and `snow_memory/`"
assert ours.count(old) == 1
ours = ours.replace(old, "`ant_design_qt/`, `snow-draw-engine/`, `snow_draw_qt/`, and `snow_memory/`")
write_resolution(path, ours)


# Reconcile individual diff3 hunks, preserving all automatically merged context.
import re
HUNK = re.compile(r"^<<<<<<< ours\n(.*?)^\|\|\|\|\|\|\| base\n(.*?)^=======\n(.*?)^>>>>>>> theirs\n", re.M | re.S)


def resolve_hunks(path, handlers, post=None):
    assert stages()[path] == {1, 2, 3}, path
    git("checkout", "--conflict=diff3", "--", path)
    text = Path(path).read_text(encoding="utf-8")
    hunks = list(HUNK.finditer(text))
    assert len(hunks) == len(handlers), (path, len(hunks))
    for match, handler in reversed(list(zip(hunks, handlers))):
        replacement = handler(*match.groups())
        text = text[:match.start()] + replacement + text[match.end():]
    assert not any(marker in text for marker in ("<<<<<<< ours", "||||||| base", ">>>>>>> theirs")), path
    if post:
        text = post(text)
    Path(path).write_text(text, encoding="utf-8")
    git("add", "--", path)
    print("Resolved reviewed source hunks:", path)


def additive(ours, base, theirs):
    assert not base.strip(), base
    return ours + theirs


def retain_version(ours, base, theirs):
    assert ours == 'set(SNOW_SHOT_VERSION "1.6.3-beta.2")\n'
    assert theirs == 'set(SNOW_SHOT_VERSION "1.8.4")\n'
    # Do not accidentally publish a version during integration.
    return ours


resolve_hunks("CMakeLists.txt", [retain_version])
resolve_hunks("snow_shot/CMakeLists.txt", [additive])
resolve_hunks("snow_shot/src/storage/configurationschema.cpp", [additive])


def meter_api(ours, base, theirs):
    assert "meter.try_update(" in ours and "meter.fetch_update(" in base
    assert "self.shared.sources" in theirs and theirs.count("meter.fetch_update(") == 1
    return theirs.replace("meter.fetch_update(", "meter.try_update(")


resolve_hunks("snow-crates/crates/snow-audio-recorder/src/control.rs", [meter_api, meter_api])
resolve_hunks("snow_shot/include/snow_shot/storage/capturehistorytypes.h", [additive])


def history_list(ours, base, theirs):
    assert "CaptureHistorySource::OnlineOcr})" in ours
    assert "CaptureHistorySource::OpenedInImageEditing})" in theirs
    return ours.replace("CaptureHistorySource::OnlineOcr})",
                        "CaptureHistorySource::OnlineOcr,\n          CaptureHistorySource::OpenedInImageEditing})")


resolve_hunks("snow_shot/src/storage/capturehistoryrepository.cpp", [additive, history_list])


def fixture_runtime(ours, base, theirs):
    assert "if (!cached)" in ours and "runtimes/1.5.3/" in ours
    assert "kCurrentRuntimeVersion" in theirs
    return "            if (!cached) {\n" + "".join("    " + line + "\n" for line in theirs.splitlines()) + "            }\n"


resolve_hunks("snow_shot/tests/screenshot_ocr_assets_tests.cpp", [fixture_runtime])


def retain_test(ours, base, theirs):
    assert ("futureVersion" in ours or "currentVersion" in ours) and "futureVersion" in theirs
    return ours


def remove_duplicate_future(text):
    line = "    const int futureVersion = ConfigurationStore::currentSchemaVersion() + 1;\n"
    assert text.count(line) == 1
    return text.replace(line, "", 1)


resolve_hunks("snow_shot/tests/free_translation_tests.cpp",
              [retain_test, retain_test, retain_test], remove_duplicate_future)



# GPUI moved out of the upstream root and is not a Community distribution
# target. Preserve the two atomic-API compatibility changes as a portable,
# checked patch for the independently maintained optional adapter.
import tempfile
import tarfile
import io

gpui_paths = [
    "snow-draw-engine-gpui/src/gpu_wake.rs",
    "snow-draw-engine-gpui/src/smart_erase.rs",
]
for path in gpui_paths:
    assert stages()[path] == {1, 2}, path
patch = git("diff", "--no-ext-diff",
            "16e874fd8a070d70e50efc0e80eaaf8d1d52d50c",
            "4becdf31cad26b94f39e54530aa4e22faffc56c2",
            "--", *gpui_paths)
assert patch.count(".fetch_update(") == patch.count(".try_update(") == 2
patch = patch.replace("a/snow-draw-engine-gpui/", "a/").replace("b/snow-draw-engine-gpui/", "b/")
with tempfile.TemporaryDirectory() as tmp:
    archive = subprocess.check_output(
        ["git", "archive", "e838169bbcb2457e449583609c5ac8f01e0c44c3",
         "src/gpu_wake.rs", "src/smart_erase.rs"])
    with tarfile.open(fileobj=io.BytesIO(archive)) as tar:
        tar.extractall(tmp, filter="data")
    subprocess.run(["git", "apply", "--check", "-"], input=patch.encode(),
                   cwd=tmp, check=True)
patch_path = Path("docs/patches/snow-draw-gpui-atomic-api.patch")
patch_path.parent.mkdir(parents=True, exist_ok=True)
patch_path.write_text(
    "# Checked against mg-chao/snow-draw-gpui e838169bbcb2457e449583609c5ac8f01e0c44c3\n"
    "# Optional GPUI adapter only; not part of the Windows Community package.\n" + patch,
    encoding="utf-8")
git("add", "--", str(patch_path))
git("rm", "-f", "--", *gpui_paths)
print("Preserved optional GPUI atomic compatibility patch; removed relocated root paths.")



# Translation: keep independently configured provider selection and fallback,
# while integrating upstream's free-provider per-job queue/deadline handling.
def translation_start(ours, base, theirs):
    assert "m_activeModelId" in ours and "createFreeTranslationJob()" in theirs
    return ours + (
        "    if (model == freeTranslationId && !m_freeTranslationJob)\n"
        "        m_freeTranslationJob = SnowShotApiClient::createFreeTranslationJob();\n"
    )


def translation_dispatch(ours, base, theirs):
    assert "if (token != 0) {" in ours and "m_freeTranslationJob);" in theirs
    return ours.replace("            });\n", (
        "            },\n"
        "            model == freeTranslationId ? m_freeTranslationJob : nullptr);\n"
    ))


def finish_free_before_fallback(text):
    old = "void TranslationJob::advanceAutomaticProvider(const SnowShotTranslationResult& result) {\n"
    assert text.count(old) == 1
    return text.replace(old, old + (
        "    if (m_client) {\n"
        "        if (const auto job = std::exchange(m_freeTranslationJob, {}))\n"
        "            m_client->finishFreeTranslationJob(*job);\n"
        "    }\n"
    ))


resolve_hunks("snow_shot/src/app/translationservice.cpp",
              [translation_start, translation_dispatch], finish_free_before_fallback)


def api_signature(ours, base, theirs):
    assert "googleTranslationId" in ours and "FreeTranslationJob" in theirs
    old = '    if (input.model.startsWith(QStringLiteral("translation:")))\n'
    assert theirs.count(old) == 1
    return theirs.replace(old, (
        '    if (input.model == snow_shot::translation::googleTranslationId ||\n'
        '        input.model.startsWith(QStringLiteral("translation:")))\n'
    ))


def api_completion(ours, base, theirs):
    assert "Retry-After" in ours and "recordFreeTranslationOutcome" in theirs
    marker = "    if (request->freeTranslation &&"
    assert ours.count(marker) == 1
    return ours[:ours.index(marker)] + theirs


resolve_hunks("snow_shot/src/network/snowshotapiclient.cpp", [api_signature, api_completion])


# Retain production exclusion of the test-only overlay capture command switch.
def scrolling_exclusion(ours, base, theirs):
    assert "SNOW_SHOT_CONTROLLER_LIFETIME_TESTS" in ours and "--e2e-allow-overlay-capture" in theirs
    return (
        "        bool captureApplicationUi = context.captureUiInScrollingScreenshot();\n"
        "#ifdef SNOW_SHOT_CONTROLLER_LIFETIME_TESTS\n"
        "        captureApplicationUi = captureApplicationUi ||\n"
        '            QCoreApplication::arguments().contains(QStringLiteral("--e2e-allow-overlay-capture"));\n'
        "#endif\n"
        "        if (captureApplicationUi)\n"
        "            return;\n"
    )


resolve_hunks("snow_shot/src/presentation/capture/screenshotscrollingcapturecontroller.cpp",
              [scrolling_exclusion])


# New upstream presentation lifecycle, adapted to the local ConfigurationStore
# signal (Community has no official cloud/remote settings transaction API).
def selected_text_connection(ours, base, theirs):
    assert "valueChanged" in ours and "finishCapturePresentation" in theirs
    return (
        "            &SelectedTextTranslationCoordinator::finishCapturePresentation);\n"
        "    connect(&configuration, &storage::ConfigurationStore::valueChanged, this,\n"
        "            [this](const QString& key, const QJsonValue&) {\n"
        "                if (key != kMasterKey && key != kStandaloneKey)\n"
        "                    return;\n"
        "                cancelCapture();\n"
        "                if (!m_configuration.value(kMasterKey).toBool() ||\n"
        "                    !m_configuration.value(kStandaloneKey).toBool())\n"
        "                    m_window->close();\n"
        "            });\n"
    )


def selected_text_lifecycle(ours, base, theirs):
    assert "m_configuration.value(kMasterKey)" in ours and "finishCapturePresentation" in theirs
    start = "void SelectedTextTranslationCoordinator::finishCapturePresentation(const QString& text) {\n"
    assert theirs.count(start) == 1
    return theirs.replace(start, start + (
        "    if (m_shutdown || !m_configuration.value(kMasterKey).toBool()) {\n"
        "        m_screen.clear();\n"
        "        return;\n"
        "    }\n"
    ))


resolve_hunks("snow_shot/src/presentation/services/selectedtexttranslationcoordinator.cpp",
              [selected_text_connection, selected_text_lifecycle])


# Integrate new pin/context menu reset fields through the existing local reset
# adapter, without resurrecting ConfigurationWriteOrigin or cloud sync.
def reset_pin_style(ours, base, theirs):
    assert "PinImageRendering" in theirs and "sectionDefaults(reset)" in ours
    return theirs


def reset_pin_border(ours, base, theirs):
    assert "pin_to_screen/border_width" in theirs
    return theirs


def reset_context_menu(ours, base, theirs):
    assert "kContextMenuMergeKey" in theirs
    old = "configuration.defaultValue(kContextMenuMergeKey)}},\n            storage::ConfigurationWriteOrigin::Reset);"
    assert theirs.count(old) == 1
    return theirs.replace(old, "configuration.defaultValue(kContextMenuMergeKey)}});")


resolve_hunks("snow_shot/src/presentation/settings/settingsbackend.cpp",
              [reset_pin_style, reset_pin_border, reset_context_menu])


# Community intentionally verifies cached executables and uses the configured
# OCR model rather than the old deferred/fallback downloader. The new language-
# specific runtime checks outside these hunks are preserved by Git.
def secure_ocr_assets(ours, base, theirs):
    assert "CacheLock lock(options.cacheRoot)" in ours and "tryCachedFallback" in theirs
    return ours


def no_deferred_ocr(ours, base, theirs):
    assert "m_deferred" in theirs
    return ours


resolve_hunks("snow_shot/src/presentation/ocr/screenshotocrassets.cpp", [secure_ocr_assets])
resolve_hunks("snow_shot/src/presentation/ocr/screenshotocrrecognitionservice.cpp",
              [no_deferred_ocr, no_deferred_ocr])



# History grid/list refactor: route Online OCR through the same typed actions
# as the other history operations, retaining the two distinct history sources.
def use_upstream(ours, base, theirs):
    return theirs


def use_community(ours, base, theirs):
    return ours


def replace_once(text, old, new):
    assert text.count(old) == 1, old[:160]
    return text.replace(old, new, 1)


def history_actions(text):
    text = replace_once(text, "EntryActionId::ImageCompression,\n                                                 EntryActionId::CopyImagePath,",
                        "EntryActionId::ImageCompression,\n                                                 EntryActionId::OnlineOcr,\n                                                 EntryActionId::CopyImagePath,")
    text = replace_once(text, "    case EntryActionId::CopyImagePath:\n",
                        """    case EntryActionId::OnlineOcr:
        return {.objectName = QStringLiteral("screenshotHistoryEntryOnlineOcr"),
                .text = tr("Online OCR"),
                .icon = custom_outlined_icons::Markdown(),
                .enabled = hasResult,
                .visible = snow_shot::app::editionActionToolAvailable(QStringLiteral("convert-to-markdown"))};
    case EntryActionId::CopyImagePath:
""")
    text = replace_once(text, "    case EntryActionId::CopyImagePath: {\n",
                        """    case EntryActionId::OnlineOcr:
        emit onlineOcrRequested(id);
        break;
    case EntryActionId::CopyImagePath: {
""")
    return text


# This file has been comprehensively refactored upstream. The only Community
# additions are the two sources and the Online OCR action; reapply those
# explicitly to the new shared grid/list action architecture.
path = "snow_shot/src/presentation/components/screenshothistorypagewidget.cpp"
up = git("show", f":3:{path}")
ours = git("show", f":2:{path}")
assert "onlineOcrRequested(id)" in ours
up = replace_once(up, '    case storage::CaptureHistorySource::OpenedInImageEditing:\n        return QStringLiteral("image-editing");',
                  '    case storage::CaptureHistorySource::LocalOcr:\n        return QStringLiteral("local-ocr");\n    case storage::CaptureHistorySource::OnlineOcr:\n        return QStringLiteral("online-ocr");\n    case storage::CaptureHistorySource::OpenedInImageEditing:\n        return QStringLiteral("image-editing");')
up = replace_once(up, '        case storage::CaptureHistorySource::OpenedInImageEditing:\n',
                  '        case storage::CaptureHistorySource::LocalOcr:\n            m_sourceLabel->setText(HistoryEntryWidget::tr("Local OCR"));\n            break;\n        case storage::CaptureHistorySource::OnlineOcr:\n            m_sourceLabel->setText(HistoryEntryWidget::tr("Online OCR"));\n            break;\n        case storage::CaptureHistorySource::OpenedInImageEditing:\n')
for include in ours.splitlines():
    if include.startswith("#include ") and "edition" in include and include not in up:
        up = include + "\n" + up
write_resolution(path, history_actions(up))
path = "snow_shot/include/snow_shot/presentation/components/historypagecommon.h"
text = Path(path).read_text(encoding="utf-8")
text = replace_once(text, "    ImageCompression,\n", "    ImageCompression,\n    OnlineOcr,\n")
Path(path).write_text(text, encoding="utf-8")
git("add", "--", path)

# Rebase Community background OCR on the new recognition session ownership and
# explicit tool activation. Retain the immutable pixel snapshot/clipboard
# publication ordering and ensure OCR history does not leak automated capture.
def ocr_header_context(ours, base, theirs):
    return theirs + ours


def ocr_header_public(ours, base, theirs):
    assert "activateImageConversion" in ours and not theirs
    return ours.replace("    void activateImageConversion(SnowShotImageConversionFormat format);\n", "")


def ocr_header_owner(ours, base, theirs):
    assert "m_backgroundOcr" in ours and "unique_ptr" in theirs
    return theirs + ours[ours.index("    // Deliberately"):]


resolve_hunks("snow_shot/include/snow_shot/presentation/screenshotocrcontroller.h",
              [ocr_header_context, ocr_header_public, ocr_header_owner])

path = "snow_shot/src/presentation/ocr/screenshotocrcontroller.cpp"
ours = git("show", f":2:{path}")
up = git("show", f":3:{path}")
# Preserve all Community-only include dependencies.
for include in ours.splitlines():
    if include.startswith("#include ") and include not in up and (
        "communitycloudocrsettings" in include or "baidupaddleocrclient" in include
        or "settingsadapters" in include or "widgets/message.h" in include
        or include in ("#include <QCursor>", "#include <QUrl>", "#include <QWidget>")
    ):
        up = include + "\n" + up
start = ours.index("bool ScreenshotOcrController::backgroundOnlineOcrBusy()")
end = ours.index("QString ScreenshotOcrController::currentCacheKey()", start)
background = ours[start:end]
start = ours.index("void ScreenshotOcrController::retainOcrImage(")
end = ours.index("void ScreenshotOcrController::activateMode(", start)
retain = ours[start:end]
marker = "QString ScreenshotOcrController::currentCacheKey() const {"
up = replace_once(up, marker, background + retain + marker)
up = replace_once(up, "ScreenshotOcrController::~ScreenshotOcrController() {\n",
                  "ScreenshotOcrController::~ScreenshotOcrController() {\n"
                  "    if (m_backgroundOcr)\n        m_backgroundOcr->cancel();\n"
                  "    delete m_backgroundMessageHost.data();\n")
# The session signal is retained by the Community session implementation.
up = replace_once(up, "ScreenshotOcrController::~ScreenshotOcrController() {",
                  "ScreenshotOcrController::~ScreenshotOcrController() {")
marker = "    const auto mode = recognitionModeForTool(tool);\n"
up = replace_once(up, marker, """    if (tool == ScreenshotActiveTool::Markdown) {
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
""" + marker)
marker = "    m_session->setTarget(std::move(target));\n"
up = replace_once(up, marker, "    if (tool == ScreenshotActiveTool::Ocr)\n"
                  "        retainOcrImage(target.image, false);\n"
                  "    if (!current())\n        return;\n" + marker)
# The Community markdownCopied signal is an independent addition; connect it
# each time an owned recognition session is installed, not only at construction.
marker = "    connect(m_session.get(), &ScreenshotRecognitionSessionController::recognitionResultsChanged,\n            this, &ScreenshotOcrController::workflowStateChanged);\n"
up = replace_once(up, marker, marker +
                  "    connect(m_session.get(), &ScreenshotRecognitionSessionController::markdownCopied,\n"
                  "            this, &ScreenshotOcrController::markdownCopied);\n")
write_resolution(path, up)

def screenshot_controller_includes(ours, base, theirs):
    assert "customaimodelconfiguration" in ours and "capturehistoryrepository" in theirs
    return theirs + '#include "snow_shot/customaimodelconfiguration.h"\n'


def screenshot_controller_context(ours, base, theirs):
    return theirs + ours


def screenshot_controller_post(text):
    marker = "    const bool copyAndEnd = intent == RecognitionIntent::CopyAndEnd;\n"
    text = replace_once(text, marker, """
    if (tool == ScreenshotActiveTool::Markdown && !m_mcpObserving &&
        m_ocrController->startBackgroundOnlineOcr())
        return;

""" + marker)
    return text


resolve_hunks("snow_shot/src/presentation/services/screenshotcontroller.cpp",
              [screenshot_controller_includes, screenshot_controller_context, use_upstream, use_upstream],
              screenshot_controller_post)

# Upstream's export coordinator owns immutable jobs and the UI may detach at
# submission. Preserve the Community's live notification preference when the
# job actually finishes; retain the new coordinator's auto-exit lifecycle.
path = "snow_shot/src/presentation/recording/screenrecordingcontroller.cpp"
up = git("show", f":3:{path}")
up = replace_once(up, "            notifyExportCompleted(request.destination, request.notify);",
                  "            notifyExportCompleted(request.destination,\n"
                  "                                  snow_shot::storage::RecordingSettings().notifyAfterExportCompletes());")
write_resolution(path, up)

# Configuration tests: preserve frozen original fixtures, explicit Community
# policy tests and migration tests while taking upstream's new feature probes.
def schema_intro(ours, base, theirs):
    assert "communityToolbarBaseline" in ours and "historyViewModeKeys()" in theirs
    helper = theirs[:theirs.index("void publicMetadataMatchesOriginal(")]
    return helper + ours.replace("const QJsonArray& allActual)",
        "const QJsonArray& allActual, [[maybe_unused]] bool exportTasksOnly = false)")


def schema_entries(ours, base, theirs):
    assert "priorityEntries" in ours and "includeEntry" in theirs
    # The full comparison must still validate Community additions even for
    # export-only mode; the filtered comparison is performed afterward.
    return ours


def schema_post(text):
    # Git may have automatically inserted upstream's initial filtered array
    # before the Community array. Keep one array, filtered only after the
    # Community-specific validations; preserve upstream's separate key tests.
    marker = "#ifdef Q_OS_WIN\n    const auto includeEntry = [exportTasksOnly]"
    if marker in text:
        start = text.index(marker) + len("#ifdef Q_OS_WIN\n")
        end = text.index("    QFile file(QString::fromUtf8(SNOW_SCHEMA_BASELINE_JSON));", start)
        text = text[:start] + text[end:]
    text = replace_once(text, "    const auto expected = fixture.value(QStringLiteral(\"entries\")).toArray();",
                        """    const auto includeEntry = [exportTasksOnly](QStringView key) {
        return !exportTasksOnly || key.startsWith(u"export_tasks/");
    };
    QJsonArray expected;
    for (const auto& entry : fixture.value(QStringLiteral("entries")).toArray()) {
        if (includeEntry(entry.toObject().value(QStringLiteral("key")).toString()))
            expected.append(entry);
    }""")
    text = replace_once(text, "        actual.append(value);\n",
                        """        const auto key = entry.value(QStringLiteral("key")).toString();
#if SNOW_SHOT_ENABLE_TEXT_TRANSLATION
        if (key == snow_shot::storage::TranslationPageSettings::textFontSizeKey)
            continue;
#endif
        if (!historyViewModeKeys().contains(key) && !key.startsWith(u"silent_execution/"))
            actual.append(value);
""")
    text = replace_once(text, '    require(foundCommunityKey, "Community annotation cycle shortcut must be present");\n',
                        """    require(foundCommunityKey, "Community annotation cycle shortcut must be present");
    if (exportTasksOnly) {
        QJsonArray filtered;
        for (const auto& value : actual) {
            if (includeEntry(value.toObject().value(QStringLiteral("key")).toString()))
                filtered.append(value);
        }
        actual = filtered;
    }
""")
    return text


resolve_hunks("snow_shot/tests/configuration_schema_tests.cpp",
              [schema_intro, schema_entries, use_community, use_community, use_community],
              schema_post)

# Keep the Community's canonical Online OCR migration assertions. The new
# Image Editing visibility/placement contracts are tested separately below.
resolve_hunks("snow_shot/tests/image_conversion_tests.cpp",
              [use_community, use_community, use_community])

print("Remaining paths after reviewed resolutions:", len(stages()))
for path in sorted(stages()):
    if stages()[path] == {1, 2, 3}:
        git("checkout", "--conflict=diff3", "--", path)
        # Log only conflict hunks, not whole source files.
        data = Path(path).read_text(encoding="utf-8", errors="replace").splitlines()
        hunks = []
        current = None
        for line in data:
            if line.startswith("<<<<<<<"):
                current = [line]
            elif current is not None:
                current.append(line)
                if line.startswith(">>>>>>>"):
                    hunks.append(current)
                    current = None
        print(f"--- {path}: {len(hunks)} conflict hunks ---")
        for hunk in hunks:
            if len(hunk) <= 100:
                print("\n".join(hunk))
            else:
                print("\n".join(hunk[:45] + ["... [truncated; artifact has full diff] ..."] + hunk[-45:]))
