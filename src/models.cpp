#include "models.h"

#include <QBuffer>
#include <QDataStream>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QTransform>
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
    ribbonDirty = true;
}

QRectF BoardItem::unrotatedTightBounds() const {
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
                return QRectF(minX, minY, maxX - minX, maxY - minY);
            }
            return {};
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
            return QRectF(minX, minY, maxX - minX, maxY - minY);
        }
        case Kind::Note:
        case Kind::Image:
            return QRectF(x, y, w, h);
        case Kind::Text: {
            QFont f;
            if (!fontFamily.isEmpty()) f.setFamily(fontFamily);
            f.setPointSize(fontSize);
            f.setBold(bold);
            const QFontMetricsF fm(f);
            const QString sample = text.isEmpty() ? QStringLiteral("Ag") : text;
            const QRectF br = fm.boundingRect(QRectF(0, 0, 1e6, 1e6), Qt::AlignLeft | Qt::AlignTop, sample);
            return QRectF(x, y, std::max(24.0, br.width() + 14.0), std::max(20.0, br.height() + 8.0));
        }
    }
    return {};
}

QPointF BoardItem::rotationCenter() const {
    return unrotatedTightBounds().center();
}

void BoardItem::rotateAround(const QPointF& pivot, double deltaDeg) {
    if (std::abs(deltaDeg) <= 1e-6) return;
    const double rad = deltaDeg * (3.14159265358979323846 / 180.0);
    const double c = std::cos(rad);
    const double s = std::sin(rad);
    auto rotPt = [&](double px, double py) -> QPointF {
        const double dx = px - pivot.x();
        const double dy = py - pivot.y();
        return QPointF(pivot.x() + dx * c - dy * s,
                       pivot.y() + dx * s + dy * c);
    };

    if (kind == Kind::Stroke) {
        for (auto& pt : points) {
            const QPointF np = rotPt(pt.x, pt.y);
            pt.x = np.x();
            pt.y = np.y();
        }
        invalidateGeometry();
        return;
    }
    if (kind == Kind::Shape && (shapeType == "line" || shapeType == "arrow")) {
        const QPointF np1 = rotPt(x1, y1);
        const QPointF np2 = rotPt(x2, y2);
        x1 = np1.x(); y1 = np1.y();
        x2 = np2.x(); y2 = np2.y();
        invalidateGeometry();
        return;
    }
    const QPointF oldCenter = rotationCenter();
    const QPointF newCenter = rotPt(oldCenter.x(), oldCenter.y());
    const QPointF shift = newCenter - oldCenter;
    if (kind == Kind::Shape) {
        x1 += shift.x(); y1 += shift.y();
        x2 += shift.x(); y2 += shift.y();
    } else {
        x += shift.x(); y += shift.y();
    }
    double norm = std::fmod(rotation + deltaDeg, 360.0);
    if (norm > 180.0) norm -= 360.0;
    if (norm <= -180.0) norm += 360.0;
    rotation = (std::abs(norm) < 1e-6) ? 0.0 : norm;
    invalidateGeometry();
}

