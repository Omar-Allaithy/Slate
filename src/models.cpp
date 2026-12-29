#include "models.h"

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QFontMetricsF>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <zlib.h>

namespace slate {

QString newId() {
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

void BoardItem::invalidateGeometry() const {
    boundsDirty = true;
    pathDirty = true;
}

QRectF BoardItem::tightBounds() const {
    if (!boundsDirty) return cachedTightBounds;
    QRectF tb;
    switch (kind) {
        case Kind::Stroke: {
            if (!points.isEmpty()) {
                double minX = points[0].x, maxX = points[0].x;
                double minY = points[0].y, maxY = points[0].y;
                for (const auto& pt : points) {
                    minX = std::min(minX, pt.x);
                    maxX = std::max(maxX, pt.x);
                    minY = std::min(minY, pt.y);
                    maxY = std::max(maxY, pt.y);
                }
                tb = QRectF(minX, minY, maxX - minX, maxY - minY);
            }
            break;
        }
        case Kind::Shape: {
            double minX = std::min(x1, x2), maxX = std::max(x1, x2);
            double minY = std::min(y1, y2), maxY = std::max(y1, y2);
            if (shapeType == "coord2d") {
                const double rx = std::max(28.0, std::abs(x2 - x1));
                const double ry = std::max(28.0, std::abs(y2 - y1));
                minX = x1 - rx; maxX = x1 + rx;
                minY = y1 - ry; maxY = y1 + ry;
            } else if (shapeType == "coord3d") {
                const double rx = std::max(28.0, std::abs(x2 - x1));
                const double ry = std::max(28.0, std::abs(y2 - y1));
                const double rz = std::max(24.0, 0.52 * std::hypot(rx, ry));
                const double zx = rz * 0.78;
                const double zy = rz * 0.62;
                minX = x1 - std::max(rx, zx);
                maxX = x1 + std::max(rx, zx);
                minY = y1 - std::max(ry, zy);
                maxY = y1 + std::max(ry, zy);
            }
            tb = QRectF(minX, minY, maxX - minX, maxY - minY);
            break;
        }
        case Kind::Note:
        case Kind::Image:
            tb = QRectF(x, y, w, h);
            break;
        case Kind::Text: {
            QFont f;
            if (!fontFamily.isEmpty()) f.setFamily(fontFamily);
            f.setPointSize(fontSize);
            f.setBold(bold);
            const QFontMetricsF fm(f);
            const QString sample = text.isEmpty() ? QStringLiteral("Ag") : text;
            const QRectF br = fm.boundingRect(QRectF(0, 0, 1e6, 1e6), Qt::AlignLeft | Qt::AlignTop, sample);
            tb = QRectF(x, y, std::max(24.0, br.width() + 14.0), std::max(20.0, br.height() + 8.0));
            break;
        }
    }
    cachedTightBounds = tb;
    if (kind == Kind::Stroke) {
        if (tb.isNull()) cachedBounds = {};
        else {
            const double pad = std::max(6.0, width * 1.2);
            cachedBounds = tb.adjusted(-pad, -pad, pad, pad);
        }
    } else if (kind == Kind::Shape) {
        const double pad = std::max(8.0, width * 1.5);
        cachedBounds = tb.adjusted(-pad, -pad, pad, pad);
    } else {
        cachedBounds = tb;
    }
    boundsDirty = false;
    return cachedTightBounds;
}

QRectF BoardItem::boundingRect() const {
    if (boundsDirty) (void)tightBounds();
    return cachedBounds;
}

const QPainterPath& BoardItem::ensureSplinePath(bool smooth) const {
    if (!pathDirty && cachedSmooth == smooth && !cachedSplinePath.isEmpty()) {
        return cachedSplinePath;
    }
    QPainterPath path;
    if (points.size() >= 2) {
        path.moveTo(points[0].x, points[0].y);
        if (smooth && points.size() >= 3) {
            for (int i = 1; i < points.size() - 1; ++i) {
                const double mx = (points[i].x + points[i + 1].x) * 0.5;
                const double my = (points[i].y + points[i + 1].y) * 0.5;
                path.quadTo(points[i].x, points[i].y, mx, my);
            }
            path.lineTo(points.last().x, points.last().y);
        } else {
            for (int i = 1; i < points.size(); ++i) {
                path.lineTo(points[i].x, points[i].y);
            }
        }
    }
    cachedSplinePath = std::move(path);
    cachedSmooth = smooth;
    pathDirty = false;
    return cachedSplinePath;
}

void BoardItem::translate(double dx, double dy) {
    switch (kind) {
        case Kind::Stroke:
            for (auto& pt : points) {
                pt.x += dx;
                pt.y += dy;
            }
            break;
        case Kind::Shape:
            x1 += dx; y1 += dy; x2 += dx; y2 += dy;
            break;
        case Kind::Note:
        case Kind::Text:
        case Kind::Image:
            x += dx; y += dy;
            break;
    }
    invalidateGeometry();
}

const QImage& BoardItem::ensureImage() const {
    if (cachedImage.isNull() && !imageBytes.isEmpty()) {
        cachedImage.loadFromData(imageBytes);
    }
    return cachedImage;
}

std::shared_ptr<BoardItem> BoardItem::clone() const {
    auto c = std::make_shared<BoardItem>(*this);
    c->invalidateGeometry();
    return c;
}

QJsonObject BoardItem::toJson() const {
    QJsonObject o;
    o["id"] = id;
    switch (kind) {
        case Kind::Stroke: {
            o["kind"] = "stroke";
            QJsonArray pts;
            for (const auto& pt : points) {
                QJsonArray p;
                p.append(pt.x);
                p.append(pt.y);
                p.append(pt.pressure);
                pts.append(p);
            }
            o["points"] = pts;
            o["color"] = color;
            o["width"] = width;
            o["opacity"] = opacity;
            o["style"] = style;
            o["pen_type"] = penType;
            break;
        }
        case Kind::Shape:
            o["kind"] = "shape";
            o["shape_type"] = shapeType;
            o["x1"] = x1; o["y1"] = y1; o["x2"] = x2; o["y2"] = y2;
            o["color"] = color;
            o["fill_color"] = fillColor;
            o["width"] = width;
            o["opacity"] = opacity;
            o["style"] = style;
            break;
        case Kind::Note:
            o["kind"] = "note";
            o["x"] = x; o["y"] = y; o["w"] = w; o["h"] = h;
            o["text"] = text;
            o["bg_color"] = bgColor;
            o["text_color"] = textColor;
            o["font_size"] = fontSize;
            break;
        case Kind::Text:
            o["kind"] = "text";
            o["x"] = x; o["y"] = y;
            o["text"] = text;
            o["color"] = color;
            o["font_size"] = fontSize;
            o["bold"] = bold;
            if (!fontFamily.isEmpty()) o["font_family"] = fontFamily;
            break;
        case Kind::Image:
            o["kind"] = "image";
            o["x"] = x; o["y"] = y; o["w"] = w; o["h"] = h;
            if (pdfPageIndex >= 0) o["pdf_page_index"] = pdfPageIndex;
            if (!imageBytes.isEmpty()) o["data_b64"] = QString::fromLatin1(imageBytes.toBase64());
            o["opacity"] = opacity;
            break;
    }
    return o;
}

std::shared_ptr<BoardItem> BoardItem::fromJson(const QJsonObject& obj) {
    auto it = std::make_shared<BoardItem>();
    it->id = obj["id"].toString(newId());
    const QString k = obj["kind"].toString();
    if (k == "stroke") {
        it->kind = Kind::Stroke;
        for (const auto& pv : obj["points"].toArray()) {
            const auto pa = pv.toArray();
            if (pa.size() >= 2) {
                StrokePoint pt;
                pt.x = pa[0].toDouble();
                pt.y = pa[1].toDouble();
                pt.pressure = pa.size() > 2 ? pa[2].toDouble(0.7) : 0.7;
                it->points.append(pt);
            }
        }
        it->color = obj["color"].toString("#F8FAFC");
        it->width = obj["width"].toDouble(3.5);
        it->opacity = obj["opacity"].toDouble(1.0);
        it->style = obj["style"].toString("solid");
        it->penType = obj["pen_type"].toString("pen");
    } else if (k == "shape") {
        it->kind = Kind::Shape;
        it->shapeType = obj["shape_type"].toString("rect");
        it->x1 = obj["x1"].toDouble();
        it->y1 = obj["y1"].toDouble();
        it->x2 = obj["x2"].toDouble(100.0);
        it->y2 = obj["y2"].toDouble(100.0);
        it->color = obj["color"].toString("#F8FAFC");
        it->fillColor = obj["fill_color"].toString();
        it->width = obj["width"].toDouble(3.0);
        it->opacity = obj["opacity"].toDouble(1.0);
        it->style = obj["style"].toString("solid");
    } else if (k == "note") {
        it->kind = Kind::Note;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->w = obj["w"].toDouble(210.0);
        it->h = obj["h"].toDouble(190.0);
        it->text = obj["text"].toString();
        it->bgColor = obj["bg_color"].toString("#FEF08A");
        it->textColor = obj["text_color"].toString("#713F12");
        it->fontSize = obj["font_size"].toInt(15);
    } else if (k == "text") {
        it->kind = Kind::Text;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->text = obj["text"].toString();
        it->color = obj["color"].toString("#F8FAFC");
        it->fontSize = obj["font_size"].toInt(22);
        it->bold = obj["bold"].toBool(false);
        it->fontFamily = obj["font_family"].toString();
    } else if (k == "image") {
        it->kind = Kind::Image;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->w = obj["w"].toDouble(240.0);
        it->h = obj["h"].toDouble(180.0);
        it->opacity = obj["opacity"].toDouble(1.0);
        it->pdfPageIndex = obj["pdf_page_index"].toInt(-1);
        const QString b64 = obj["data_b64"].toString();
        if (!b64.isEmpty()) {
            it->imageBytes = QByteArray::fromBase64(b64.toLatin1());
        }
    } else {
        return nullptr;
    }
    it->invalidateGeometry();
    return it;
}

static bool rawDeflateCompress(const QByteArray& input, QByteArray& output) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_BEST_SPEED, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
        return false;
    }
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());
    int ret = Z_OK;
    char buf[32768];
    output.clear();
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = deflate(&zs, Z_FINISH);
        if (output.size() < static_cast<qsizetype>(zs.total_out)) {
            output.append(buf, static_cast<qsizetype>(zs.total_out) - output.size());
        }
    } while (ret == Z_OK);
    deflateEnd(&zs);
    return ret == Z_STREAM_END;
}

static bool rawDeflateDecompress(const QByteArray& input, qsizetype expectedSize, QByteArray& output) {
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
        return false;
    }
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());
    int ret = Z_OK;
    char buf[32768];
    output.clear();
    if (expectedSize > 0) output.reserve(expectedSize);
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = inflate(&zs, 0);
        if (output.size() < static_cast<qsizetype>(zs.total_out)) {
            output.append(buf, static_cast<qsizetype>(zs.total_out) - output.size());
        }
    } while (ret == Z_OK);
    inflateEnd(&zs);
    return ret == Z_STREAM_END;
}

static bool gzipDecompress(const QByteArray& input, QByteArray& output) {
    z_stream zs{};
    if (inflateInit2(&zs, 15 + 32) != Z_OK) {
        return false;
    }
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());
    int ret = Z_OK;
    char buf[32768];
    output.clear();
    do {
        zs.next_out = reinterpret_cast<Bytef*>(buf);
        zs.avail_out = sizeof(buf);
        ret = inflate(&zs, 0);
        if (output.size() < static_cast<qsizetype>(zs.total_out)) {
            output.append(buf, static_cast<qsizetype>(zs.total_out) - output.size());
        }
    } while (ret == Z_OK);
    inflateEnd(&zs);
    return ret == Z_STREAM_END;
}

