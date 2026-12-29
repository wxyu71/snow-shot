#ifndef SNOW_SHOT_STORAGE_CONFIGURATIONSTORE_H
#define SNOW_SHOT_STORAGE_CONFIGURATIONSTORE_H

#include "snow_shot/storage/storageresult.h"

#include "snow_shot/mouseoperations.h"
#include "snow_shot/shortcuts/shortcutbinding.h"
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QRecursiveMutex>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <functional>

namespace snow_shot::storage {
enum class ConfigurationCompatibility {
    Current,
    RecoveredDefaults,
    FutureVersion,
    Unavailable,
};

enum class ConfigurationDefaults { Standard, Portable };

class ConfigurationStore final : public QObject {
    Q_OBJECT

  public:
    ConfigurationStore(QString configurationFile, bool readAvailable, bool writeAvailable,
                       int debounceMilliseconds = 1000, QObject* parent = nullptr,
                       ConfigurationDefaults defaults = ConfigurationDefaults::Standard);

    [[nodiscard]] static int currentSchemaVersion();

    [[nodiscard]] QJsonValue value(const QString& key) const;
    // Defaults belong to this storage mode; saved preferences take precedence.
    [[nodiscard]] QJsonValue defaultValue(const QString& key) const;
    [[nodiscard]] QMap<QString, QJsonValue> snapshot() const;
    [[nodiscard]] quint64 revision() const;
    [[nodiscard]] shortcuts::ShortcutBindingList shortcutBindings(const QString& key) const;
    [[nodiscard]] mouse::Bindings mouseBindings() const;
    [[nodiscard]] std::optional<mouse::Action> mouseAction(mouse::Category category,
                                                           mouse::Binding binding) const;
    // Serializes the revision check with all configuration writers, including
    // nested writes made by runtime settings adapters.
    bool mutateIfRevision(quint64 expectedRevision, const std::function<bool()>& mutation,
                          bool* conflict = nullptr);
    // Deliver earlier worker commits on the store thread before changing observer context.
    // Concurrent writers resume after the transition completes.
    void afterPendingChanges(const std::function<void()>& transition);
    [[nodiscard]] bool isDirty() const;
    [[nodiscard]] bool isWritable() const;
    // A writable store can temporarily pause mutations during a directory move.
    [[nodiscard]] bool writesSuspended() const;
    [[nodiscard]] QString lastError() const;
    [[nodiscard]] ConfigurationCompatibility compatibility() const;

    bool setValue(const QString& key, const QJsonValue& value);
    bool setValues(const QMap<QString, QJsonValue>& values);
    // Replaces the whole configuration with `values` overlaid on schema
    // defaults for this store, using the same per-key salvage rules as loading a
    // configuration file. Keys absent from `values` revert to defaults.
    // Unknown keys are ignored. `schemaVersion` is the version the overlay
    // was written against: older versions are upgraded, and versions newer
    // than this application are rejected. Pass 0 to treat the overlay as
    // already at the current schema. Returns false when storage is
    // read-only or `schemaVersion` is from a newer application.
    bool applySnapshot(const QMap<QString, QJsonValue>& values, int schemaVersion = 0);
    [[nodiscard]] StorageResult flushNow();
    void suspendWrites(bool suspended);
    void relocate(const QString& configurationDirectory);

  signals:
    // One notification per changed transaction, after all values are committed.
    // No-op and rejected writes do not emit this signal.
    void committedKeysChanged(const QStringList& keys);
    // A temporary storage move ended; pending local preferences can be retried.
    void writesResumed();
    void valueChanged(const QString& key, const QJsonValue& value);
    void mutationRejected(const QString& key, const QString& error);
    void errorChanged(const QString& error);

  private:
    void load();
    void scheduleFlush();
    void setLastError(const QString& error);
    void rejectMutation(const QString& key, const QString& error);
    void announceChanges(QVector<QPair<QString, QJsonValue>> changed);

    QString m_configurationFile;
    bool m_readAvailable = false;
    bool m_suspended = false;
    bool m_writeAvailable = false;
    mutable QMutex m_mutex;
    QRecursiveMutex m_mutationMutex;
    QList<std::function<void()>> m_pendingChanges;
    bool m_deliveringChanges = false;
    QMutex m_ioMutex;
    const QMap<QString, QJsonValue> m_defaults;
    QMap<QString, QJsonValue> m_values;
    // Parsed on first use and invalidated under the same lock as m_values.
    mutable QHash<QString, shortcuts::ShortcutBindingList> m_shortcutBindings;
    mouse::Bindings m_mouseBindings;
    QJsonObject m_document;
    QString m_lastError;
    ConfigurationCompatibility m_compatibility = ConfigurationCompatibility::Current;
    quint64 m_revision = 0;
    bool m_dirty = false;
    QTimer m_flushTimer;
};
} // namespace snow_shot::storage

#endif // SNOW_SHOT_STORAGE_CONFIGURATIONSTORE_H
