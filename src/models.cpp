#include "models.h"

#include <QBuffer>
#include <QFile>
#include <QFontMetricsF>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <zlib.h>

namespace slate {

QString newId() {
    return QUuid::createUuid().toString(QUuid::Id128).left(12);
}

QRectF BoardItem::boundingRect() const {
    switch (kind) {
        case Kind::Stroke: {
            if (points.isEmpty()) return {};
            double minX = points[0].x, maxX = points[0].x;
            double minY = points[0].y, maxY = points[0].y;
            for (const auto& pt : points) {
                minX = std::min(minX, pt.x);
                maxX = std::max(maxX, pt.x);
                minY = std::min(minY, pt.y);
                maxY = std::max(maxY, pt.y);
            }
            const double pad = std::max(6.0, width * 1.2);
            return QRectF(minX - pad, minY - pad, (maxX - minX) + 2.0 * pad, (maxY - minY) + 2.0 * pad);
        }
        case Kind::Shape: {
            const double pad = std::max(8.0, width * 1.5);
            return QRectF(std::min(x1, x2) - pad, std::min(y1, y2) - pad,
                          std::abs(x2 - x1) + 2.0 * pad, std::abs(y2 - y1) + 2.0 * pad);
        }
        case Kind::Note:
        case Kind::Image:
            return QRectF(x, y, w, h);
        case Kind::Text: {
            const auto lines = text.split('\n');
            double maxLen = 40.0;
            for (const auto& ln : lines) {
                maxLen = std::max(maxLen, static_cast<double>(ln.size()) * fontSize * 0.65);
            }
            return QRectF(x, y, maxLen + 20.0, std::max(1, static_cast<int>(lines.size())) * fontSize * 1.4 + 12.0);
        }
    }
    return {};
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
}

const QImage& BoardItem::ensureImage() const {
    if (cachedImage.isNull() && !imageBytes.isEmpty()) {
        cachedImage.loadFromData(imageBytes);
    }
    return cachedImage;
}

std::shared_ptr<BoardItem> BoardItem::clone() const {
    auto c = std::make_shared<BoardItem>(*this);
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
            break;
        case Kind::Image:
            o["kind"] = "image";
            o["x"] = x; o["y"] = y; o["w"] = w; o["h"] = h;
            o["data_b64"] = QString::fromLatin1(imageBytes.toBase64());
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
    } else if (k == "image") {
        it->kind = Kind::Image;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->w = obj["w"].toDouble(240.0);
        it->h = obj["h"].toDouble(180.0);
        it->opacity = obj["opacity"].toDouble(1.0);
        const QString b64 = obj["data_b64"].toString();
        if (!b64.isEmpty()) {
            it->imageBytes = QByteArray::fromBase64(b64.toLatin1());
        }
    } else {
        return nullptr;
    }
    return it;
}

static bool gzipCompress(const QByteArray& input, QByteArray& output) {
    z_stream zs{};
    if (deflateInit2(&zs, Z_BEST_SPEED, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) {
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

bool saveSlateFile(const QString& path, const BoardState& state, QString* errOut) {
    QJsonObject root;
    root["format"] = "slate";
    root["version"] = 3;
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

    QJsonObject cam;
    cam["x"] = state.camX;
    cam["y"] = state.camY;
    cam["zoom"] = state.zoom;
    root["camera"] = cam;

    QJsonArray items;
    for (const auto& it : state.items) {
        if (it) items.append(it->toJson());
    }
    root["items"] = items;

    const QByteArray jsonBytes = QJsonDocument(root).toJson(QJsonDocument::Compact);
    QByteArray compressed;
    if (!gzipCompress(jsonBytes, compressed)) {
        if (errOut) *errOut = "gzip compression failed";
        return false;
    }

    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (errOut) *errOut = f.errorString();
        return false;
    }
    f.write(compressed);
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
    if (raw.size() >= 2 && static_cast<unsigned char>(raw[0]) == 0x1F && static_cast<unsigned char>(raw[1]) == 0x8B) {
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

    const QJsonObject cam = root["camera"].toObject();
    out.camX = cam["x"].toDouble(0.0);
    out.camY = cam["y"].toDouble(0.0);
    out.zoom = cam["zoom"].toDouble(1.0);

    for (const auto& v : root["items"].toArray()) {
        if (auto it = BoardItem::fromJson(v.toObject())) {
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
            QString d = QString("M %1 %2").arg(it->points[0].x).arg(it->points[0].y);
            for (int i = 1; i < it->points.size(); ++i) {
                d += QString(" L %1 %2").arg(it->points[i].x).arg(it->points[i].y);
            }
            svg += QString("  <path d=\"%1\" fill=\"none\" stroke=\"%2\" stroke-width=\"%3\" stroke-opacity=\"%4\" stroke-linecap=\"round\" stroke-linejoin=\"round\"/>\n")
                       .arg(d, xmlEsc(it->color)).arg(it->width).arg(it->opacity);
        } else if (it->kind == BoardItem::Kind::Shape) {
            const QRectF r(std::min(it->x1, it->x2), std::min(it->y1, it->y2),
                           std::abs(it->x2 - it->x1), std::abs(it->y2 - it->y1));
            const QString fill = it->fillColor.isEmpty() ? "none" : xmlEsc(it->fillColor);
            if (it->shapeType == "rect") {
                svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" rx=\"6\" fill=\"%5\" stroke=\"%6\" stroke-width=\"%7\"/>\n")
                           .arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()).arg(fill, xmlEsc(it->color)).arg(it->width);
            } else if (it->shapeType == "ellipse") {
                svg += QString("  <ellipse cx=\"%1\" cy=\"%2\" rx=\"%3\" ry=\"%4\" fill=\"%5\" stroke=\"%6\" stroke-width=\"%7\"/>\n")
                           .arg(r.center().x()).arg(r.center().y()).arg(r.width() / 2.0).arg(r.height() / 2.0)
                           .arg(fill, xmlEsc(it->color)).arg(it->width);
            } else {
                svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-linecap=\"round\"/>\n")
                           .arg(it->x1).arg(it->y1).arg(it->x2).arg(it->y2).arg(xmlEsc(it->color)).arg(it->width);
            }
        } else if (it->kind == BoardItem::Kind::Note) {
            svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" rx=\"10\" fill=\"%5\"/>\n")
                       .arg(it->x).arg(it->y).arg(it->w).arg(it->h).arg(xmlEsc(it->bgColor));
            svg += QString("  <text x=\"%1\" y=\"%2\" fill=\"%3\" font-size=\"%4\">%5</text>\n")
                       .arg(it->x + 14).arg(it->y + 28).arg(xmlEsc(it->textColor)).arg(it->fontSize).arg(xmlEsc(it->text));
        } else if (it->kind == BoardItem::Kind::Text) {
            svg += QString("  <text x=\"%1\" y=\"%2\" fill=\"%3\" font-size=\"%4\">%5</text>\n")
                       .arg(it->x).arg(it->y + it->fontSize).arg(xmlEsc(it->color)).arg(it->fontSize).arg(xmlEsc(it->text));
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
