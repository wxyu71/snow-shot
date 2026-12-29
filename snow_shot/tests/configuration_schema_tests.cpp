#include "snow_shot/storage/configurationschema.h"
#include "snow_shot/storage/shortcutmigration.h"
#include "snow_shot/shortcuts/screenshotshortcut.h"
#include "snow_shot/storage/configurationstore.h"
#include "snow_shot/storage/floatingtoolbarsettings.h"
#include "snow_shot/storage/radialmenusettings.h"
#include "snow_shot/storage/exporttasks.h"
#include "snow_shot/storage/screenshottoolbarlayout.h"
#include "snow_shot/storage/settingsadapters.h"
#include "snow_shot/app/edition.h"
#include "snow_shot/shortcuts/shortcutbinding.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <utility>

namespace {
using snow_shot::storage::ConfigurationSchema;
using snow_shot::storage::ConfigurationSchemaEntry;

void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

QString outputDirectory(QStandardPaths::StandardLocation location) {
    const QString directory = QStandardPaths::writableLocation(location);
    return directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)
                               : directory;
}

QJsonArray metadata() {
    constexpr const char* kinds[] = {"Boolean",    "Integer",      "String",
                                     "StringList", "ShortcutList", "Structured"};
    QJsonArray result;
    for (const auto& entry : ConfigurationSchema::entries()) {
        QJsonArray allowed;
        for (const auto& item : entry.allowedStringValues)
            allowed.append(item);
        QJsonValue range;
        if (entry.integerRange)
            range = QJsonArray{entry.integerRange->minimum, entry.integerRange->maximum,
                               entry.integerRange->step};
        QJsonValue value = entry.defaultValue;
        // The reference captures all actual factory results. Only these two
        // environment-dependent values use markers; they are checked separately.
        if (entry.key == QStringLiteral("screen_recording/video_save_directory"))
            value = QStringLiteral("$movies-directory");
        else if (entry.key == QStringLiteral("screenshot/image_save_directory"))
            value = QStringLiteral("$pictures-directory");
        result.append(QJsonObject{
            {QStringLiteral("key"), entry.key},
            {QStringLiteral("defaultValue"), value},
            {QStringLiteral("defaultJsonType"), static_cast<int>(entry.defaultValue.type())},
            {QStringLiteral("defaultStringIsNull"),
             entry.defaultValue.isString() && entry.defaultValue.toString().isNull()},
            {QStringLiteral("valueKind"),
             QString::fromLatin1(kinds[static_cast<int>(entry.valueKind)])},
            {QStringLiteral("integerRange"), range},
            {QStringLiteral("allowedStringValues"), allowed},
            {QStringLiteral("maximumListItems"), entry.maximumListItems},
        });
    }
    return result;
}

const QStringList& selectionOffsetKeys() {
    static const QStringList keys{QStringLiteral("screenshot_selection/shadow_offset_x"),
                                  QStringLiteral("screenshot_selection/shadow_offset_y"),
                                  QStringLiteral("screenshot_selection/border_offset_x"),
                                  QStringLiteral("screenshot_selection/border_offset_y")};
    return keys;
}

void selectionOffsetsAreSignedIntegers() {
    for (const auto& key : selectionOffsetKeys()) {
        require(ConfigurationSchema::defaultValue(key) == 0 &&
                    ConfigurationSchema::normalize(key, -64).valid &&
                    ConfigurationSchema::normalize(key, 64).valid &&
                    !ConfigurationSchema::normalize(key, -65).valid &&
                    !ConfigurationSchema::normalize(key, 65).valid &&
                    !ConfigurationSchema::normalize(key, 1.5).valid,
                "offsets default to zero and require signed integers in range");
    }
}

const QStringList& historyViewModeKeys() {
    static const QStringList keys{QStringLiteral("interface/screenshot_history_view_mode"),
                                  QStringLiteral("interface/pinned_window_management_view_mode")};
    return keys;
}


void customLayoutSettingsAreValidated() {
    const auto style = QStringLiteral("collage/custom_style");
    const auto direction = QStringLiteral("collage/custom_direction");
    const auto count = QStringLiteral("collage/custom_count");
    require(ConfigurationSchema::defaultValue(style) == QStringLiteral("grid") &&
                ConfigurationSchema::defaultValue(direction) == QStringLiteral("vertical") &&
                ConfigurationSchema::defaultValue(count).toInt(-1) == 0,
            "Custom defaults to a vertical grid with a pending count");
    require(ConfigurationSchema::normalize(style, QStringLiteral("masonry")).valid &&
                ConfigurationSchema::normalize(direction, QStringLiteral("horizontal")).valid &&
                !ConfigurationSchema::normalize(style, QStringLiteral("horizontal")).valid &&
                !ConfigurationSchema::normalize(direction, QStringLiteral("free")).valid &&
                ConfigurationSchema::normalize(count, 1).valid &&
                ConfigurationSchema::normalize(count, std::numeric_limits<int>::max()).valid &&
                !ConfigurationSchema::normalize(count, -1).valid &&
                !ConfigurationSchema::normalize(count, 1.5).valid,
            "Custom layout has separate style, direction and integral count domains");
    for (const auto* field : {"rows", "columns", "custom_grid_initialized"})
        require(
            !ConfigurationSchema::contains(QStringLiteral("collage/") + QString::fromLatin1(field)),
            "obsolete independent grid dimensions are no longer stored");
}