struct ZipEntryIn {
    QString name;
    QByteArray data;
    bool compress = true;
};

static bool writeZipBytes(const QVector<ZipEntryIn>& entries, QByteArray& outZip) {
    outZip.clear();
    QByteArray centralDir;
    auto appendLe16 = [](QByteArray& dst, quint16 v) {
        const quint16 le = qToLittleEndian(v);
        dst.append(reinterpret_cast<const char*>(&le), 2);
    };
    auto appendLe32 = [](QByteArray& dst, quint32 v) {
        const quint32 le = qToLittleEndian(v);
        dst.append(reinterpret_cast<const char*>(&le), 4);
    };

    for (const auto& ent : entries) {
        const QByteArray nameBytes = ent.name.toUtf8();
        const quint32 crc = static_cast<quint32>(
            crc32(0L, reinterpret_cast<const Bytef*>(ent.data.constData()), static_cast<uInt>(ent.data.size())));
        QByteArray payload;
        quint16 method = 0;  // STORE
        if (ent.compress && ent.data.size() > 64) {
            if (rawDeflateCompress(ent.data, payload) && payload.size() < ent.data.size()) {
                method = 8;  // DEFLATE
            } else {
                payload = ent.data;
            }
        } else {
            payload = ent.data;
        }

        const quint32 localOffset = static_cast<quint32>(outZip.size());
        // Local file header (30 bytes + name)
        appendLe32(outZip, 0x04034B50u);
        appendLe16(outZip, 20);
        appendLe16(outZip, 0);
        appendLe16(outZip, method);
        appendLe16(outZip, 0);
        appendLe16(outZip, 0);
        appendLe32(outZip, crc);
        appendLe32(outZip, static_cast<quint32>(payload.size()));
        appendLe32(outZip, static_cast<quint32>(ent.data.size()));
        appendLe16(outZip, static_cast<quint16>(nameBytes.size()));
        appendLe16(outZip, 0);
        outZip.append(nameBytes);
        outZip.append(payload);

        // Central directory header (46 bytes + name)
        appendLe32(centralDir, 0x02014B50u);
        appendLe16(centralDir, 20);
        appendLe16(centralDir, 20);
        appendLe16(centralDir, 0);
        appendLe16(centralDir, method);
        appendLe16(centralDir, 0);
        appendLe16(centralDir, 0);
        appendLe32(centralDir, crc);
        appendLe32(centralDir, static_cast<quint32>(payload.size()));
        appendLe32(centralDir, static_cast<quint32>(ent.data.size()));
        appendLe16(centralDir, static_cast<quint16>(nameBytes.size()));
        appendLe16(centralDir, 0);
        appendLe16(centralDir, 0);
        appendLe16(centralDir, 0);
        appendLe16(centralDir, 0);
        appendLe32(centralDir, 0);
        appendLe32(centralDir, localOffset);
        centralDir.append(nameBytes);
    }

    const quint32 cdOffset = static_cast<quint32>(outZip.size());
    outZip.append(centralDir);
    // End of central directory (22 bytes)
    appendLe32(outZip, 0x06054B50u);
    appendLe16(outZip, 0);
    appendLe16(outZip, 0);
    appendLe16(outZip, static_cast<quint16>(entries.size()));
    appendLe16(outZip, static_cast<quint16>(entries.size()));
    appendLe32(outZip, static_cast<quint32>(centralDir.size()));
    appendLe32(outZip, cdOffset);
    appendLe16(outZip, 0);
    return true;
}

static bool readZipBytes(const QByteArray& raw, QHash<QString, QByteArray>& outFiles, QString* errOut) {
    outFiles.clear();
    auto readLe16 = [&raw](qsizetype off) -> quint16 {
        return qFromLittleEndian<quint16>(reinterpret_cast<const uchar*>(raw.constData() + off));
    };
    auto readLe32 = [&raw](qsizetype off) -> quint32 {
        return qFromLittleEndian<quint32>(reinterpret_cast<const uchar*>(raw.constData() + off));
    };

    // Locate EOCD scanning backwards from end (up to 65KB comment window)
    qsizetype eocd = -1;
    const qsizetype minPos = std::max<qsizetype>(0, raw.size() - 65560);
    for (qsizetype p = raw.size() - 22; p >= minPos; --p) {
        if (static_cast<uchar>(raw[p]) == 0x50 && static_cast<uchar>(raw[p + 1]) == 0x4B &&
            static_cast<uchar>(raw[p + 2]) == 0x05 && static_cast<uchar>(raw[p + 3]) == 0x06) {
            eocd = p;
            break;
        }
    }
    if (eocd < 0) {
        if (errOut) *errOut = "Corrupt .slate zip header (EOCD not found)";
        return false;
    }

    const quint16 totalEntries = readLe16(eocd + 10);
    const quint32 cdSize = readLe32(eocd + 12);
    const quint32 cdOffset = readLe32(eocd + 16);
    if (static_cast<qsizetype>(cdOffset) + static_cast<qsizetype>(cdSize) > raw.size()) {
        if (errOut) *errOut = "Corrupt .slate zip central directory";
        return false;
    }

    qsizetype cursor = cdOffset;
    for (quint16 i = 0; i < totalEntries; ++i) {
        if (cursor + 46 > raw.size() || readLe32(cursor) != 0x02014B50u) {
            if (errOut) *errOut = "Invalid central directory entry";
            return false;
        }
        const quint16 method = readLe16(cursor + 10);
        const quint32 compSize = readLe32(cursor + 20);
        const quint32 uncompSize = readLe32(cursor + 24);
        const quint16 nameLen = readLe16(cursor + 28);
        const quint16 extraLen = readLe16(cursor + 30);
        const quint16 commentLen = readLe16(cursor + 32);
        const quint32 localOffset = readLe32(cursor + 42);
        const QString name = QString::fromUtf8(raw.constData() + cursor + 46, nameLen);
        cursor += 46 + nameLen + extraLen + commentLen;

        if (static_cast<qsizetype>(localOffset) + 30 > raw.size() || readLe32(localOffset) != 0x04034B50u) {
            if (errOut) *errOut = "Invalid local file header in .slate";
            return false;
        }
        const quint16 lNameLen = readLe16(localOffset + 26);
        const quint16 lExtraLen = readLe16(localOffset + 28);
        const qsizetype dataOff = static_cast<qsizetype>(localOffset) + 30 + lNameLen + lExtraLen;
        if (dataOff + static_cast<qsizetype>(compSize) > raw.size()) {
            if (errOut) *errOut = "Truncated entry payload in .slate";
            return false;
        }

        const QByteArray payload = QByteArray::fromRawData(raw.constData() + dataOff, static_cast<qsizetype>(compSize));
        QByteArray content;
        if (method == 0) {
            content = QByteArray(payload.constData(), payload.size());
        } else if (method == 8) {
            if (!rawDeflateDecompress(payload, uncompSize, content)) {
                if (errOut) *errOut = QString("Failed to inflate %1").arg(name);
                return false;
            }
        } else {
            if (errOut) *errOut = QString("Unsupported zip method %1").arg(method);
            return false;
        }
        outFiles.insert(name, std::move(content));
    }
    return true;
}