QRectF BoardItem::tightBounds() const {
    if (!boundsDirty) return cachedTightBounds;
    QRectF tb = unrotatedTightBounds();
    if (!tb.isNull() && std::abs(rotation) > 1e-4 && kind != Kind::Stroke) {
        const QPointF ctr = tb.center();
        QTransform xf;
        xf.translate(ctr.x(), ctr.y());
        xf.rotate(rotation);
        xf.translate(-ctr.x(), -ctr.y());
        tb = xf.mapRect(tb);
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

namespace {

struct CubicSpan {
    QPointF p1;
    QPointF c1;
    QPointF c2;
    QPointF p2;
    double r1 = 1.75;
    double r2 = 1.75;
};

double strokePointHalfWidth(const BoardItem& it, const StrokePoint& pt,
                            bool usePressure, bool useTilt, double pressureGamma) {
    const bool hl = (it.penType == "highlighter");
    double pMul = 1.0;
    if (usePressure && !hl) {
        const double pAdj = std::pow(std::clamp(pt.pressure, 0.0, 1.0), std::clamp(pressureGamma, 0.4, 2.2));
        pMul = 0.40 + 0.90 * pAdj;
    }
    double tMul = 1.0;
    if (useTilt && pt.tilt > 0.12) {
        const double tn = std::clamp((pt.tilt - 0.12) / 0.88, 0.0, 1.0);
        tMul = hl ? (1.0 + 1.50 * std::pow(tn, 1.1)) : (1.0 + 2.60 * std::pow(tn, 1.15));
    }
    return std::max(0.4, 0.5 * it.width * pMul * tMul);
}

QVector<CubicSpan> buildCentripetalSpans(const BoardItem& it, bool smooth,
                                         bool usePressure, bool useTilt, double pressureGamma) {
    QVector<StrokePoint> pts;
    pts.reserve(it.points.size());
    for (int i = 0; i < it.points.size(); ++i) {
        const auto& pt = it.points[i];
        if (pts.isEmpty() || i + 1 == it.points.size()) {
            if (!pts.isEmpty() && std::hypot(pt.x - pts.last().x, pt.y - pts.last().y) < 1e-4) {
                pts.last() = pt;
            } else {
                pts.append(pt);
            }
        } else if (std::hypot(pt.x - pts.last().x, pt.y - pts.last().y) >= 0.05) {
            pts.append(pt);
        }
    }

    QVector<CubicSpan> spans;
    if (pts.size() < 2) return spans;
    const int n = pts.size();
    spans.reserve(n - 1);

    auto ptRadius = [&](const StrokePoint& s) {
        return strokePointHalfWidth(it, s, usePressure, useTilt, pressureGamma);
    };

    for (int i = 0; i < n - 1; ++i) {
        const QPointF p1(pts[i].x, pts[i].y);
        const QPointF p2(pts[i + 1].x, pts[i + 1].y);
        const double r1 = ptRadius(pts[i]);
        const double r2 = ptRadius(pts[i + 1]);
        const QPointF seg = p2 - p1;
        const double segLen = std::hypot(seg.x(), seg.y());

        if (!smooth || n < 3 || segLen < 1e-4) {
            spans.append({p1, p1 + seg / 3.0, p1 + (seg * 2.0) / 3.0, p2, r1, r2});
            continue;
        }

        const QPointF p0 = (i > 0) ? QPointF(pts[i - 1].x, pts[i - 1].y) : (2.0 * p1 - p2);
        const QPointF p3 = (i + 2 < n) ? QPointF(pts[i + 2].x, pts[i + 2].y) : (2.0 * p2 - p1);

        const double d1 = std::max(0.15, std::sqrt(std::hypot(p1.x() - p0.x(), p1.y() - p0.y())));
        const double d2 = std::max(0.15, std::sqrt(segLen));
        const double d3 = std::max(0.15, std::sqrt(std::hypot(p3.x() - p2.x(), p3.y() - p2.y())));

        QPointF h1 = (d1 * d1 * seg + d2 * d2 * (p1 - p0)) / (3.0 * d1 * (d1 + d2));
        QPointF h2 = -(d3 * d3 * seg + d2 * d2 * (p3 - p2)) / (3.0 * d3 * (d2 + d3));

        const double maxHandle = 0.48 * segLen;
        const double len1 = std::hypot(h1.x(), h1.y());
        if (len1 > maxHandle && len1 > 1e-6) h1 *= (maxHandle / len1);
        const double len2 = std::hypot(h2.x(), h2.y());
        if (len2 > maxHandle && len2 > 1e-6) h2 *= (maxHandle / len2);

        spans.append({p1, p1 + h1, p2 + h2, p2, r1, r2});
    }
    return spans;
}

QPointF evalCubicPos(const CubicSpan& sp, double t) {
    const double u = 1.0 - t;
    const double uu = u * u;
    const double tt = t * t;
    return (uu * u) * sp.p1 + (3.0 * uu * t) * sp.c1 + (3.0 * u * tt) * sp.c2 + (tt * t) * sp.p2;
}

QPointF evalCubicTan(const CubicSpan& sp, double t) {
    const double u = 1.0 - t;
    QPointF d = (3.0 * u * u) * (sp.c1 - sp.p1) + (6.0 * u * t) * (sp.c2 - sp.c1) + (3.0 * t * t) * (sp.p2 - sp.c2);
    if (std::hypot(d.x(), d.y()) < 1e-6) d = sp.p2 - sp.p1;
    return d;
}

QString painterPathToSvgD(const QPainterPath& path) {
    QString d;
    d.reserve(path.elementCount() * 14);
    for (int i = 0; i < path.elementCount(); ++i) {
        const QPainterPath::Element e = path.elementAt(i);
        if (e.type == QPainterPath::MoveToElement) {
            if (!d.isEmpty()) d += ' ';
            d += QString("M %1 %2").arg(e.x, 0, 'f', 2).arg(e.y, 0, 'f', 2);
        } else if (e.type == QPainterPath::LineToElement) {
            d += QString(" L %1 %2").arg(e.x, 0, 'f', 2).arg(e.y, 0, 'f', 2);
        } else if (e.type == QPainterPath::CurveToElement && i + 2 < path.elementCount()) {
            const QPainterPath::Element c2 = path.elementAt(i + 1);
            const QPainterPath::Element end = path.elementAt(i + 2);
            d += QString(" C %1 %2 %3 %4 %5 %6")
                     .arg(e.x, 0, 'f', 2).arg(e.y, 0, 'f', 2)
                     .arg(c2.x, 0, 'f', 2).arg(c2.y, 0, 'f', 2)
                     .arg(end.x, 0, 'f', 2).arg(end.y, 0, 'f', 2);
            i += 2;
        }
    }
    return d;
}

}  // namespace

bool BoardItem::hasVariableWidth(bool usePressure, bool useTilt) const {
    if (points.size() < 2) return false;
    if (useTilt) {
        for (const auto& pt : points) {
            if (pt.tilt > 0.12) return true;
        }
    }
    if (usePressure && penType != "highlighter") {
        double minP = points[0].pressure, maxP = points[0].pressure;
        for (const auto& pt : points) {
            minP = std::min(minP, pt.pressure);
            maxP = std::max(maxP, pt.pressure);
        }
        if ((maxP - minP) >= 0.03) return true;
    }
    return false;
}

const QPainterPath& BoardItem::ensureSplinePath(bool smooth) const {
    if (!pathDirty && cachedSmooth == smooth && !cachedSplinePath.isEmpty()) {
        return cachedSplinePath;
    }
    QPainterPath path;
    const auto spans = buildCentripetalSpans(*this, smooth, false, false, 1.0);
    if (!spans.isEmpty()) {
        path.moveTo(spans[0].p1);
        for (const auto& sp : spans) {
            if (smooth && points.size() >= 3) {
                path.cubicTo(sp.c1, sp.c2, sp.p2);
            } else {
                path.lineTo(sp.p2);
            }
        }
    }
    cachedSplinePath = std::move(path);
    cachedSmooth = smooth;
    pathDirty = false;
    return cachedSplinePath;
}

const QPainterPath& BoardItem::ensureRibbonPath(bool smooth, bool usePressure, bool useTilt, double pressureGamma) const {
    const quint64 key = (static_cast<quint64>(smooth ? 1 : 0)) |
                        (static_cast<quint64>(usePressure ? 1 : 0) << 1) |
                        (static_cast<quint64>(useTilt ? 1 : 0) << 2) |
                        (static_cast<quint64>(qRound(std::clamp(pressureGamma, 0.4, 2.2) * 1000.0)) << 4);
    if (!ribbonDirty && cachedRibbonKey == key && !cachedRibbonPath.isEmpty()) {
        return cachedRibbonPath;
    }

    QPainterPath ribbon;
    ribbon.setFillRule(Qt::WindingFill);
    const auto spans = buildCentripetalSpans(*this, smooth, usePressure, useTilt, pressureGamma);
    if (spans.isEmpty()) {
        if (!points.isEmpty()) {
            const double r = strokePointHalfWidth(*this, points[0], usePressure, useTilt, pressureGamma);
            ribbon.addEllipse(QPointF(points[0].x, points[0].y), r, r);
        }
        cachedRibbonPath = std::move(ribbon);
        cachedRibbonKey = key;
        ribbonDirty = false;
        return cachedRibbonPath;
    }

    struct RailSample { QPointF center; QPointF normal; double r; };
    QVector<RailSample> samples;
    samples.reserve(spans.size() * 6);

    QPointF prevNormal(0.0, -1.0);
    bool haveNormal = false;
    auto pushSample = [&](const QPointF& pos, QPointF tan, double rad) {
        const double tLen = std::hypot(tan.x(), tan.y());
        QPointF n = (tLen > 1e-6) ? QPointF(-tan.y() / tLen, tan.x() / tLen) : prevNormal;
        if (haveNormal && QPointF::dotProduct(n, prevNormal) < -0.92) {
            n = prevNormal;
        }
        prevNormal = n;
        haveNormal = true;
        samples.append({pos, n, rad});
    };

    for (int s = 0; s < spans.size(); ++s) {
        const auto& sp = spans[s];
        const double chord = std::hypot(sp.p2.x() - sp.p1.x(), sp.p2.y() - sp.p1.y());
        const int steps = (smooth && points.size() >= 3)
                              ? std::clamp(static_cast<int>(std::ceil(chord / 3.5)), 4, 14)
                              : std::clamp(static_cast<int>(std::ceil(chord / 8.0)), 2, 6);
        for (int k = (s == 0 ? 0 : 1); k <= steps; ++k) {
            const double t = static_cast<double>(k) / steps;
            const double wEase = t * t * (3.0 - 2.0 * t);
            const double rad = sp.r1 + (sp.r2 - sp.r1) * wEase;
            pushSample(evalCubicPos(sp, t), evalCubicTan(sp, t), rad);
        }
    }

    if (samples.size() >= 2) {
        const bool flatCaps = (penType == "highlighter");
        ribbon.moveTo(samples.first().center + samples.first().normal * samples.first().r);
        for (int i = 1; i < samples.size(); ++i) {
            ribbon.lineTo(samples[i].center + samples[i].normal * samples[i].r);
        }
        const auto& last = samples.last();
        if (!flatCaps) {
            const double startAng = std::atan2(last.normal.y(), last.normal.x());
            constexpr int kArcSteps = 7;
            for (int a = 1; a < kArcSteps; ++a) {
                const double ang = startAng - (M_PI * a) / kArcSteps;
                ribbon.lineTo(last.center + QPointF(std::cos(ang), std::sin(ang)) * last.r);
            }
        }
        for (int i = samples.size() - 1; i >= 0; --i) {
            ribbon.lineTo(samples[i].center - samples[i].normal * samples[i].r);
        }
        const auto& first = samples.first();
        if (!flatCaps) {
            const double startAng = std::atan2(-first.normal.y(), -first.normal.x());
            constexpr int kArcSteps = 7;
            for (int a = 1; a < kArcSteps; ++a) {
                const double ang = startAng - (M_PI * a) / kArcSteps;
                ribbon.lineTo(first.center + QPointF(std::cos(ang), std::sin(ang)) * first.r);
            }
        }
        ribbon.closeSubpath();
    }

    cachedRibbonPath = std::move(ribbon);
    cachedRibbonKey = key;
    ribbonDirty = false;
    return cachedRibbonPath;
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
        QImage raw;
        if (raw.loadFromData(imageBytes)) {
            cachedImage = (raw.format() == QImage::Format_ARGB32_Premultiplied ||
                           raw.format() == QImage::Format_RGB32)
                              ? std::move(raw)
                              : raw.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        }
    }
    return cachedImage;
}

std::shared_ptr<BoardItem> BoardItem::clone() const {
    auto c = std::make_shared<BoardItem>(*this);
    c->cachedImage = QImage();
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
                if (pt.tilt > 0.01) p.append(pt.tilt);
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
            if (std::abs(rotation) > 1e-4) o["rotation"] = rotation;
            break;
        case Kind::Note:
            o["kind"] = "note";
            o["x"] = x; o["y"] = y; o["w"] = w; o["h"] = h;
            o["text"] = text;
            o["bg_color"] = bgColor;
            o["text_color"] = textColor;
            o["font_size"] = fontSize;
            if (std::abs(rotation) > 1e-4) o["rotation"] = rotation;
            break;
        case Kind::Text:
            o["kind"] = "text";
            o["x"] = x; o["y"] = y;
            o["text"] = text;
            o["color"] = color;
            o["font_size"] = fontSize;
            o["bold"] = bold;
            if (!fontFamily.isEmpty()) o["font_family"] = fontFamily;
            if (std::abs(rotation) > 1e-4) o["rotation"] = rotation;
            break;
        case Kind::Image:
            o["kind"] = "image";
            o["x"] = x; o["y"] = y; o["w"] = w; o["h"] = h;
            if (pdfPageIndex >= 0) o["pdf_page_index"] = pdfPageIndex;
            if (!imageBytes.isEmpty()) o["data_b64"] = QString::fromLatin1(imageBytes.toBase64());
            o["opacity"] = opacity;
            if (std::abs(rotation) > 1e-4) o["rotation"] = rotation;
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
                pt.tilt = pa.size() > 3 ? std::clamp(pa[3].toDouble(0.0), 0.0, 1.0) : 0.0;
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
        it->rotation = obj["rotation"].toDouble(0.0);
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
        it->rotation = obj["rotation"].toDouble(0.0);
    } else if (k == "text") {
        it->kind = Kind::Text;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->text = obj["text"].toString();
        it->color = obj["color"].toString("#F8FAFC");
        it->fontSize = obj["font_size"].toInt(22);
        it->bold = obj["bold"].toBool(false);
        it->fontFamily = obj["font_family"].toString();
        it->rotation = obj["rotation"].toDouble(0.0);
    } else if (k == "image") {
        it->kind = Kind::Image;
        it->x = obj["x"].toDouble();
        it->y = obj["y"].toDouble();
        it->w = obj["w"].toDouble(240.0);
        it->h = obj["h"].toDouble(180.0);
        it->opacity = obj["opacity"].toDouble(1.0);
        it->rotation = obj["rotation"].toDouble(0.0);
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
    QByteArray lazyPdfBytes;
    const QByteArray* pdfBytesPtr = !state.pdfBytes.isEmpty() ? &state.pdfBytes : nullptr;
    if (!pdfBytesPtr && !state.sourcePdfPath.isEmpty()) {
        QFileInfo pdfInfo(state.sourcePdfPath);
        // Embed external PDFs up to 64 MB directly in .slate archive; keep disk link for huge PDFs
        if (pdfInfo.exists() && pdfInfo.size() > 0 && pdfInfo.size() <= 64LL * 1024 * 1024) {
            QFile pf(state.sourcePdfPath);
            if (pf.open(QIODevice::ReadOnly)) {
                lazyPdfBytes = pf.readAll();
                if (!lazyPdfBytes.isEmpty()) pdfBytesPtr = &lazyPdfBytes;
            }
        }
    }
    const bool hasEmbeddedPdf = (pdfBytesPtr != nullptr && !pdfBytesPtr->isEmpty());
    if (hasEmbeddedPdf) {
        // Store PDF binary directly once instead of 30+ base64 page JPEGs
        zipEntries.append({QStringLiteral("assets/source.pdf"), *pdfBytesPtr, false});
    }

    QJsonObject root;
    root["format"] = "slate";
    root["version"] = 4;
    root["bg_color"] = state.bgColor;
    root["bg_pattern"] = state.bgPattern;
    if (!state.patternColor.isEmpty()) root["pattern_color"] = state.patternColor;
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
            if (std::abs(it->rotation) > 1e-4) obj["rotation"] = it->rotation;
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
    out.patternColor = root["pattern_color"].toString();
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

static double srgbToLinear(double c) {
    return (c <= 0.03928) ? (c / 12.92) : std::pow((c + 0.055) / 1.055, 2.4);
}

static double relativeLuminance(const QColor& col) {
    return 0.2126 * srgbToLinear(col.redF()) +
           0.7152 * srgbToLinear(col.greenF()) +
           0.0722 * srgbToLinear(col.blueF());
}

double colorContrastRatio(const QColor& a, const QColor& b) {
    const double l1 = relativeLuminance(a);
    const double l2 = relativeLuminance(b);
    return (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
}

QString adaptColorForExportBg(const QString& colorHex, const QColor& exportBg, bool isHighlighter) {
    if (colorHex.compare("rainbow", Qt::CaseInsensitive) == 0) return colorHex;
    const QColor orig(colorHex);
    if (!orig.isValid() || !exportBg.isValid()) return colorHex;

    const double cr = colorContrastRatio(orig, exportBg);
    const double minCr = isHighlighter ? 1.18 : 3.20;
    if (cr >= minCr) return colorHex;

    const auto withOrigAlpha = [&](QColor c) {
        if (orig.alpha() < 255) {
            c.setAlpha(orig.alpha());
            return c.name(QColor::HexArgb);
        }
        return c.name();
    };

    const bool bgIsLight = relativeLuminance(exportBg) > 0.35;
    if (isHighlighter) {
        return withOrigAlpha(QColor(bgIsLight ? QStringLiteral("#E2E8F0") : QStringLiteral("#94A3B8")));
    }

    float h = 0.0f, s = 0.0f, l = 0.0f, a = 1.0f;
    orig.getHslF(&h, &s, &l, &a);
    if (h < 0.0f || s < 0.18f) {
        return withOrigAlpha(QColor(bgIsLight ? QStringLiteral("#0F172A") : QStringLiteral("#F8FAFC")));
    }

    // Preserve hue cleanly; gently warm pure yellows before darkening so they render rich amber instead of olive
    if (bgIsLight && h >= 0.11f && h <= 0.19f) {
        h = 0.095f;
        s = std::max(s, 0.80f);
    } else if (bgIsLight) {
        s = std::max(s, 0.72f);
    } else {
        s = std::max(s, 0.70f);
    }

    const double targetCr = 4.6;
    if (bgIsLight) {
        double hi = std::max(0.08, static_cast<double>(l));
        double lo = 0.10;
        QColor best = QColor::fromHslF(h, s, static_cast<float>(lo));
        for (int iter = 0; iter < 18; ++iter) {
            const double mid = 0.5 * (lo + hi);
            const QColor cand = QColor::fromHslF(h, s, static_cast<float>(mid));
            if (colorContrastRatio(cand, exportBg) >= targetCr) {
                best = cand;
                lo = mid;
            } else {
                hi = mid;
            }
        }
        return withOrigAlpha(best);
    } else {
        double lo = std::min(0.92, static_cast<double>(l));
        double hi = 0.92;
        QColor best = QColor::fromHslF(h, s, static_cast<float>(hi));
        for (int iter = 0; iter < 18; ++iter) {
            const double mid = 0.5 * (lo + hi);
            const QColor cand = QColor::fromHslF(h, s, static_cast<float>(mid));
            if (colorContrastRatio(cand, exportBg) >= targetCr) {
                best = cand;
                hi = mid;
            } else {
                lo = mid;
            }
        }
        return withOrigAlpha(best);
    }
}

BoardState prepareBoardForExport(const BoardState& src, const SlateExportOptions& opts,
                                 QVector<ColorAdaptPair>* adaptedColorsOut) {
    BoardState out = src;
    out.items.clear();
    out.items.reserve(src.items.size());
    for (const auto& it : src.items) {
        if (it) out.items.append(it->clone());
    }

    const QString effectiveBgHex = opts.bgColorOverride.isEmpty() ? out.bgColor : opts.bgColorOverride;
    const QString effectivePat = !opts.withPattern
                                     ? QStringLiteral("none")
                                     : (!opts.patternOverride.isEmpty() ? opts.patternOverride : out.bgPattern);
    out.bgColor = opts.withBackground ? effectiveBgHex : QStringLiteral("#FFFFFF");
    out.bgPattern = effectivePat;

    const bool bgChanged = !opts.bgColorOverride.isEmpty() &&
                           QColor(opts.bgColorOverride).isValid() &&
                           QColor(opts.bgColorOverride) != QColor(src.bgColor);
    const bool forceWhiteContrast = !opts.withBackground && QColor(src.bgColor).lightness() < 128;
    if (!opts.adaptInkContrast || (!bgChanged && !forceWhiteContrast)) {
        return out;
    }

    const QColor targetBg(bgChanged ? opts.bgColorOverride : QStringLiteral("#FFFFFF"));
    QSet<QString> seenPairs;
    auto mapCol = [&](const QString& colHex, bool isHl) -> QString {
        const QString mapped = adaptColorForExportBg(colHex, targetBg, isHl);
        if (adaptedColorsOut && mapped.compare(colHex, Qt::CaseInsensitive) != 0) {
            const QString sig = colHex.toUpper() + "->" + mapped.toUpper();
            if (!seenPairs.contains(sig)) {
                seenPairs.insert(sig);
                adaptedColorsOut->append({colHex.toUpper(), mapped.toUpper()});
            }
        }
        return mapped;
    };

    for (const auto& it : out.items) {
        if (!it || out.lockedIds.contains(it->id)) continue;
        if (it->kind == BoardItem::Kind::Stroke) {
            const bool isHl = (it->penType == "highlighter");
            it->color = mapCol(it->color, isHl);
        } else if (it->kind == BoardItem::Kind::Shape) {
            it->color = mapCol(it->color, false);
            if (!it->fillColor.isEmpty() && colorContrastRatio(QColor(it->fillColor), targetBg) < 1.18) {
                it->fillColor = mapCol(it->fillColor, false);
            }
        } else if (it->kind == BoardItem::Kind::Text) {
            it->color = mapCol(it->color, false);
        }
    }
    if (!out.patternColor.isEmpty()) {
        const QColor pc(out.patternColor);
        if (pc.isValid() && colorContrastRatio(pc, targetBg) < 1.35) {
            out.patternColor = adaptColorForExportBg(out.patternColor, targetBg, false);
        }
    }
    return out;
}

bool exportSvgFile(const QString& path, const BoardState& stateIn, QString* errOut, const SlateExportOptions& opts) {
    const BoardState state = prepareBoardForExport(stateIn, opts);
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
    if (opts.withBackground) {
        svg += QString("  <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"%5\"/>\n")
                   .arg(bounds.x()).arg(bounds.y()).arg(bounds.width()).arg(bounds.height()).arg(xmlEsc(state.bgColor));
    }

    for (const auto& it : state.items) {
        if (!it) continue;
        const bool hasRot = (it->kind != BoardItem::Kind::Stroke && std::abs(it->rotation) > 1e-4);
        if (hasRot) {
            const QPointF rc = it->rotationCenter();
            svg += QString("  <g transform=\"rotate(%1 %2 %3)\">\n")
                       .arg(it->rotation, 0, 'f', 2).arg(rc.x(), 0, 'f', 2).arg(rc.y(), 0, 'f', 2);
        }
        if (it->kind == BoardItem::Kind::Stroke && it->points.size() >= 2) {
            if (it->penType == "rainbow") {
                for (int i = 1; i < it->points.size(); ++i) {
                    const QColor rc = QColor::fromHsvF(std::fmod(i * 0.028, 1.0), 0.85, 1.0);
                    svg += QString("  <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\" stroke=\"%5\" stroke-width=\"%6\" stroke-opacity=\"%7\" stroke-linecap=\"round\"/>\n")
                               .arg(it->points[i - 1].x).arg(it->points[i - 1].y)
                               .arg(it->points[i].x).arg(it->points[i].y)
                               .arg(rc.name()).arg(it->width).arg(it->opacity);
                }
            } else if (it->style == "solid" && it->hasVariableWidth(true, true)) {
                const QString d = painterPathToSvgD(it->ensureRibbonPath(true, true, true, 1.0)) + " Z";
                svg += QString("  <path d=\"%1\" fill=\"%2\" fill-opacity=\"%3\" fill-rule=\"nonzero\" stroke=\"none\"/>\n")
                           .arg(d, xmlEsc(it->color)).arg(it->opacity);
            } else {
                const QString d = painterPathToSvgD(it->ensureSplinePath(true));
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
        if (hasRot) {
            svg += "  </g>\n";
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