#ifdef Q_OS_WIN
// The original author baseline is intentionally immutable. Only the five
// reviewed Community-disabled toolbar actions may disappear from four
// affected Full-edition layouts. Compare all remaining data exactly.
QJsonObject communityToolbarBaseline(QJsonObject entry) {
    if (snow_shot::app::edition::isMini)
        return entry;

    const QString key = entry.value(QStringLiteral("key")).toString();
    const QString floating = QStringLiteral("floating_toolbar/layout");
    const QString pinned = QStringLiteral("pin_to_screen/action_tools_layout");
    const QString screenshot = QStringLiteral("screenshot_toolbar/action_tools_layout");
    const QString imageEditing = QStringLiteral("image_editing/action_tools_layout");
    if (key != floating && key != pinned && key != screenshot && key != imageEditing)
        return entry;

    const QSet<QString> unavailable{
        QStringLiteral("barcode-recognition"), QStringLiteral("table-recognition"),
        QStringLiteral("latex-recognition"), QStringLiteral("document-recognition"),
        QStringLiteral("convert-to-html")};
    QSet<QString> expectedRemoved = unavailable;
    if (key == floating)
        expectedRemoved.remove(QStringLiteral("document-recognition"));

    QJsonObject layout = entry.value(QStringLiteral("defaultValue")).toObject();
    require(layout.value(QStringLiteral("positions")).isArray() &&
                layout.value(QStringLiteral("hidden")).isArray(),
            "frozen original toolbar layout must contain positions and hidden arrays");
    QSet<QString> removed;
    const auto withoutUnavailable = [&unavailable, &removed](const QJsonArray& original) {
        QJsonArray retained;
        for (const auto& item : original) {
            if (unavailable.contains(item.toString()))
                removed.insert(item.toString());
            else
                retained.append(item);
        }
        return retained;
    };
    QJsonArray positions;
    for (const auto& group : layout.value(QStringLiteral("positions")).toArray()) {
        require(group.isArray(), "frozen toolbar positions must be arrays");
        const QJsonArray retained = withoutUnavailable(group.toArray());
        if (!retained.isEmpty())
            positions.append(retained);
    }
    layout.insert(QStringLiteral("positions"), positions);
    layout.insert(QStringLiteral("hidden"),
                  withoutUnavailable(layout.value(QStringLiteral("hidden")).toArray()));
    require(removed == expectedRemoved,
            "frozen toolbar baseline must retain exactly the reviewed disabled Community actions");
    const auto migrated =
        ConfigurationSchema::normalize(key, entry.value(QStringLiteral("defaultValue")));
    require(migrated.valid && migrated.changed && migrated.value == layout &&
                !ConfigurationSchema::normalize(key, migrated.value).changed,
            "legacy toolbar migration removes only the disabled actions and preserves group order");
    entry.insert(QStringLiteral("defaultValue"), layout);
    return entry;
}
#endif

