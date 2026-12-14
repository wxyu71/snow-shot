// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTOCRRUNTIMECONFIGURATION_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTOCRRUNTIMECONFIGURATION_H

#include "snow_shot/presentation/screenshotocrrecognitionservice.h"
#include "snow_shot/storage/configurationstore.h"

namespace snow_shot::presentation {
[[nodiscard]] inline ScreenshotOcrRuntimeConfiguration
readOcrRuntimeConfiguration(const storage::ConfigurationStore& configuration) {
    const auto values = configuration.snapshot();
    return {screenshotOcrModelTypeFromValue(
                values.value(QStringLiteral("text_recognition/model_type")).toString()),
            values.value(QStringLiteral("text_recognition/resident_process")).toBool(),
            values.value(QStringLiteral("text_recognition/model_hot_start")).toBool(),
            screenshotOcrTextDetectionProcessingFromValue(
                values.value(QStringLiteral("text_recognition/text_detection_processing"))
                    .toString()),
            values.value(QStringLiteral("text_recognition/hardware_acceleration")).toBool()};
}

[[nodiscard]] inline bool ocrRuntimeConfigurationChanged(const QStringList& keys) {
    for (const auto& key : keys) {
        if (key == QStringLiteral("text_recognition/model_type") ||
            key == QStringLiteral("text_recognition/resident_process") ||
            key == QStringLiteral("text_recognition/model_hot_start") ||
            key == QStringLiteral("text_recognition/text_detection_processing") ||
            key == QStringLiteral("text_recognition/hardware_acceleration"))
            return true;
    }
    return false;
}

// Bind an owned service once. A shared service is configured by its application owner,
// not by each recognition consumer. Read one committed snapshot for all runtime settings.
inline void bindOcrRuntimeConfiguration(ScreenshotOcrRecognitionService& service,
                                        storage::ConfigurationStore& configuration) {
    const auto apply = [&service, &configuration] {
        service.setRuntimeConfiguration(readOcrRuntimeConfiguration(configuration));
    };
    apply();
    QObject::connect(&configuration, &storage::ConfigurationStore::committedKeysChanged, &service,
                     [apply](const QStringList& keys) {
                         if (ocrRuntimeConfigurationChanged(keys))
                             apply();
                     });
}
} // namespace snow_shot::presentation

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTOCRRUNTIMECONFIGURATION_H
