#ifndef SNOW_SHOT_TRANSLATION_TRANSLATIONLANGUAGES_H
#define SNOW_SHOT_TRANSLATION_TRANSLATIONLANGUAGES_H

#include "snow_shot/network/snowshotapiclient.h"
#include "snow_shot/translation/translationlanguagecatalog.h"
#include "snow_shot/translation/freetranslation.h"

#include <QLocale>
#include <QCoreApplication>

namespace snow_shot::translation {
[[nodiscard]] QString translationLanguageName(const QString& code);
[[nodiscard]] QString defaultTranslationTargetLanguage(const QLocale& locale);
// Returns an index into the original catalog. Custom vision models also support translation.
[[nodiscard]] int translationModelIndex(const QVector<SnowShotChatModel>& models,
                                        const QString& preferredId);
[[nodiscard]] inline int translationModelGroupRank(const SnowShotChatModel& model) {
    if (model.id == automaticTranslationId)
        return 0;
    if (model.id == freeTranslationId || model.id == googleTranslationId ||
        model.translationMode == QStringLiteral("text-translation-no-key"))
        return 1;
    if (model.id.startsWith(QStringLiteral("translation:")))
        return 2;
    return model.translationMode == QStringLiteral("default") ? 4 : 3;
}
[[nodiscard]] inline QString translationModelGroup(const SnowShotChatModel& model) {
    switch (translationModelGroupRank(model)) {
    case 0: return {};
    case 1: return QCoreApplication::translate("TranslationService", "No API key required");
    case 2: return QCoreApplication::translate("TranslationService", "API key required");
    case 4: return QCoreApplication::translate("TranslationService", "General models");
    default: return QCoreApplication::translate("TranslationService", "Translation models");
    }
}
} // namespace snow_shot::translation

#endif