void publicMetadataMatchesOriginal(const QJsonArray& allActual, [[maybe_unused]] bool exportTasksOnly = false) {
    require(ConfigurationSchema::defaultValue(QStringLiteral("screenshot_ui/selection_grid_guide_line_color")) ==
                QStringLiteral("#4096FF00"),
            "selection grid guide retains the upstream RGBA default");
    // The Community safety policy makes startup registration opt-in on every
    // platform, including Windows. The original-author fixtures stay frozen.
    require(
        !ConfigurationSchema::defaultValue(QStringLiteral("system/auto_start_at_boot")).toBool(),
        "Community auto-start must default off in both editions on all platforms");
    require(ConfigurationSchema::defaultValue(QStringLiteral("system/launch_as_administrator")) == QJsonValue(false) &&
                ConfigurationSchema::defaultValue(QStringLiteral("mcp/enabled")) == QJsonValue(false),
            "Local administrator launch and MCP must require explicit opt-in");
    require(ConfigurationSchema::defaultValue(QStringLiteral("capture_history/retention_mode")) == QJsonValue(QStringLiteral("full")) &&
                ConfigurationSchema::defaultValue(QStringLiteral("pinned_history/enabled")) == QJsonValue(true),
            "Local screenshot and pinned histories default on; explicit user settings remain editable");

#ifdef Q_OS_WIN
    QFile file(QString::fromUtf8(SNOW_SCHEMA_BASELINE_JSON));
    require(file.open(QIODevice::ReadOnly), "the original schema metadata fixture must open");
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(file.readAll(), &error);
    require(error.error == QJsonParseError::NoError && document.isObject(),
            "the original schema metadata fixture must be valid JSON");
    const auto fixture = document.object();
    require(fixture.value(QStringLiteral("originalSourceSha256")).toString() ==
                QStringLiteral("8ceb23d8125a6c950b33f3a486629fdcb5844939b2f1f1bdff5376ac77c1ca8f"),
            "the reference must come from the frozen original initializer");
    require(fixture.value(QStringLiteral("edition")).toString() ==
                (snow_shot::app::edition::isMini ? QStringLiteral("mini") : QStringLiteral("full")),
            "the reference must match the linked storage edition");
    // The frozen original grid keys were superseded upstream by three
    // independent custom layout preferences, checked in
    // customLayoutSettingsAreValidated() for both editions.
    const auto isReplacedLayoutKey = [](QStringView key) {
        return key == u"collage/rows" || key == u"collage/columns" ||
               key == u"collage/custom_grid_initialized" || key == u"collage/custom_style" ||
               key == u"collage/custom_direction" || key == u"collage/custom_count";
    };
    const auto includeEntry = [exportTasksOnly, &isReplacedLayoutKey](QStringView key) {
        return !isReplacedLayoutKey(key) &&
               !snow_shot::storage::shortcutMigration::retiredPinKey(key) &&
               key != u"screenshot_shortcuts/copy_to_clipboard" && key != u"storage/schema_version" &&
               (!exportTasksOnly || key.startsWith(u"export_tasks/"));
    };
    QJsonArray expected;
    for (const auto& entry : fixture.value(QStringLiteral("entries")).toArray()) {
        if (includeEntry(entry.toObject().value(QStringLiteral("key")).toString()))
            expected.append(entry);
    }
    // Validate the one additive Community translation preference separately.
    QJsonArray actual;
    int priorityEntries = 0;
    for (const auto& value : allActual) {
        const auto entry = value.toObject();
        if (entry.value(QStringLiteral("key")) == QJsonValue(QStringLiteral("screenshot_translation/provider_priority"))) {
            ++priorityEntries;
            require(entry.value(QStringLiteral("defaultValue")) == QJsonObject{} &&
                        entry.value(QStringLiteral("valueKind")) == QJsonValue(QStringLiteral("Structured")) &&
                        entry.value(QStringLiteral("allowedStringValues")).toArray().isEmpty(),
                    "translation priority is an additive structured preference");
            continue;
        }
        const auto key = entry.value(QStringLiteral("key")).toString();
#if SNOW_SHOT_ENABLE_TEXT_TRANSLATION
        if (key == snow_shot::storage::TranslationPageSettings::textFontSizeKey)
            continue;
#endif
        // New wheel size and selection offsets have independent exact
        // validation in desktopToolLayouts() and selectionOffsetsAreSignedIntegers().
        if (!isReplacedLayoutKey(key) &&
            !snow_shot::storage::shortcutMigration::retiredPinKey(key) &&
            key != u"screenshot_shortcuts/copy_to_clipboard" && key != u"storage/schema_version" &&
            key != snow_shot::storage::radialMenuButtonSizeKey() &&
            key != u"screenshot_ui/toolbar_tooltip_delay" &&
            key != u"screen_recording/merge_consecutive_text" &&
            !historyViewModeKeys().contains(key) && !selectionOffsetKeys().contains(key) &&
            !key.startsWith(u"silent_execution/") && key != u"image_editing/crop_effect" &&
            key != u"screenshot_shortcuts/open_in_another_app")
            actual.append(value);
    }
    require(priorityEntries == (snow_shot::app::edition::isMini ? 0 : 1),
            "only the Full edition adds the translation priority preference");
    // Both frozen Windows fixtures already contain the annotation cycle shortcut.
    // Validate its runtime contract independently and compare every baseline row.
    const QString communityKey =
        QStringLiteral("drawing_shortcuts/cycle_annotation_tool_options");
    bool foundCommunityKey = false;
    for (const auto& value : actual) {
        const auto entry = value.toObject();
        if (entry.value(QStringLiteral("key")).toString() != communityKey)
            continue;
        require(!foundCommunityKey, "Community shortcut schema key must be unique");
        foundCommunityKey = true;
        // The raw descriptor stores "Tab" as a StringList, but buildEntries()
        // materializes all drawing shortcuts as typed ShortcutList objects.
        // Validate the runtime contract rather than the intermediate descriptor.
        const QJsonValue storedDefault = entry.value(QStringLiteral("defaultValue"));
        const auto bindings = snow_shot::shortcuts::shortcutBindingsFromJson(storedDefault, false);
        const auto normalized = ConfigurationSchema::normalize(communityKey, storedDefault);
        require(
            entry.value(QStringLiteral("valueKind")).toString() == QStringLiteral("ShortcutList") &&
                bindings == snow_shot::shortcuts::ShortcutBindingList{QStringLiteral("Tab")} &&
                storedDefault == snow_shot::shortcuts::shortcutBindingsToJson(bindings) &&
                normalized.valid && !normalized.changed && normalized.value == storedDefault &&
                entry.value(QStringLiteral("maximumListItems")).toInt() == 2,
            "Community annotation cycle shortcut must retain its typed Tab default");
    }
    require(foundCommunityKey, "Community annotation cycle shortcut must be present");
    if (exportTasksOnly) {
        QJsonArray filtered;
        for (const auto& value : actual) {
            if (includeEntry(value.toObject().value(QStringLiteral("key")).toString()))
                filtered.append(value);
        }
        actual = filtered;
    }
    if (actual.size() != expected.size()) {
        std::cerr << "schema entries: actual=" << actual.size() << " expected=" << expected.size()
                  << '\n';
        const auto keys = [](const QJsonArray& entries) {
            QSet<QString> result;
            for (const auto& entry : entries)
                result.insert(entry.toObject().value(QStringLiteral("key")).toString());
            return result;
        };
        const auto actualKeys = keys(actual);
        const auto expectedKeys = keys(expected);
        for (const auto& key : actualKeys - expectedKeys)
            std::cerr << "missing fixture key: " << key.toStdString() << '\n';
        for (const auto& key : expectedKeys - actualKeys)
            std::cerr << "unexpected fixture key: " << key.toStdString() << '\n';
    }
    require(actual.size() == expected.size(),
            "original schema entry counts must match");
    int changedEntries = 0;
    for (qsizetype i = 0; i < expected.size(); ++i) {
        QJsonObject expectedEntry = communityToolbarBaseline(expected.at(i).toObject());
        const auto key = expectedEntry.value(QStringLiteral("key")).toString();
        // Keep the original-author fixture unchanged for regression provenance.
        // Preserve original enabled local histories. Review only Community's
        // opt-in startup, manual unsigned-release updates and toolbar filtering.
        if (key == QStringLiteral("system/auto_start_at_boot")) {
            require(expectedEntry.value(QStringLiteral("defaultValue")).toBool(),
                    "the upstream startup default must remain enabled");
            expectedEntry.insert(QStringLiteral("defaultValue"), false);
        }
        if (key == QStringLiteral("updates/mode")) {
            require(expectedEntry.value(QStringLiteral("defaultValue")) == QStringLiteral("next_launch"),
                    "the upstream update default must remain next_launch");
            expectedEntry.insert(QStringLiteral("defaultValue"), QStringLiteral("manual"));
        }
        if (actual.at(i).toObject() != expectedEntry) {
            ++changedEntries;
            // Show multiple independent schema mismatches in a single native CI
            // run instead of iterating through one failing fixture row per run.
            if (changedEntries <= 12) {
                std::cerr << "schema metadata changed at entry " << i << ": "
                          << key.toStdString() << "\nactual: "
                          << QJsonDocument(actual.at(i).toObject()).toJson().constData()
                          << "expected: " << QJsonDocument(expectedEntry).toJson().constData();
            }
        }
    }
    require(changedEntries == 0,
            "unreviewed original schema metadata differences remain (see all listed keys)");
#else
    // The frozen field-by-field references are native Windows Full/Mini runs.
    // Other hosts still exercise the common contracts and native defaults below.
    require(allActual.size() == ConfigurationSchema::entries().size(),
            "every native entry must expose complete metadata");
#endif
}

void sharedShortcutSchemaRemainsUnique() {
    const auto copy = QStringLiteral("screenshot_shortcuts/copy_to_clipboard");
    require(ConfigurationSchema::currentVersion() == 14 &&
                ConfigurationSchema::defaultValue(copy) ==
                    ConfigurationSchema::normalize(copy, QJsonArray{QStringLiteral("Ctrl+C")}).value,
            "v14 reserves Enter and leaves Ctrl+C for the copy setting");
    QSet<QString> registered;
    for (const auto& action : snow_shot::shortcuts::screenshotShortcuts) {
        require(!registered.contains(action.key()) &&
                    action.targets != snow_shot::shortcuts::ShortcutTargets{},
                "each shortcut has a distinct registration and a target");
        registered.insert(action.key());
        if (action.section == snow_shot::shortcuts::ShortcutSection::Shared)
            require(ConfigurationSchema::contains(action.key()) &&
                        !ConfigurationSchema::contains(QStringLiteral("pin_to_screen_shortcuts/") + action.id),
                    "shared action has only one persisted binding");
    }
    for (const auto& entry : ConfigurationSchema::entries())
        if (entry.key.startsWith(u"screenshot_shortcuts/"))
            require(registered.contains(entry.key), "every screenshot shortcut is registered");
    const auto microphone = QStringLiteral("screen_recording/microphone_device_id");
    require(ConfigurationSchema::defaultValue(microphone) == QStringLiteral("") &&
                ConfigurationSchema::normalize(microphone, QStringLiteral(" USB 01 ")).value ==
                    QStringLiteral(" USB 01 ") &&
                !ConfigurationSchema::normalize(microphone, 1).valid,
            "microphone IDs remain opaque and local");
}

void toolbarLayoutsNormalizeOnce() {
    using Kind = snow_shot::storage::ScreenshotToolbarLayoutKind;
    namespace toolbar = snow_shot::storage::toolbar;
    for (const auto kind :
         {Kind::DrawingTools, Kind::ActionTools, Kind::PinnedActionTools,
          Kind::ImageEditingActionTools, Kind::FloatingTools, Kind::RecordingActionTools}) {
        const auto key = toolbar::key(kind);
        const auto& defaults = toolbar::defaultLayout(kind);
        require(toolbar::kindForKey(key) == kind &&
                    ConfigurationSchema::defaultValue(key) == toolbar::toJson(defaults),
                "the schema and toolbar must have the same defaults");
        auto ids = toolbar::itemIds(kind);
        auto input = defaults;
        input.positions[0].append(QStringLiteral("obsolete-tool"));
        input.positions[0].append(input.positions.last().first());
        input.hidden.append(input.positions.first().first());
        const auto first = ConfigurationSchema::normalize(key, toolbar::toJson(input));
        const auto second = ConfigurationSchema::normalize(key, first.value);
        require(first.valid && second.valid && second.value == first.value,
                "normalizing a customized toolbar twice must preserve the first result");
        const auto layout = toolbar::fromJson(first.value.toObject());
        auto actual = layout.hidden;
        for (const auto& position : layout.positions) {
            for (const auto& id : position)
                require(!toolbar::requiresOwnPosition(id, kind) || position.size() == 1,
                        "separators and duration must stay standalone");
            actual.append(position);
        }
        actual.sort();
        ids.sort();
        require(actual == ids && actual.removeDuplicates() == 0,
                "each supported control must appear exactly once in positions or hidden");
    }
}

void toolbarTooltipDelayIsValidatedAndPersisted() {
    using snow_shot::storage::ConfigurationStore;
    const auto key = QStringLiteral("screenshot_ui/toolbar_tooltip_delay");
    const auto normal = QStringLiteral("normal");
    const auto immediate = QStringLiteral("immediate");
    require(ConfigurationSchema::defaultValue(key) == normal &&
                ConfigurationSchema::normalize(key, normal).valid &&
                ConfigurationSchema::normalize(key, immediate).valid &&
                !ConfigurationSchema::normalize(key, QStringLiteral("slow")).valid &&
                !ConfigurationSchema::normalize(key, 0).valid,
            "toolbar tooltip delay defaults to Normal and accepts just the two modes");
    QTemporaryDir directory;
    require(directory.isValid(), "tooltip delay requires an isolated configuration directory");
    const QString file = directory.filePath(QStringLiteral("settings.json"));
    {
        ConfigurationStore store(file, true, true);
        require(store.value(key) == normal && store.setValue(key, immediate) &&
                    store.flushNow().success,
                "save the immediate tooltip preference");
    }
    require(ConfigurationStore(file, true, false).value(key) == immediate,
            "restore the saved toolbar tooltip delay");
}

void historyViewModesAreValidatedAndPersisted() {
    using snow_shot::storage::ConfigurationStore;
    const auto& keys = historyViewModeKeys();
    const auto list = QStringLiteral("list");
    const auto grid = QStringLiteral("grid");
    for (const auto& key : keys) {
        require(ConfigurationSchema::defaultValue(key) == list &&
                    ConfigurationSchema::normalize(key, list).valid &&
                    ConfigurationSchema::normalize(key, grid).valid &&
                    !ConfigurationSchema::normalize(key, QStringLiteral("unknown")).valid &&
                    !ConfigurationSchema::normalize(key, 1).valid,
                "view settings default to List and accept only supported view names");
    }
    QTemporaryDir directory;
    require(directory.isValid(), "view settings require an isolated configuration directory");
    const QString file = directory.filePath(QStringLiteral("settings.json"));
    ConfigurationStore store(file, true, true);
    require(store.setValue(keys[0], grid) && store.flushNow().success,
            "save the screenshot grid preference");
    ConfigurationStore reopened(file, true, false);
    require(reopened.value(keys[0]) == grid && reopened.value(keys[1]) == list,
            "a saved screenshot view is restored independently of the pinned view");
}

