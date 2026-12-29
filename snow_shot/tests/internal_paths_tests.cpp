#include "snow_shot/storage/storagemigration.h"
#include "snow_shot/app/singleinstancecoordinator.h"
#include "snow_shot/storage/internalpaths.h"
#include "snow_shot/storage/applicationstorage.h"
#include "snow_shot/storage/exportfilecache.h"
#include "snow_shot/storage/storageusagetracker.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QLocalServer>
#include <QProcess>
#include <QTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimeZone>
#include <cstdlib>
#include <iostream>

#ifdef Q_OS_WIN
#include "windows_junction_test_support.h"
#endif

namespace {
using namespace snow_shot;

void require(bool value, const char* message) {
    if (!value) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

void put(const QString& path, const QByteArray& bytes) {
    QFile file(path);
    require(QDir().mkpath(QFileInfo(file).absolutePath()) && file.open(QIODevice::WriteOnly) &&
                file.write(bytes) == bytes.size(),
            "create fixture");
}

QByteArray contents(const QString& path) {
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "open fixture");
    return file.readAll();
}

void checkSelection(const QDir& bin, const QString& blocked) {
    storage::PathInputs input{bin.path(), blocked};
    input.packaged = false;
    const auto marker = bin.filePath(input.markerName);
    put(blocked, "blocked");
    put(marker, "\xef\xbb\xbfportable\n");
    const auto request = storage::inspectStorageLayout(input);
    require(!QFileInfo::exists(request.requestedPortable),
            "inspection does not create live directories");
    const auto paths = storage::prepareStorageLayout(request);
    require(paths.portable() &&
                paths.defaultDirectory == bin.filePath(QStringLiteral("portable")) &&
                paths.fallbackIssue == storage::StorageDirectoryIssue::None,
            "portable startup does not require system storage");
    input.packaged = true;
    require(!storage::prepareStorageLayout(storage::inspectStorageLayout(input)).portable(),
            "Store packages ignore markers");
    input.packaged = false;
    input.appDataDirectory = bin.filePath(QStringLiteral("fallback"));
    put(marker, blocked.toUtf8());
    const auto unavailable = storage::ApplicationStorage::resolveDirectory({bin.path(), blocked});
    require(unavailable.effectiveDirectory.isEmpty() && !unavailable.fallbackReasons.isEmpty(),
            "report a storage error if neither location can be used");
    const auto fallback = storage::prepareStorageLayout(storage::inspectStorageLayout(input));
    require(!fallback.portable() &&
                fallback.fallbackIssue != storage::StorageDirectoryIssue::None &&
                fallback.defaultDirectory == input.appDataDirectory,
            "blocked marker target falls back");
    for (const auto& invalid :
         {QByteArray(32769, 'x'), QByteArray("\xff"), QByteArray("x\0y", 3)}) {
        put(marker, invalid);
        const auto inspected = storage::inspectStorageLayout(input);
        require(inspected.requestedPortable.isEmpty() &&
                    inspected.fallbackIssue != storage::StorageDirectoryIssue::None,
                "invalid markers cannot select a partial or replacement-character path");
    }
#ifdef Q_OS_WIN
    require(paths.runtimeDirectory.startsWith(paths.defaultDirectory + u'/') &&
                fallback.runtimeDirectory.startsWith(input.appDataDirectory + u'/'),
            "file locks follow the selected Windows storage root");
    put(marker, "second");
    put(bin.filePath(QStringLiteral("second/.snow-shot-device-state/runtime")), "blocked");
    require(!storage::prepareStorageLayout(storage::inspectStorageLayout(input)).portable(),
            "a blocked runtime folder cannot leave locks and data split");
#else
    require(paths.runtimeDirectory == fallback.runtimeDirectory,
            "the per-user Unix file lock is common to all profiles");
#endif
    put(marker, "portable");
    require(contents(blocked) == "blocked", "the system sentinel is untouched");
}

void checkImport(const QDir& dir) {
    const auto source = dir.filePath(QStringLiteral("source/record"));
    const auto target = dir.filePath(QStringLiteral("target/record"));
    put(source, "original");
    put(QFileInfo(target).absolutePath(), "blocked");
    require(!storage::migration::importPersistentFile(source, target),
            "failed import can be retried");
    require(QFile::remove(QFileInfo(target).absolutePath()), "unblock import");
    require(storage::migration::importPersistentFile(source, target) &&
                contents(target) == "original",
            "retry imports the matching record");
    put(target, "newer");
    require(storage::migration::importPersistentFile(source, target) && contents(target) == "newer",
            "a completed import does not overwrite new data");
    require(QFile::remove(target) && storage::migration::importPersistentFile(source, target) &&
                !QFileInfo::exists(target) && contents(source) == "original",
            "a deleted record stays deleted and its source is unchanged");
    const auto already = dir.filePath(QStringLiteral("target/existing"));
    put(already, "keep");
    require(storage::migration::importPersistentFile(source, already) &&
                contents(already) == "keep",
            "destination wins on the very first import");
}

#ifdef Q_OS_WIN
void checkRedirectedState(const storage::StorageLayout& paths) {
    QTemporaryDir outside;
    require(outside.isValid(), "create unrelated storage");
    const auto checkFallback = [&] {
        const auto next = storage::prepareStorageLayout(
            storage::inspectStorageLayout({paths.executableDirectory, paths.systemData}));
        require(!next.portable() &&
                    next.fallbackIssue == storage::StorageDirectoryIssue::LinkedPath &&
                    next.defaultDirectory == paths.systemData,
                "startup rejects redirected portable state");
    };
    const auto state = QStringLiteral("state.json");
    put(QDir(paths.previousUpdateCache()).filePath(state), "previous");
    const auto update = paths.updateCache({});
    const auto external = outside.filePath(QStringLiteral("updates"));
    require(QDir().mkpath(external), "create unrelated update directory");
    for (const auto& path : {QFileInfo(update).absolutePath(), update}) {
        const storage_tests::Junction link(path, external);
        checkFallback();
        const auto record = QDir(update).filePath(state);
        require(!storage::migration::importUpdateState(paths) &&
                    !storage::migration::completePersistentImport(record) &&
                    QDir(external).isEmpty(),
                "neither an update nor its import flag can cross a late junction");
    }
    const auto record = QDir(update).filePath(state);
    const storage_tests::Junction flag(record + QStringLiteral(".imported"), external);
    require(!storage::migration::importUpdateState(paths) && !QFileInfo::exists(record) &&
                QDir(external).isEmpty(),
            "reject a redirected import flag before publishing its record");
}

void forwardFrom(const QString& executable, const QString& systemData,
                 const QString& expectedLock = {}) {
    QProcess secondary;
    QEventLoop loop;
    QObject::connect(&secondary, &QProcess::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    secondary.start(QCoreApplication::applicationFilePath(),
                    {QStringLiteral("--forward"), executable, systemData, expectedLock});
    loop.exec();
    require(secondary.state() == QProcess::NotRunning &&
                secondary.exitStatus() == QProcess::NormalExit && secondary.exitCode() == 0,
            "every installation of the same edition must forward to the owner");
}

void checkPreviousOwner(const storage::StorageLayout& paths) {
    using Coordinator = app::SingleInstanceCoordinator;
    const QFileInfo local(Coordinator().lockFilePath());
    const auto system =
        storage::platformStorageLayout({paths.executableDirectory, paths.systemData});
    const auto previousPath = QDir(system.runtimeDirectory).filePath(local.fileName());
    require(previousPath != local.filePath() && QDir().mkpath(system.runtimeDirectory),
            "the previous release used the shared runtime directory");
    QLockFile previous(previousPath);
    const auto starting = previousPath + QStringLiteral(".startup");
    {
        require(previous.tryLock(0) && !Coordinator::reservePrimaryLock(),
                "an older owner blocks early profile access even before it publishes IPC");
        QLocalServer legacy;
        legacy.setSocketOptions(QLocalServer::UserAccessOption);
        require(legacy.listen(local.completeBaseName()), "publish the earlier launch endpoint");
        forwardFrom(paths.executableDirectory, paths.systemData, local.filePath());
        require((legacy.hasPendingConnections() || legacy.waitForNewConnection(3000)) &&
                    previous.isLocked() && !QFileInfo::exists(local.filePath()),
                "the portable client forwarded to the older release without taking ownership");
    }
    previous.unlock();
    {
        auto reservation = Coordinator::reservePrimaryLock();
        require(reservation && !previous.tryLock(0) && QFileInfo::exists(starting),
                "older launches see a portable primary during startup");
        Coordinator primary(std::move(reservation));
        primary.finishPrimaryStartup();
        require(!QFileInfo::exists(starting) && !previous.tryLock(0),
                "the earlier ownership lock outlives the startup marker");
    }
    require(previous.tryLock(0), "shutdown releases the earlier lock");
}
#endif

void checkRuntime(const storage::StorageLayout& paths) {
    const auto inState = [&](const QString& path) {
        return path.startsWith(paths.deviceStateDirectory + u'/');
    };
    put(paths.temporary, "blocked");
    QTemporaryFile unavailable(storage::temporaryTemplate(QStringLiteral("blocked")));
    require(!unavailable.open() && QFile::remove(paths.temporary),
            "a blocked scratch folder must not silently use the system temp folder");
    auto lock = app::SingleInstanceCoordinator::reservePrimaryLock();
    require(lock && lock.startup, "reserve the per-user instance and startup locks");
#ifdef Q_OS_WIN
    require(inState(lock.ownership->fileName()) && inState(lock.startup->fileName()),
            "both locks stay with the portable copy");
#endif
    const auto ownerPath = lock.ownership->fileName();
    require(!app::SingleInstanceCoordinator::reservePrimaryLock() &&
                app::SingleInstanceCoordinator().lockFilePath() == ownerPath,
            "a held portable lock never selects a fallback");
    require(inState(paths.mcp) && inState(paths.updateCache(QStringLiteral("app"))) &&
                inState(paths.startupJournal(QStringLiteral("startup.json"))) &&
                inState(paths.recordingDirectory()) && inState(paths.thumbnailDirectory()),
            "helpers and cache maintenance use the same fixed tree");
    QTemporaryFile file(storage::temporaryTemplate(QStringLiteral("ocr")));
    require(file.open() && inState(file.fileName()), "OCR scratch file uses portable storage");
    auto& exports = storage::ExportFileCache::shared();
    {
        QTemporaryDir outside;
        require(outside.isValid(), "create an unrelated export cache");
        const auto sentinel =
            outside.filePath(QStringLiteral("clipboard/export-1000-abcdef/keep.docx"));
        put(sentinel, "unrelated");
#ifdef Q_OS_WIN
        const storage_tests::Junction redirect(paths.cache, outside.path());
#else
        require(QFile::link(outside.path(), paths.cache), "redirect the cache parent");
#endif
        const auto expired = QDateTime::fromMSecsSinceEpoch(1000, QTimeZone::UTC)
                                 .addDays(storage::ExportFileCache::RetentionDays);
        exports.removeExpired(expired);
        require(contents(sentinel) == "unrelated", "expiry must not traverse a redirected parent");
        QString error;
        require(!exports.createDirectory(&error, expired) && !error.isEmpty() &&
                    contents(sentinel) == "unrelated",
                "staging must not write or clean files through a redirected parent");
#ifndef Q_OS_WIN
        require(QFile::remove(paths.cache), "remove the cache symlink");
#endif
    }
    auto exported = exports.createDirectory(nullptr);
    require(exported && inState(exported->path()) &&
                QFileInfo::exists(QDir(exported->path()).filePath(QStringLiteral(".lock"))),
            "clipboard data and lifetime lock are portable");

    const auto initial = storage::ApplicationStorage::resolveDirectory();
    require(initial.effectiveDirectory == paths.defaultDirectory &&
                !QFileInfo::exists(paths.systemData),
            "first run must leave system storage absent");

#ifdef Q_OS_WIN
    checkRedirectedState(paths);
    auto& appStorage = storage::ApplicationStorage::instance();
    const auto& locations = initial.paths;
    const auto preference =
        QStringLiteral(".snow-shot-device-state/scrolling-interface-acknowledged");
    put(QDir(paths.localData).filePath(preference), "1");
    const auto inactiveThumbnail =
        QDir(paths.systemCache).filePath(QStringLiteral("snow-shot/history-thumbnails/old.png"));
    put(inactiveThumbnail, "untouched");
    put(QDir(paths.previousUpdateCache()).filePath(QStringLiteral("state.json")), "update-state");
    const auto previous =
        storage::storageBootstrapPath(paths.systemData, paths.executableDirectory);
    const auto custom = QDir(paths.executableDirectory).filePath(QStringLiteral("custom"));
    const auto choice = QJsonDocument(QJsonObject{{QStringLiteral("directory"), custom}}).toJson();
    put(previous, choice);
    require(appStorage.initialize().success && appStorage.configurationDirectory() == custom,
            "read the last committed folder for this installation before opening the profile");
    appStorage.shutdown();
    require(contents(QDir(paths.defaultDirectory).filePath(preference)) == "1" &&
                contents(inactiveThumbnail) == "untouched" && contents(previous) == choice,
            "import device preferences without cleaning inactive data");
    require(!locations
                 .validateChange(
                     custom, QDir(paths.deviceStateDirectory).filePath(QStringLiteral("profile")))
                 .success,
            "a profile move cannot take over the live runtime tree");
    put(previous, "{}");
    require(storage::ApplicationStorage::resolveDirectory().effectiveDirectory == custom,
            "the imported storage choice wins on restart");
    storage::StorageDirectoryChangeOptions change;
    change.paths = locations;
    change.source = custom;
    change.destination = paths.defaultDirectory;
    change.migrate = true;
    app::SingleInstanceCoordinator primary(std::move(lock));
    require(primary.acquireOrForward({QStringLiteral("test")}).outcome ==
                app::SingleInstanceOutcome::Primary,
            "listen during a profile move");
    primary.finishPrimaryStartup();
    int received = 0;
    primary.setLaunchRequestHandler([&](const QStringList&) { ++received; });
    const auto selector = locations.selectorPath();
    const auto good = contents(selector);
    for (const auto& damaged :
         {QByteArray("malformed"), QByteArray("{}"),
          QByteArray(R"({"directory":"C:/different-profile"})"),
          QJsonDocument(QJsonObject{{"directory", custom}, {"transaction", QJsonObject{}}})
              .toJson()}) {
        put(selector, damaged);
        require(!storage::changeStorageDirectory(change).success && contents(selector) == damaged,
                "portable restore must not overwrite a damaged, stale or interrupted selector");
    }
    auto another = change;
    another.destination = QDir(paths.executableDirectory).filePath(QStringLiteral("other"));
    require(!storage::changeStorageDirectory(another).success &&
                !QFileInfo::exists(another.destination),
            "a custom destination must also preserve an interrupted transaction");
    put(selector, good);
    QLockFile competing(selector + QStringLiteral(".lock"));
    require(competing.tryLock(0) &&
                !locations.validateChange(custom, paths.defaultDirectory).success,
            "portable restore checks a competing migration before copying");
    competing.unlock();

    const auto sibling = QDir(paths.executableDirectory).filePath(QStringLiteral("other/bin"));
    put(QDir(sibling).filePath(app::edition::portableMarkerName()), "portable");
    forwardFrom(sibling, paths.systemData);
    require(received == 1, "different portable roots cannot both become primary");
    received = 0;
    bool rollback = true;
    change.checkpoint = [&](const QString& step) {
        if (step != u"persist")
            return storage::StorageResult::ok();
        forwardFrom(paths.executableDirectory, paths.systemData, ownerPath);
        return rollback ? storage::StorageResult::failure(QStringLiteral("test rollback"))
                        : storage::StorageResult::ok();
    };
    require(!storage::changeStorageDirectory(change).success && received == 1 &&
                storage::ApplicationStorage::resolveDirectory().effectiveDirectory == custom,
            "rolling back a move preserves the active profile and instance");
    rollback = false;
    require(storage::changeStorageDirectory(change).success && received == 2 &&
                QFileInfo::exists(ownerPath) && QFileInfo::exists(file.fileName()) &&
                contents(previous) == "{}",
            "restoring the default leaves live state and the old selector alone");
    require(storage::ApplicationStorage::resolveDirectory().mode == storage::StorageMode::Portable,
            "restoring the portable default survives restart");
#endif
}
} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QStandardPaths::setTestModeEnabled(true);
    if (argc == 5 && app.arguments().at(1) == u"--forward") {
        const auto args = app.arguments();
        snow_shot::storage::initializeStorageLayout({args[2], args[3]});
        auto lock = snow_shot::app::SingleInstanceCoordinator::reservePrimaryLock();
        require(!lock, "a move must not admit another primary");
        snow_shot::app::SingleInstanceCoordinator secondary;
        require(args[4].isEmpty() || secondary.lockFilePath() == args[4],
                "the fixed lock path survives relocation");
        const auto result = secondary.acquireOrForward({QStringLiteral("test")}, 5000);
        return result.outcome == snow_shot::app::SingleInstanceOutcome::Forwarded ? 0 : 1;
    }
    // macOS can expose its temporary directory through /var, a system symlink.
    const auto temp = QDir(QDir::tempPath()).canonicalPath();
    require(!temp.isEmpty(), "resolve the physical temporary directory");
    QTemporaryDir fixture(QDir(temp).filePath(QStringLiteral("snow-storage-XXXXXX")));
    require(fixture.isValid(), "isolated storage fixture");
    const QDir bin(fixture.filePath(QStringLiteral("bin")));
    checkSelection(bin, fixture.filePath(QStringLiteral("blocked")));
    checkImport(QDir(fixture.filePath(QStringLiteral("migration"))));
    if (snow_shot::app::distribution::isStoreManaged())
        return 0;
    snow_shot::storage::initializeStorageLayout(
        {bin.path(), fixture.filePath(QStringLiteral("system"))});
    const auto& paths = snow_shot::storage::storageLayout();
    require(paths.portable() && paths.defaultDirectory == bin.filePath(QStringLiteral("portable")),
            "the active policy selects the isolated marker");
    checkRuntime(paths);
#ifdef Q_OS_WIN
    checkPreviousOwner(paths);
    const auto relocated = fixture.filePath(QStringLiteral("renamed/bin"));
    require(QDir().mkpath(QFileInfo(relocated).absolutePath()) &&
                QDir().rename(bin.path(), relocated),
            "relocate the entire ZIP after restoring the default");
    const auto moved =
        snow_shot::storage::ApplicationStorage::resolveDirectory({relocated, paths.systemData});
    require(contents(QDir(moved.paths.updateCache(QFileInfo(relocated).absolutePath()))
                         .filePath(QStringLiteral("state.json"))) == "update-state",
            "update history follows a portable installation across a rename");
    require(moved.mode == snow_shot::storage::StorageMode::Portable &&
                moved.effectiveDirectory == QDir(relocated).filePath(QStringLiteral("portable")) &&
                !QFileInfo::exists(bin.path()),
            "the restored default follows the installation without recreating the old path");
#endif
    return 0;
}
