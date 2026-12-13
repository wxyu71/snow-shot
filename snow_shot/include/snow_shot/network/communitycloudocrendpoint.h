// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_NETWORK_COMMUNITYCLOUDOCRENDPOINT_H
#define SNOW_SHOT_NETWORK_COMMUNITYCLOUDOCRENDPOINT_H

#include "snow_shot/serverconfiguration.h"

namespace snow_shot::network {
// Validate the original address before appending an API path.
[[nodiscard]] inline std::optional<QString> normalizedCommunityCloudOcrUrl(const QString& value) {
    const auto normalized = normalizedServerUrl(value);
    if (!normalized || normalized->isEmpty())
        return std::nullopt;
    return normalized;
}

[[nodiscard]] inline std::optional<QUrl> communityCloudOcrJobsUrl(const QString& value) {
    auto normalized = normalizedCommunityCloudOcrUrl(value);
    if (!normalized)
        return std::nullopt;
    const auto suffix = QStringLiteral("/api/v2/ocr/jobs");
    if (!normalized->endsWith(suffix))
        normalized->append(suffix);
    return QUrl(*normalized, QUrl::StrictMode);
}

// Signed result URLs have a separate contract: queries are allowed, userinfo
// and fragments are not. The downloader never sends the API token.
[[nodiscard]] inline bool acceptableCommunityCloudOcrResultUrl(const QUrl& url) {
    return url.isValid() && !url.isRelative() && !url.host().isEmpty() &&
           secureServiceUrl(url) && !url.authority().contains(u'@') && !url.hasFragment();
}
} // namespace snow_shot::network

#endif // SNOW_SHOT_NETWORK_COMMUNITYCLOUDOCRENDPOINT_H