#if SNOW_SHOT_ENABLE_TEXT_TRANSLATION
void translationTextSizeIsValidatedAndPersisted() {
    using snow_shot::storage::ConfigurationStore;
    using snow_shot::storage::TranslationPageSettings;
    const auto& key = TranslationPageSettings::textFontSizeKey;
    require(ConfigurationSchema::defaultValue(key) == 0 &&
                ConfigurationSchema::normalize(key, 0).valid &&
                !ConfigurationSchema::normalize(key, 11).valid &&
                ConfigurationSchema::normalize(key, 12).valid &&
                ConfigurationSchema::normalize(key, 48).valid &&
                !ConfigurationSchema::normalize(key, 49).valid,
            "translation size supports theme sizing and bounded logical pixels");
    QTemporaryDir directory;
    require(directory.isValid(), "translation size requires isolated storage");
    const QString file = directory.filePath(QStringLiteral("settings.json"));
    {
        ConfigurationStore store(file, true, true);
        require(store.value(key) == 0 && store.setValue(key, 26) && store.flushNow().success,
                "persist the chosen translation size");
    }
    ConfigurationStore reopened(file, true, false);
    require(reopened.value(key) == 26, "restore the chosen size from disk");
}
#endif

void entryReferencesAndCopiesRemainIndependent() {
    const auto& entries = ConfigurationSchema::entries();
    require(!entries.isEmpty(), "the schema must contain entries");
    const auto* storage = entries.constData();
    QSet<QString> keys;
    bool checkedAllowedValues = false;
    bool checkedObject = false;
    bool checkedArray = false;
    for (const auto& entry : entries) {
        require(!entry.key.isEmpty() && !keys.contains(entry.key),
                "schema keys must remain nonempty and unique");
        keys.insert(entry.key);
        require(ConfigurationSchema::entry(entry.key) == &entry &&
                    ConfigurationSchema::contains(entry.key) &&
                    ConfigurationSchema::defaultValue(entry.key) == entry.defaultValue,
                "indexed lookups must return the canonical entry and default");
        ConfigurationSchemaEntry copy = entry;
        copy.key[0] = QChar(u'#');
        require(copy.key != entry.key && ConfigurationSchema::entry(entry.key) == &entry,
                "copied keys must detach from immutable schema text");
        if (!entry.allowedStringValues.isEmpty() && !entry.allowedStringValues.front().isEmpty()) {
            copy.allowedStringValues[0][0] =
                entry.allowedStringValues.front().front() == QChar(u'#') ? QChar(u'?')
                                                                         : QChar(u'#');
            require(copy.allowedStringValues != entry.allowedStringValues,
                    "copied allowed values must detach from immutable schema text");
            checkedAllowedValues = true;
        }
        if (entry.defaultValue.isObject()) {
            auto object = copy.defaultValue.toObject();
            object.insert(QStringLiteral("schema-test-copy"), true);
            copy.defaultValue = object;
            require(copy.defaultValue != entry.defaultValue,
                    "copied JSON object defaults must remain independent");
            checkedObject = true;
        } else if (entry.defaultValue.isArray()) {
            auto array = copy.defaultValue.toArray();
            array.append(QStringLiteral("schema-test-copy"));
            copy.defaultValue = array;
            require(copy.defaultValue != entry.defaultValue,
                    "copied JSON array defaults must remain independent");
            checkedArray = true;
        }
    }
    auto detachedEntries = entries;
    detachedEntries[0].key = QStringLiteral("schema-test-replacement");
    require(entries.constData() == storage && &ConfigurationSchema::entries() == &entries &&
                ConfigurationSchema::entry(entries.front().key) == &entries.front(),
            "lookups and detached vector copies must preserve canonical entry addresses");
    require(checkedAllowedValues && checkedObject && checkedArray,
            "copy independence must cover option strings and structured defaults");
}

