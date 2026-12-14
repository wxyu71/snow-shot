// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SNOW_SHOT_PRESENTATION_SCREENSHOTOCRHISTORYRETENTION_H
#define SNOW_SHOT_PRESENTATION_SCREENSHOTOCRHISTORYRETENTION_H

#include <QByteArrayView>
#include <QCryptographicHash>
#include <QImage>
#include <QString>

#include <array>
#include <optional>
#include <utility>

namespace snow_shot::presentation {
// History identity is not the recognition cache identity: equal coordinates
// can contain different pixels and local/online recognition are distinct sources.
class OcrHistoryRetention final {
  public:
    template <typename Publish>
    bool recordIfNew(const QString& selectionKey, const QImage& image, bool online,
                     Publish&& publish) {
        if (image.isNull())
            return false;
        const auto rgba = image.convertToFormat(QImage::Format_RGBA8888);
        if (rgba.isNull())
            return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        // Exclude scanline padding and platform-specific image representations.
        for (int row = 0; row < rgba.height(); ++row)
            hash.addData(QByteArrayView(reinterpret_cast<const char*>(rgba.constScanLine(row)),
                                        qsizetype(rgba.width()) * 4));
        Identity candidate{selectionKey, rgba.size(), hash.result()};
        auto& previous = m_last[online ? 1 : 0];
        if (previous && *previous == candidate)
            return false;
        if (!std::forward<Publish>(publish)(image, online))
            return false;
        previous = std::move(candidate);
        return true;
    }

  private:
    struct Identity {
        QString selection;
        QSize size;
        QByteArray pixels;
        friend bool operator==(const Identity&, const Identity&) = default;
    };
    // Bounded state: one digest per recognition source, never retained screenshots.
    std::array<std::optional<Identity>, 2> m_last;
};
} // namespace snow_shot::presentation

#endif // SNOW_SHOT_PRESENTATION_SCREENSHOTOCRHISTORYRETENTION_H