static QString guessAssetExt(const QByteArray& bytes) {
    if (bytes.size() >= 3 && static_cast<uchar>(bytes[0]) == 0xFF &&
        static_cast<uchar>(bytes[1]) == 0xD8 && static_cast<uchar>(bytes[2]) == 0xFF) {
        return QStringLiteral("jpg");
    }
    if (bytes.startsWith("\x89PNG")) return QStringLiteral("png");
    if (bytes.startsWith("RIFF") && bytes.mid(8, 4) == "WEBP") return QStringLiteral("webp");
    return QStringLiteral("bin");
}

bool saveSlateFile(const QString& path, const BoardState& state, QString* errOut) {
    QVector<ZipEntryIn> zipEntries;
    const bool hasEmbeddedPdf = !state.pdfBytes.isEmpty();
    if (hasEmbeddedPdf) {
        // Store PDF binary directly once instead of 30+ base64 page JPEGs
        zipEntries.append({QStringLiteral("assets/source.pdf"), state.pdfBytes, false});
    }

    QJsonObject root;
    root["format"] = "slate";
    root["version"] = 4;
    root["bg_color"] = state.bgColor;
    root["bg_pattern"] = state.bgPattern;
    root["grid_spacing"] = state.gridSpacing;
    root["grid_opacity"] = state.gridOpacity;
    root["mode"] = state.mode;
    root["layout_mode"] = state.layoutMode;
    root["page_size"] = state.pageSize;
    root["page_orientation"] = state.pageOrientation;
    root["page_count"] = state.pageCount;
    root["show_page_borders"] = state.showPageBorders;

    QJsonArray offsets;
    for (double y : state.pageOffsets) offsets.append(y);
    root["page_offsets"] = offsets;

    QJsonArray locked;
    for (const auto& lid : state.lockedIds) locked.append(lid);
    root["locked_ids"] = locked;
    if (!state.sourcePdfPath.isEmpty()) root["source_pdf_path"] = state.sourcePdfPath;
    if (hasEmbeddedPdf) root["pdf_asset"] = QStringLiteral("assets/source.pdf");

    QJsonObject cam;
    cam["x"] = state.camX;
    cam["y"] = state.camY;
    cam["zoom"] = state.zoom;
    root["camera"] = cam;

    QJsonArray items;
    for (const auto& it : state.items) {
        if (!it) continue;
        if (it->kind == BoardItem::Kind::Image) {
            QJsonObject obj;
            obj["id"] = it->id;
            obj["kind"] = "image";
            obj["x"] = it->x; obj["y"] = it->y; obj["w"] = it->w; obj["h"] = it->h;
            obj["opacity"] = it->opacity;
            if (it->pdfPageIndex >= 0 || state.lockedIds.contains(it->id)) {
                obj["pdf_page_index"] = it->pdfPageIndex;
            }
            const bool backedByPdf = (hasEmbeddedPdf && it->pdfPageIndex >= 0);
            if (!backedByPdf && !it->imageBytes.isEmpty()) {
                const QString assetPath = QString("assets/%1.%2").arg(it->id, guessAssetExt(it->imageBytes));
                obj["asset"] = assetPath;
                zipEntries.append({assetPath, it->imageBytes, false});
            }
            items.append(obj);
        } else {
            items.append(it->toJson());
        }
    }
    root["items"] = items;

    QJsonObject manifest;
    manifest["format"] = "slate";
    manifest["version"] = 4;
    zipEntries.prepend({QStringLiteral("board.json"), QJsonDocument(root).toJson(QJsonDocument::Compact), true});
    zipEntries.prepend({QStringLiteral("manifest.json"), QJsonDocument(manifest).toJson(QJsonDocument::Compact), true});

    QByteArray zipData;
    if (!writeZipBytes(zipEntries, zipData)) {
        if (errOut) *errOut = "Failed to build .slate v4 zip archive";
        return false;
    }

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    f.write(zipData);
    if (!f.commit()) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    return true;
}