void nativeDefaultsRemainIntact(const QString& movies, const QString& pictures) {
    require(ConfigurationSchema::defaultValue(
                QStringLiteral("screen_recording/video_save_directory")) == movies &&
                ConfigurationSchema::defaultValue(
                    QStringLiteral("screenshot/image_save_directory")) == pictures,
            "directory factories must preserve eager native defaults before application/test-mode "
            "changes");
    require(
        ConfigurationSchema::defaultValue(QStringLiteral("text_recognition/resident_process")) ==
                QJsonValue(!snow_shot::app::edition::isMini) &&
            ConfigurationSchema::defaultValue(
                QStringLiteral("pin_to_screen/automatic_text_recognition")) ==
                QJsonValue(!snow_shot::app::edition::isMini),
        "edition-specific default booleans must remain intact");
#ifdef Q_OS_WIN
    require(ConfigurationSchema::defaultValue(QStringLiteral("updates/mode")) == QStringLiteral("manual"),
            "Community Windows must not schedule unsigned automatic updates");
#endif
#ifdef Q_OS_MACOS
    require(ConfigurationSchema::defaultValue(QStringLiteral("updates/mode")) ==
                    QStringLiteral("next_launch") &&
                ConfigurationSchema::defaultValue(QStringLiteral(
                    "screenshot_ui/selection_display_unit")) == QStringLiteral("logical_pixels"),
            "native macOS update and coordinate defaults must remain intact");
    for (const auto& binding : {std::pair{"global_shortcuts/screenshot", 18u},
                                std::pair{"global_shortcuts/screenshot_copy", 19u},
                                std::pair{"global_shortcuts/pin_clipboard_content", 20u},
                                std::pair{"global_shortcuts/restore_last_closed_windows", 20u}}) {
        const auto values = snow_shot::shortcuts::shortcutBindingsFromJson(
            ConfigurationSchema::defaultValue(QString::fromLatin1(binding.first)), true);
        require(values.size() == 1 &&
                    values.front().physicalKeys.value(
                        snow_shot::shortcuts::ShortcutPlatform::MacOS) == binding.second,
                "macOS physical shortcut bindings must remain attached to their defaults");
    }
#endif
}
void committedStyleKeysAreBatched() {
    using snow_shot::storage::ConfigurationStore;
    QTemporaryDir directory;
    require(directory.isValid(), "create temporary transaction settings");
    ConfigurationStore store(directory.filePath(QStringLiteral("config.json")), true, true);
    const auto textKey = QStringLiteral("drawing/text_style");
    const auto arrowKey = QStringLiteral("drawing/arrow_style");
    const auto original = store.snapshot();
    const QJsonObject text{{QStringLiteral("font_size"), 29}};
    const QJsonObject arrow{{QStringLiteral("stroke_width"), 7}};
    const QMap<QString, QJsonValue> edits{{textKey, text}, {arrowKey, arrow}};
    const QStringList expectedKeys{arrowKey, textKey};
    QVector<QStringList> batches;
    QVector<QMap<QString, QJsonValue>> observed;
    QStringList individual;
    QObject::connect(&store, &ConfigurationStore::committedKeysChanged, &store,
                     [&](const QStringList& keys) {
                         batches.append(keys);
                         observed.append(store.snapshot());
                     });
    QObject::connect(&store, &ConfigurationStore::valueChanged, &store,
                     [&](const QString& key, const QJsonValue&) { individual.append(key); });

    require(store.setValues(edits) && batches.size() == 1 &&
                batches.front() == expectedKeys && individual == expectedKeys &&
                observed.front().value(textKey) == text && observed.front().value(arrowKey) == arrow,
            "one batch notification observes both committed style values");
    require(store.setValues(edits) && batches.size() == 1 && individual == expectedKeys,
            "unchanged values emit neither batch nor individual notifications");
    store.suspendWrites(true);
    require(!store.setValue(textKey, original.value(textKey)) && batches.size() == 1 &&
                individual == expectedKeys,
            "rejected writes emit no change notifications");
    store.suspendWrites(false);

    individual.clear();
    require(store.applySnapshot(original) && batches.size() == 2 &&
                batches.back().contains(textKey) && batches.back().contains(arrowKey) &&
                individual == batches.back() &&
                observed.back().value(textKey) == original.value(textKey) &&
                observed.back().value(arrowKey) == original.value(arrowKey),
            "snapshot replacement emits one batch with committed reset values");
}

void suspendedConfigurationResumesPendingPreferencesOnce() {
    QTemporaryDir temporary;
    require(temporary.isValid(), "resume test needs isolated storage");
    snow_shot::storage::ConfigurationStore store(temporary.filePath(QStringLiteral("config.json")),
                                      true, true, 60000);
    const auto key = QStringLiteral("pin_to_screen/rectangular_text_selection_when_displayed");
    const bool original = store.value(key).toBool();
    int resumed = 0;
    QObject::connect(&store, &snow_shot::storage::ConfigurationStore::writesResumed, &store, [&] {
        require(!store.writesSuspended(), "resume observers must see writable storage");
        ++resumed;
        require(store.setValue(key, !store.value(key).toBool()),
                "a pending preference can be written from the resume observer");
    });
    store.suspendWrites(false);
    require(resumed == 0, "an already writable store must not emit a resume event");
    store.suspendWrites(true);
    store.suspendWrites(true);
    require(resumed == 0 && store.writesSuspended() && !store.setValue(key, !original) &&
                store.value(key).toBool() == original,
            "suspending writes blocks the pending preference without emitting resume");
    store.suspendWrites(false);
    require(resumed == 1 && store.value(key).toBool() != original,
            "resuming writes retries the pending preference exactly once");
    store.suspendWrites(false);
    require(resumed == 1, "duplicate resume does not retry an accepted preference");
    store.suspendWrites(true);
    store.suspendWrites(false);
    require(resumed == 2 && store.value(key).toBool() == original &&
                store.flushNow().success,
            "a subsequent storage move resumes once and preserves normal persistence");
}

void pendingWorkerChangesPrecedeObserverTransition() {
    using snow_shot::storage::ConfigurationStore;
    QTemporaryDir directory;
    require(directory.isValid(), "create temporary pending transaction settings");
    ConfigurationStore store(directory.filePath(QStringLiteral("config.json")), true, true);
    const auto textKey = QStringLiteral("drawing/text_style");
    const auto arrowKey = QStringLiteral("drawing/arrow_style");
    const QJsonObject text{{QStringLiteral("font_size"), 29}};
    const QJsonObject arrow{{QStringLiteral("stroke_width"), 7}};
    QStringList events;
    QObject::connect(&store, &ConfigurationStore::committedKeysChanged, &store,
                     [&](const QStringList& keys) { events.append(keys); });
    bool workerAccepted = false;
    std::thread worker([&] { workerAccepted = store.setValue(textKey, text); });
    worker.join();
    require(workerAccepted && events.isEmpty(), "worker notification waits for store thread");
    store.afterPendingChanges([&] {
        require(events == QStringList{textKey}, "worker commit delivered before transition");
        events.append(QStringLiteral("transition"));
        require(store.setValue(arrowKey, arrow), "transition can write under recursive lock");
    });
    QCoreApplication::processEvents();
    require(events == QStringList{textKey, QStringLiteral("transition"), arrowKey},
            "queued delivery must not repeat or reorder committed notifications");
}

