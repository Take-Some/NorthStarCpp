#pragma once

#include <northstarcpp/terrain_authoring.hpp>

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSize>
#include <QString>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>
#include <vector>

namespace northstarcpp::editor::landscape {
constexpr int maxHeightmapSamples = 1'000'000;
constexpr int maxSourceSamples = 4097 * 4097;
constexpr double minDefaultHeight = -256.0;
constexpr double maxDefaultHeight = 255.9921875;
inline const QString importFilter =
    QStringLiteral("Heightmaps (*.png *.r8 *.r16 *.raw)");
inline const QString exportFilter =
    QStringLiteral("16-bit grayscale PNG (*.png);;16-bit raw heightmap (*.r16)");

struct Heightmap {
    QSize size;
    std::vector<std::uint16_t> samples;
};

inline QSize heightmapSize(world::TerrainConfig const& cfg) {
    return {int(cfg.components_x * cfg.quads_per_axis + 1),
            int(cfg.components_z * cfg.quads_per_axis + 1)};
}

inline int sampleCount(QSize size, int limit = maxHeightmapSamples) {
    const auto count = qint64(size.width()) * size.height();
    if (size.width() < 2 || size.height() < 2)
        throw std::invalid_argument("Heightmap must have at least two samples per axis");
    if (count > limit)
        throw std::length_error("Heightmap exceeds the sample limit for this operation");
    return int(count);
}

inline void reverseRows(Heightmap& map) {
    const auto width = map.size.width();
    for (int y = 0; y < map.size.height() / 2; ++y) {
        auto row = map.samples.begin() + y * width;
        auto opposite = map.samples.begin() + (map.size.height() - 1 - y) * width;
        std::swap_ranges(row, row + width, opposite);
    }
}

inline Heightmap readHeightmap(QString const& path, QSize rawSize) {
    const QFileInfo info(path);
    const auto suffix = info.suffix().toLower();
    if (suffix == "png") {
        QImageReader reader(path, "png");
        const auto size = reader.size();
        Heightmap map{size, std::vector<std::uint16_t>(sampleCount(size,maxSourceSamples))};
        const auto image = reader.read();
        if (image.isNull() || image.size() != size)
            throw std::runtime_error("Cannot read PNG heightmap");
        if (image.format() != QImage::Format_Grayscale16 &&
            image.format() != QImage::Format_Grayscale8)
            throw std::invalid_argument("Heightmap PNG must be 16-bit or 8-bit grayscale");
        for (int y = 0; y < size.height(); ++y) {
            const auto* row = image.constScanLine(y);
            auto out = map.samples.begin() + y * size.width();
            if (image.format() == QImage::Format_Grayscale16) {
                const auto* values = reinterpret_cast<const quint16*>(row);
                std::copy_n(values, size.width(), out);
            } else {
                std::transform(row, row + size.width(), out,
                    [](uchar value) { return std::uint16_t(value) * 257u; });
            }
        }
        return map;
    }
    if (suffix != "raw" && suffix != "r16" && suffix != "r8")
        throw std::invalid_argument("Select a PNG, R8, R16 or RAW heightmap");
    int bits = suffix == "r8" ? 8 : 16;
    QFile sidecar(info.absolutePath() + "/" + info.completeBaseName() + ".json");
    if (sidecar.exists()) {
        if (!sidecar.open(QIODevice::ReadOnly) || sidecar.size() > 4096)
            throw std::runtime_error("Cannot read RAW heightmap metadata");
        const auto metadata = QJsonDocument::fromJson(sidecar.readAll()).object();
        rawSize = {metadata.value("width").toInt(), metadata.value("height").toInt()};
        const int declared = metadata.value("bbp").toInt(metadata.value("bpp").toInt());
        if ((declared != 8 && declared != 16) ||
            (suffix != "raw" && declared != bits))
            throw std::invalid_argument("RAW metadata must declare a matching 8- or 16-bit depth");
        bits = declared;
    }
    const int count = sampleCount(rawSize,maxSourceSamples);
    const int expected = count * (bits / 8);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Cannot open raw heightmap");
    if (file.size() != expected)
        throw std::invalid_argument("Raw heightmap size differs from its dimensions. Set the destination resolution or supply a JSON sidecar with width, height and bbp.");
    const auto bytes = file.read(expected);
    if (bytes.size() != expected)
        throw std::runtime_error("Short raw heightmap read");
    const auto* data = reinterpret_cast<const uchar*>(bytes.constData());
    Heightmap map{rawSize, std::vector<std::uint16_t>(count)};
    for (int i = 0; i < count; ++i)
        map.samples[i] = bits == 8 ? data[i] * 257u : qFromLittleEndian<quint16>(data + i * 2);
    return map;
}

inline Heightmap fitHeightmap(Heightmap map, QSize target, bool resample, bool flip) {
    const auto count = sampleCount(target);
    if (flip) reverseRows(map);
    if (target == map.size) return map;
    if (!resample)
        throw std::invalid_argument("Source and Landscape resolutions differ. Enable Resample to fit the Landscape.");
    Heightmap result{target, std::vector<std::uint16_t>(count)};
    for (int z = 0; z < target.height(); ++z) {
        const double v = double(z) * (map.size.height() - 1) / (target.height() - 1);
        const int z0 = int(v);
        const int z1 = std::min(z0 + 1, map.size.height() - 1);
        const double tz = v - z0;
        for (int x = 0; x < target.width(); ++x) {
            const double u = double(x) * (map.size.width() - 1) / (target.width() - 1);
            const int x0 = int(u);
            const int x1 = std::min(x0 + 1, map.size.width() - 1);
            const double tx = u - x0;
            const int stride = map.size.width();
            const double a = map.samples[z0 * stride + x0] * (1.0 - tx) +
                map.samples[z0 * stride + x1] * tx;
            const double b = map.samples[z1 * stride + x0] * (1.0 - tx) +
                map.samples[z1 * stride + x1] * tx;
            result.samples[z * target.width() + x] = std::uint16_t(std::lround(a * (1.0 - tz) + b * tz));
        }
    }
    return result;
}

inline void writeHeightmap(QString const& path, Heightmap map, bool flip) {
    if (flip) reverseRows(map);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        throw std::runtime_error("Cannot open heightmap output file");
    if (QFileInfo(path).suffix().compare("png", Qt::CaseInsensitive) == 0) {
        QImage image(map.size, QImage::Format_Grayscale16);
        if (image.isNull()) throw std::runtime_error("Cannot allocate heightmap image");
        for (int y = 0; y < map.size.height(); ++y) {
            auto* row = reinterpret_cast<quint16*>(image.scanLine(y));
            std::copy_n(map.samples.data() + y * map.size.width(), map.size.width(), row);
        }
        if (!image.save(&file, "PNG")) throw std::runtime_error("16-bit PNG export failed");
    } else {
        const auto count = int(map.samples.size());
        QByteArray bytes(count * 2, '\0');
        for (int i = 0; i < count; ++i)
            qToLittleEndian<quint16>(map.samples[i], bytes.data() + i * 2);
        if (file.write(bytes) != bytes.size()) throw std::runtime_error("R16 export failed");
    }
    if (!file.commit()) throw std::runtime_error("Cannot commit heightmap file");
}
} // namespace northstarcpp::editor::landscape