bool loadSlateFile(const QString& path, BoardState& out, QString* errOut) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    const QByteArray raw = f.readAll();
    QByteArray jsonBytes;
    QHash<QString, QByteArray> zipAssets;
    bool isZip = false;

    if (raw.size() >= 4 && static_cast<uchar>(raw[0]) == 0x50 && static_cast<uchar>(raw[1]) == 0x4B &&
        (static_cast<uchar>(raw[2]) == 0x03 || static_cast<uchar>(raw[2]) == 0x05)) {
        isZip = true;
        if (!readZipBytes(raw, zipAssets, errOut)) {
            return false;
        }
        if (!zipAssets.contains("board.json")) {
            if (errOut) *errOut = "Missing board.json inside .slate archive";
            return false;
        }
        jsonBytes = zipAssets.value("board.json");
    } else if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0x1F && static_cast<unsigned char>(raw[1]) == 0x8B) {
        if (!gzipDecompress(raw, jsonBytes)) {
            if (errOut) *errOut = "Failed to decompress .slate archive";
            return false;
        }
    } else {
        jsonBytes = raw;  // v1/v2 plain JSON compatibility
    }

    QJsonParseError pe{};
    const auto doc = QJsonDocument::fromJson(jsonBytes, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errOut) *errOut = pe.errorString();
        return false;
    }

    const QJsonObject root = doc.object();
    out = BoardState{};
    out.bgColor = root["bg_color"].toString("#12141A");
    out.bgPattern = root["bg_pattern"].toString("dots");
    out.gridSpacing = root["grid_spacing"].toInt(32);
    out.gridOpacity = root["grid_opacity"].toDouble(0.22);
    out.mode = root["mode"].toString("board");
    out.layoutMode = root["layout_mode"].toString("infinite");
    out.pageSize = root["page_size"].toString("A4");
    out.pageOrientation = root["page_orientation"].toString("portrait");
    out.pageCount = std::max(1, root["page_count"].toInt(1));
    out.showPageBorders = root["show_page_borders"].toBool(true);

    for (const auto& v : root["page_offsets"].toArray()) out.pageOffsets.append(v.toDouble());
    for (const auto& v : root["locked_ids"].toArray()) out.lockedIds.insert(v.toString());
    out.sourcePdfPath = root["source_pdf_path"].toString();
    if (isZip) {
        const QString pdfAsset = root["pdf_asset"].toString();
        if (!pdfAsset.isEmpty() && zipAssets.contains(pdfAsset)) {
            out.pdfBytes = zipAssets.value(pdfAsset);
        }
    }

    const QJsonObject cam = root["camera"].toObject();
    out.camX = cam["x"].toDouble(0.0);
    out.camY = cam["y"].toDouble(0.0);
    out.zoom = cam["zoom"].toDouble(1.0);

    for (const auto& v : root["items"].toArray()) {
        const QJsonObject obj = v.toObject();
        if (auto it = BoardItem::fromJson(obj)) {
            if (isZip && it->kind == BoardItem::Kind::Image && it->imageBytes.isEmpty()) {
                const QString asset = obj["asset"].toString();
                if (!asset.isEmpty() && zipAssets.contains(asset)) {
                    it->imageBytes = zipAssets.value(asset);
                }
            }
            out.items.append(it);
        }
    }
    return true;
}

static QString xmlEsc(const QString& s) {
    QString r = s;
    r.replace('&', "&amp;").replace('<', "&lt;").replace('>', "&gt;").replace('"', "&quot;");
    return r;
}

static QString svgDashAttr(const QString& style, double width) {
    if (style == "dashed") {
        return QString(" stroke-dasharray=\"%1 %2\"").arg(width * 3.0).arg(width * 2.0);
    }
    if (style == "dotted") {
        return QString(" stroke-dasharray=\"%1 %2\"").arg(std::max(1.0, width * 0.35)).arg(width * 2.0);
    }
    return {};
}

static QString svgImageDataUri(const BoardItem& it) {
    QByteArray raw = it.imageBytes;
    QString mime = "image/png";
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xFF &&
        static_cast<unsigned char>(raw[1]) == 0xD8 && static_cast<unsigned char>(raw[2]) == 0xFF) {
        mime = "image/jpeg";
    } else if (raw.startsWith("\x89PNG")) {
        mime = "image/png";
    } else if (!it.ensureImage().isNull()) {
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        it.ensureImage().save(&buf, "PNG");
        raw = png;
    }
    if (raw.isEmpty()) return {};
    return QString("data:%1;base64,%2").arg(mime, QString::fromLatin1(raw.toBase64()));
}