void boundStylesMigrateOnceAndSurviveRestart() {
    using namespace snow_shot::storage;
    QTemporaryDir directory;
    require(directory.isValid(), "create temporary style settings");
    const auto path = directory.filePath(QStringLiteral("snow-shot.json"));
    const auto textKey = QStringLiteral("drawing/text_style");
    const auto arrowKey = QStringLiteral("drawing/arrow_style");
    const auto serial = QStringLiteral("drawing/serial_number_text_style");
    const auto bubble = QStringLiteral("drawing/speech_bubble_text_style");
    const auto shape = QStringLiteral("drawing/shape_text_style");
    const auto label = QStringLiteral("drawing/arrow_text_style");
    const auto boundArrow = QStringLiteral("drawing/serial_number_arrow_style");
    const QJsonObject text{{QStringLiteral("font_size"), 29},
                           {QStringLiteral("horizontal_align"), 2},
                           {QStringLiteral("vertical_align"), 2},
                           {QStringLiteral("bold"), true}};
    const QJsonObject arrow{{QStringLiteral("stroke_width"), 7}, {QStringLiteral("arrow_type"), 1}};
    const QJsonObject priorShape{{QStringLiteral("font_size"), 17}};
    auto centered = text;
    centered.remove(QStringLiteral("horizontal_align"));
    centered.remove(QStringLiteral("vertical_align"));
    // Exercise opening an actual previous-version preferences file as well as importing it.
    const auto legacyPath = directory.filePath(QStringLiteral("legacy.json"));
    {
        QFile file(legacyPath);
        const QJsonObject document{
            {QStringLiteral("storage"), QJsonObject{{QStringLiteral("schema_version"), 12}}},
            {QStringLiteral("drawing"), QJsonObject{{QStringLiteral("text_style"), text},
                                                    {QStringLiteral("arrow_style"), arrow}}}};
        require(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(document).toJson()) > 0,
                "write previous-version preferences");
    }
    {
        ConfigurationStore legacy(legacyPath, true, true);
        require(legacy.value(shape) == text && legacy.value(serial) == text &&
                    legacy.value(boundArrow) == arrow && legacy.value(bubble) == centered &&
                    legacy.value(label) == centered && legacy.flushNow().success,
                "opening existing settings seeds all five profiles from saved standalone styles");
    }
    require(ConfigurationStore(legacyPath, true, false).value(shape) == text,
            "the migrated preferences remain after a second launch");
    ConfigurationStore store(path, true, true);
    require(store.applySnapshot({{textKey, text}, {arrowKey, arrow}, {shape, priorShape}}, 12),
            "import the previous schema with custom standalone styles");
    require(store.value(serial) == text && store.value(shape) == priorShape &&
                store.value(label) == centered && store.value(bubble) == centered &&
                store.value(boundArrow) == arrow,
            "migration seeds missing styles, centers the two inside labels and retains existing "
            "settings");
    require(store.setValue(textKey, QJsonObject{}) && store.setValue(arrowKey, QJsonObject{}) &&
                store.setValue(label, priorShape) && store.flushNow().success,
            "persist independent edits before reopening");
    const ConfigurationStore reopened(path, true, false);
    require(reopened.value(textKey).toObject().isEmpty() &&
                reopened.value(arrowKey).toObject().isEmpty() &&
                reopened.value(label) == priorShape && reopened.value(serial) == text &&
                reopened.value(bubble) == centered && reopened.value(boundArrow) == arrow,
            "a restart preserves the migrated profiles independently of later edits");
}

