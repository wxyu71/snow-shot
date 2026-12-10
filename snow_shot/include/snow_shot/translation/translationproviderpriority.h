#pragma once
#include "snow_shot/translation/freetranslation.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QUuid>
namespace snow_shot::translation {
inline const QString translationPriorityKey = QStringLiteral("screenshot_translation/provider_priority");
struct TranslationProviderPriority {
    QStringList order{freeTranslationId, googleTranslationId};
    QStringList enabled{freeTranslationId, googleTranslationId};
    friend bool operator==(const TranslationProviderPriority&, const TranslationProviderPriority&) = default;
};
inline bool validTranslationProviderId(const QString& id) {
    if (id == freeTranslationId || id == googleTranslationId)
        return true;
    if (!id.startsWith(QStringLiteral("translation:")))
        return false;
    const QString uuid = id.sliced(12);
    return !QUuid(uuid).isNull() && QUuid(uuid).toString(QUuid::WithoutBraces) == uuid;
}
inline TranslationProviderPriority translationPriorityFromJson(const QJsonValue& value,
                                                               bool* valid = nullptr) {
    TranslationProviderPriority result;
    bool ok = value.isObject();
    const auto object = value.toObject();
    const auto read = [&ok, &object](const QString& key, QStringList& list) {
        if (!object.contains(key))
            return;
        const auto entry = object.value(key);
        if (!entry.isArray() || entry.toArray().size() > 256) {
            ok = false;
            return;
        }
        list.clear();
        for (const auto& item : entry.toArray()) {
            const auto id = item.toString();
            if (!item.isString() || !validTranslationProviderId(id) || list.contains(id)) {
                ok = false;
                continue;
            }
            list.append(id);
        }
    };
    read(QStringLiteral("order"), result.order);
    read(QStringLiteral("enabled"), result.enabled);
    if (valid)
        *valid = ok;
    return ok ? result : TranslationProviderPriority{};
}
inline QJsonObject translationPriorityToJson(const TranslationProviderPriority& priority) {
    return {{QStringLiteral("order"), QJsonArray::fromStringList(priority.order)},
            {QStringLiteral("enabled"), QJsonArray::fromStringList(priority.enabled)}};
}
} // namespace snow_shot::translation