bool exportSvgFile(const QString& path, const BoardState& state, QString* errOut) {
    QRectF bounds;
    bool first = true;
    for (const auto& it : state.items) {
        if (!it) continue;
        const QRectF r = it->boundingRect();
        if (first) { bounds = r; first = false; }
        else bounds = bounds.united(r);
    }
    if (first) bounds = QRectF(0, 0, 800, 600);
    bounds = bounds.adjusted(-40, -40, 40, 40);

    QString svg;
    svg += QString("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1\" height=\"%2\" viewBox=\"%3 %4 %1 %2\">\n")
               .arg(bounds.width()).arg(bounds.height()).arg(bounds.x()).arg(bounds.y());
    svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"%5\"/>\n")
               .arg(bounds.x()).arg(bounds.y()).arg(bounds.width()).arg(bounds.height()).arg(xmlEsc(state.bgColor));

    for (const auto& it : state.items) {
        if (!it) continue;
        if (it->kind == BoardItem::Kind::Stroke && it->points.size() >= 2) {
            if (it->penType == "rainbow") {
                for (int i = 1; i < it->points.size(); ++i) {
                    const QColor rc = QColor::fromHsvF(std::fmod(i * 0.028, 1.0), 0.85, 1.0);
                    svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-opacity=\"%7\" stroke-linecap=\"round\"/>\n")
                               .arg(it->points[i - 1].x).arg(it->points[i - 1].y)
                               .arg(it->points[i].x).arg(it->points[i].y)
                               .arg(rc.name()).arg(it->width).arg(it->opacity);
                }
            } else {
                QString d = QString("M %1 %2").arg(it->points[0].x).arg(it->points[0].y);
                if (it->points.size() >= 3) {
                    for (int i = 1; i < it->points.size() - 1; ++i) {
                        const double mx = (it->points[i].x + it->points[i + 1].x) * 0.5;
                        const double my = (it->points[i].y + it->points[i + 1].y) * 0.5;
                        d += QString(" Q %1 %2 %3 %4").arg(it->points[i].x).arg(it->points[i].y).arg(mx).arg(my);
                    }
                    d += QString(" L %1 %2").arg(it->points.last().x).arg(it->points.last().y);
                } else {
                    d += QString(" L %1 %2").arg(it->points[1].x).arg(it->points[1].y);
                }
                const QString cap = (it->penType == "highlighter") ? "butt" : "round";
                const QString join = (it->penType == "highlighter") ? "bevel" : "round";
                svg += QString("  <path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"%3\" stroke-opacity=\"%4\" stroke-linecap=\"%5\" stroke-linejoin=\"%6\"%7/>\n")
                           .arg(d, xmlEsc(it->color)).arg(it->width).arg(it->opacity)
                           .arg(cap, join, svgDashAttr(it->style, it->width));
            }
        } else if (it->kind == BoardItem::Kind::Shape) {
            const QRectF r(std::min(it->x1, it->x2), std::min(it->y1, it->y2),
                           std::abs(it->x2 - it->x1), std::abs(it->y2 - it->y1));
            const QString fill = it->fillColor.isEmpty() ? "none" : xmlEsc(it->fillColor);
            const QString fillOp = it->fillColor.isEmpty() ? "" : QString(" fill-opacity=\"%1\"").arg(it->opacity);
            const QString dash = svgDashAttr(it->style, it->width);
            if (it->shapeType == "rect") {
                svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"%5\"%6 stroke=\"%7\" stroke-width=\"%8\" stroke-opacity=\"%9\" stroke-linejoin=\"miter\"%10/>\n")
                           .arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())
                           .arg(fill, fillOp, xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
            } else if (it->shapeType == "ellipse") {
                svg += QString("  <ellipse cx=\"%1\" cy=\"%2\" rx=\"%3\" ry=\"%4\" fill=\"%5\"%6 stroke=\"%7\" stroke-width=\"%8\" stroke-opacity=\"%9\"%10/>\n")
                           .arg(r.center().x()).arg(r.center().y()).arg(r.width() / 2.0).arg(r.height() / 2.0)
                           .arg(fill, fillOp, xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
            } else if (it->shapeType == "diamond") {
                const QString pts = QString("%1,%2 %3,%4 %5,%6 %7,%8")
                                        .arg(r.center().x()).arg(r.top())
                                        .arg(r.right()).arg(r.center().y())
                                        .arg(r.center().x()).arg(r.bottom())
                                        .arg(r.left()).arg(r.center().y());
                svg += QString("  <polygon points=\"%1\" fill=\"%2\"%3 stroke=\"%4\" stroke-width=\"%5\" stroke-opacity=\"%6\" stroke-linejoin=\"round\"%7/>\n")
                           .arg(pts, fill, fillOp, xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
            } else if (it->shapeType == "triangle") {
                const QString pts = QString("%1,%2 %3,%4 %5,%6")
                                        .arg(r.center().x()).arg(r.top())
                                        .arg(r.right()).arg(r.bottom())
                                        .arg(r.left()).arg(r.bottom());
                svg += QString("  <polygon points=\"%1\" fill=\"%2\"%3 stroke=\"%4\" stroke-width=\"%5\" stroke-opacity=\"%6\" stroke-linejoin=\"round\"%7/>\n")
                           .arg(pts, fill, fillOp, xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
            } else if (it->shapeType == "arrow") {
                svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-opacity=\"%7\" stroke-linecap=\"round\"%8/>\n")
                           .arg(it->x1).arg(it->y1).arg(it->x2).arg(it->y2)
                           .arg(xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
                const double angle = std::atan2(it->y2 - it->y1, it->x2 - it->x1);
                const double head = std::max(8.5, it->width * 3.0);
                const QPointF p1(it->x2 - head * std::cos(angle - 0.38), it->y2 - head * std::sin(angle - 0.38));
                const QPointF p2(it->x2 - head * std::cos(angle + 0.38), it->y2 - head * std::sin(angle + 0.38));
                svg += QString("  <polyline points=\"%1,%2 %3,%4 %5,%6\" fill=\"none\" stroke=\"%7\" stroke-width=\"%8\" stroke-opacity=\"%9\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n")
                           .arg(p1.x()).arg(p1.y()).arg(it->x2).arg(it->y2).arg(p2.x()).arg(p2.y())
                           .arg(xmlEsc(it->color)).arg(it->width).arg(it->opacity);
            } else if (it->shapeType == "coord2d" || it->shapeType == "coord3d") {
                auto addAxisSvg = [&](double ax1, double ay1, double ax2, double ay2) {
                    svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-opacity=\"%7\" stroke-linecap=\"round\"%8/>\n")
                               .arg(ax1).arg(ay1).arg(ax2).arg(ay2)
                               .arg(xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
                    const double ang = std::atan2(ay2 - ay1, ax2 - ax1);
                    const double head = std::max(10.0, it->width * 3.6);
                    const QPointF p1(ax2 - head * std::cos(ang - 0.45), ay2 - head * std::sin(ang - 0.45));
                    const QPointF p2(ax2 - head * std::cos(ang + 0.45), ay2 - head * std::sin(ang + 0.45));
                    svg += QString("  <polyline points=\"%1,%2 %3,%4 %5,%6\" fill=\"none\" stroke=\"%7\" stroke-width=\"%8\" stroke-opacity=\"%9\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n")
                               .arg(p1.x()).arg(p1.y()).arg(ax2).arg(ay2).arg(p2.x()).arg(p2.y())
                               .arg(xmlEsc(it->color)).arg(it->width).arg(it->opacity);
                };
                addAxisSvg(it->x1, it->y1, it->x2, it->y1);
                addAxisSvg(it->x1, it->y1, it->x1, it->y2);
                if (it->shapeType == "coord3d") {
                    const double dx = it->x2 - it->x1;
                    const double dy = it->y2 - it->y1;
                    const double zLen = std::max(24.0, 0.52 * std::hypot(dx, dy));
                    const double sx = (dx >= 0.0) ? -1.0 : 1.0;
                    const double sy = (dy >= 0.0) ? 1.0 : -1.0;
                    addAxisSvg(it->x1, it->y1, it->x1 + sx * zLen * 0.78, it->y1 + sy * zLen * 0.62);
                }
            } else {
                svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-opacity=\"%7\" stroke-linecap=\"round\"%8/>\n")
                           .arg(it->x1).arg(it->y1).arg(it->x2).arg(it->y2)
                           .arg(xmlEsc(it->color)).arg(it->width).arg(it->opacity).arg(dash);
            }
        } else if (it->kind == BoardItem::Kind::Note) {
            svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" rx=\"10\" fill=\"%5\"/>\n")
                       .arg(it->x).arg(it->y).arg(it->w).arg(it->h).arg(xmlEsc(it->bgColor));
            const QStringList lines = it->text.split('\n');
            svg += QString("  <text x=\"%1\" y=\"%2\" fill=\"%3\" font-size=\"%4\" font-family=\"sans-serif\">")
                       .arg(it->x + 14).arg(it->y + 14 + it->fontSize).arg(xmlEsc(it->textColor)).arg(it->fontSize);
            for (int i = 0; i < lines.size(); ++i) {
                svg += QString("<tspan x=\"%1\" dy=\"%2\">%3</tspan>")
                           .arg(it->x + 14).arg(i == 0 ? QStringLiteral("0") : QStringLiteral("1.35em")).arg(xmlEsc(lines[i]));
            }
            svg += "</text>\n";
        } else if (it->kind == BoardItem::Kind::Text) {
            const QStringList lines = it->text.split('\n');
            const QString fw = it->bold ? QStringLiteral(" font-weight=\"bold\"") : QString();
            const QString ff = it->fontFamily.isEmpty() ? QStringLiteral("sans-serif") : xmlEsc(it->fontFamily);
            svg += QString("  <text x=\"%1\" y=\"%2\" fill=\"%3\" font-size=\"%4\" font-family=\"%5\"%6>")
                       .arg(it->x).arg(it->y + it->fontSize).arg(xmlEsc(it->color)).arg(it->fontSize).arg(ff, fw);
            for (int i = 0; i < lines.size(); ++i) {
                svg += QString("<tspan x=\"%1\" dy=\"%2\">%3</tspan>")
                           .arg(it->x).arg(i == 0 ? QStringLiteral("0") : QStringLiteral("1.35em")).arg(xmlEsc(lines[i]));
            }
            svg += "</text>\n";
        } else if (it->kind == BoardItem::Kind::Image) {
            if (state.lockedIds.contains(it->id)) {
                svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"#FFFFFF\"/>\n")
                           .arg(it->x).arg(it->y).arg(it->w).arg(it->h);
            }
            const QString uri = svgImageDataUri(*it);
            if (!uri.isEmpty()) {
                svg += QString("  <image x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" opacity=\"%5\" preserveAspectRatio=\"none\" href=\"%6\"/>\n")
                           .arg(it->x).arg(it->y).arg(it->w).arg(it->h).arg(it->opacity).arg(uri);
            }
        }
    }
    svg += "</svg>\n";

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    f.write(svg.toUtf8());
    return f.commit();
}

}  // namespace slate