void desktopToolLayouts() {
    using namespace snow_shot::storage;
    using snow_shot::app::edition::textTranslation;
    const auto& wheelIds = radialMenuToolIds();
    const auto floatingIds = floatingToolbarItemIds();
    const auto alwaysOnTop =
        QStringLiteral("global_shortcuts/toggle_window_under_cursor_always_on_top");
    const auto wheelTrigger = QStringLiteral("global_shortcuts/radial_menu");
    const auto openSettings = QStringLiteral("global_shortcuts/open_settings");
    const auto translation = QStringLiteral("global_shortcuts/translate_selected_text");
    const auto shortcutWithoutBinding = QStringLiteral("global_shortcuts/screenshot_quick_save");
    require(wheelIds.contains(shortcutWithoutBinding) &&
                floatingIds.contains(shortcutWithoutBinding) && !wheelIds.contains(wheelTrigger) &&
                !floatingIds.contains(wheelTrigger) && !wheelIds.contains(openSettings) &&
                !floatingIds.contains(openSettings),
            "current shortcut actions are assignable independently of bindings");
    require(wheelIds.contains(translation) == textTranslation &&
                floatingIds.contains(translation) == textTranslation,
            "the tool inventories reflect the linked edition");
    require(!floatingIds.contains(alwaysOnTop) && !floatingIds.contains(radialMenuMainWindowId()),
            "the desktop toolbar excludes wheel-specific tools");
#ifdef Q_OS_WIN
    require(wheelIds.contains(alwaysOnTop) &&
                !radialMenuLayoutToJson(defaultRadialMenuLayout()).contains(alwaysOnTop),
            "Windows Always on Top is assignable and hidden by default");
#else
    require(!wheelIds.contains(alwaysOnTop), "only Windows offers Always on Top");
#endif
    for (const auto& legacy :
         {QStringLiteral("latex-recognition"), QStringLiteral("barcode-recognition"),
          QStringLiteral("table-recognition"), QStringLiteral("convert-to-markdown"),
          QStringLiteral("convert-to-html")}) {
        require(floatingIds.contains(legacy) == snow_shot::app::editionActionToolAvailable(legacy),
                "each existing toolbar-only action keeps its edition support");
    }

    const auto sizeKey = radialMenuButtonSizeKey();
    require(ConfigurationSchema::defaultValue(sizeKey) == QStringLiteral("medium") &&
                ConfigurationSchema::normalize(sizeKey, QStringLiteral("small")).valid &&
                ConfigurationSchema::normalize(sizeKey, QStringLiteral("medium")).valid &&
                ConfigurationSchema::normalize(sizeKey, QStringLiteral("large")).valid &&
                !ConfigurationSchema::normalize(sizeKey, QStringLiteral("unknown")).valid &&
                !ConfigurationSchema::normalize(sizeKey, 1).valid,
            "wheel buttons default to medium and accept only the three named sizes");

    const auto key = radialMenuLayoutKey();
    const auto defaults = ConfigurationSchema::defaultValue(key).toArray();
    require(defaults.size() == 16 &&
                defaults.at(0) == QStringLiteral("global_shortcuts/screenshot") &&
                defaults.at(8) == radialMenuMainWindowId() && defaults.at(9).isNull(),
            "the wheel persists stable slots and explicit gaps");
    QJsonArray badLayout{shortcutWithoutBinding,
                         QJsonValue(),
                         shortcutWithoutBinding,
                         wheelTrigger,
                         42,
                         QStringLiteral("unknown-tool"),
                         radialMenuMainWindowId()};
    const auto normalized = ConfigurationSchema::normalize(key, badLayout);
    const auto repaired = normalized.value.toArray();
    require(normalized.valid && repaired.size() == 16 && repaired.at(0) == shortcutWithoutBinding &&
                repaired.at(1).isNull() && repaired.at(2).isNull() && repaired.at(3).isNull() &&
                repaired.at(4).isNull() && repaired.at(5).isNull() &&
                repaired.at(6) == radialMenuMainWindowId() && repaired.at(15).isNull(),
            "malformed and duplicate assignments clear in place");
    const auto empty = ConfigurationSchema::normalize(key, QJsonArray{});
    require(empty.valid && empty.value.toArray().size() == 16 &&
                empty.value.toArray().at(0).isNull() && empty.value.toArray().at(8).isNull() &&
                !ConfigurationSchema::normalize(key, QJsonObject{}).valid,
            "an empty wheel is stored distinctly from a missing or invalid setting");

    const auto floatingKey = QStringLiteral("floating_toolbar/layout");
    const QJsonArray legacyPositions{
        QJsonArray{QStringLiteral("pin-to-screen"), QStringLiteral("screenshot-delay")},
        QJsonArray{QStringLiteral("text-recognition")}};
    const QJsonArray legacyHidden{
        QStringLiteral("record-screen"),        QStringLiteral("screenshot"),
        QStringLiteral("scrolling-screenshot"), QStringLiteral("text-translation"),
        QStringLiteral("latex-recognition"),    QStringLiteral("barcode-recognition"),
        QStringLiteral("table-recognition")};
    const auto toolbar = ConfigurationSchema::normalize(
        floatingKey, QJsonObject{{QStringLiteral("positions"), legacyPositions},
                                 {QStringLiteral("hidden"), legacyHidden}});
    const auto toolbarLayout = toolbar.value.toObject();
    const auto hidden = toolbarLayout.value(QStringLiteral("hidden")).toArray();
    require(toolbar.valid && toolbarLayout.value(QStringLiteral("positions")) == legacyPositions &&
                hidden.at(0) == QStringLiteral("record-screen") &&
                hidden.at(1) == QStringLiteral("screenshot") &&
                hidden.contains(shortcutWithoutBinding),
            "older toolbar groups and hidden order survive expansion");
    // A single nested QJsonArray in braces may select the array copy/move
    // constructor instead of producing an array of arrays on some compilers.
    const QJsonArray group{QStringLiteral("pin-to-screen"), shortcutWithoutBinding};
    QJsonArray visiblePositions;
    visiblePositions.append(QJsonValue(group));
    const auto allVisible = QJsonObject{{QStringLiteral("positions"), visiblePositions},
                                        {QStringLiteral("hidden"), QJsonArray{}}};
    const auto inputPositions = allVisible.value(QStringLiteral("positions")).toArray();
    require(inputPositions.size() == 1 && inputPositions.at(0).isArray() &&
                inputPositions.at(0).toArray() == group,
            "custom toolbar fixture must contain exactly one nested group");
    const auto customResult = ConfigurationSchema::normalize(floatingKey, allVisible);
    const auto customized = customResult.value.toObject();
    require(customResult.valid &&
                customized.value(QStringLiteral("positions")).toArray().at(0) == QJsonValue(group) &&
                !customized.value(QStringLiteral("hidden")).toArray().contains(shortcutWithoutBinding),
            "a newly assigned toolbar tool can stay visible in a saved group");
    const auto repeated = ConfigurationSchema::normalize(floatingKey, customized);
    require(repeated.valid && repeated.value == customResult.value,
            "normalizing a saved custom toolbar again preserves its layout");
}

} // namespace

int main(int argc, char** argv) {
    const QString movies = outputDirectory(QStandardPaths::MoviesLocation);
    const QString pictures = outputDirectory(QStandardPaths::PicturesLocation);
    QCoreApplication application(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    const auto before = metadata();
#ifdef Q_OS_WIN
    if (application.arguments().contains(QStringLiteral("--export-tasks-only"))) {
        publicMetadataMatchesOriginal(before, true);
        return 0;
    }
#endif
    publicMetadataMatchesOriginal(before);
    const auto mergeText = QStringLiteral("screen_recording/merge_consecutive_text");
    require(ConfigurationSchema::defaultValue(mergeText) == false &&
                ConfigurationSchema::normalize(mergeText, true).valid &&
                !ConfigurationSchema::normalize(mergeText, QStringLiteral("true")).valid,
            "consecutive text grouping is an opt-in boolean in both editions");
    sharedShortcutSchemaRemainsUnique();
    toolbarLayoutsNormalizeOnce();
    toolbarTooltipDelayIsValidatedAndPersisted();
    historyViewModesAreValidatedAndPersisted();
    customLayoutSettingsAreValidated();
    selectionOffsetsAreSignedIntegers();
#if SNOW_SHOT_ENABLE_TEXT_TRANSLATION
    translationTextSizeIsValidatedAndPersisted();
#endif
    nativeDefaultsRemainIntact(movies, pictures);
    entryReferencesAndCopiesRemainIndependent();
    desktopToolLayouts();
    committedStyleKeysAreBatched();
    suspendedConfigurationResumesPendingPreferencesOnce();
    pendingWorkerChangesPrecedeObserverTransition();
    boundStylesMigrateOnceAndSurviveRestart();
    require(metadata() == before, "copy mutation must not change any public schema field");
    return 0;
}
