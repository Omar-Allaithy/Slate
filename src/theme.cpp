#include "theme.h"

#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <algorithm>
#include <cmath>

namespace slate {

ThemePalette darkTheme() {
    ThemePalette t;
    t.isDark = true;
    t.cardBg = QColor(26, 28, 36, 240);
    t.cardBorder = QColor(255, 255, 255, 28);
    t.cardHighlight = QColor(255, 255, 255, 24);
    t.shadowColor = QColor(0, 0, 0, 95);
    t.text = QColor(241, 245, 249);
    t.textMuted = QColor(148, 163, 184);
    t.hoverBg = QColor(59, 130, 246, 40);
    t.pressBg = QColor(59, 130, 246, 70);
    t.accent = QColor(59, 130, 246);
    t.accentHover = QColor(96, 165, 250);
    t.accentText = QColor(255, 255, 255);
    t.separator = QColor(255, 255, 255, 32);
    t.defaultCanvasBg = QColor(18, 20, 26);
    t.gridColor = QColor(255, 255, 255, 28);
    return t;
}

ThemePalette lightTheme() {
    ThemePalette t;
    t.isDark = false;
    t.cardBg = QColor(255, 255, 255, 246);
    t.cardBorder = QColor(15, 23, 42, 26);
    t.cardHighlight = QColor(255, 255, 255, 230);
    t.shadowColor = QColor(15, 23, 42, 28);
    t.text = QColor(15, 23, 42);
    t.textMuted = QColor(100, 116, 139);
    t.hoverBg = QColor(37, 99, 235, 24);
    t.pressBg = QColor(37, 99, 235, 44);
    t.accent = QColor(37, 99, 235);
    t.accentHover = QColor(59, 130, 246);
    t.accentText = QColor(255, 255, 255);
    t.separator = QColor(15, 23, 42, 28);
    t.defaultCanvasBg = QColor(248, 250, 252);
    t.gridColor = QColor(15, 23, 42, 28);
    return t;
}

ThemePalette withAccent(const ThemePalette& theme, const QString& accentHex) {
    QColor col(accentHex);
    if (!col.isValid()) return theme;
    ThemePalette out = theme;
    out.accent = col;
    out.accentHover = theme.isDark ? col.lighter(115) : col.darker(110);
    QColor hb = col;
    hb.setAlpha(theme.isDark ? 44 : 26);
    QColor pb = col;
    pb.setAlpha(theme.isDark ? 74 : 46);
    out.hoverBg = hb;
    out.pressBg = pb;
    return out;
}

const QVector<std::pair<QString, QString>>& accentPresets() {
    static const QVector<std::pair<QString, QString>> v = {
        {"Ocean", "#3B82F6"},
        {"Emerald", "#10B981"},
        {"Amber", "#F59E0B"},
        {"Rose", "#F43F5E"},
        {"Cyan", "#06B6D4"},
        {"Graphite", "#64748B"},
    };
    return v;
}

const QVector<QString>& penSwatchesDark() {
    static const QVector<QString> v = {
        "#F8FAFC", "#F43F5E", "#FB923C", "#FACC15", "#4ADE80", "#38BDF8", "#A78BFA", "#F472B6"
    };
    return v;
}

const QVector<QString>& penSwatchesLight() {
    static const QVector<QString> v = {
        "#0F172A", "#E11D48", "#EA580C", "#CA8A04", "#16A34A", "#0284C7", "#7C3AED", "#DB2777"
    };
    return v;
}

const QVector<QString>& highlighterSwatches() {
    static const QVector<QString> v = {
        "#FDE047", "#86EFAC", "#7DD3FC", "#F9A8D4", "#FDBA74", "#C4B5FD"
    };
    return v;
}

const QVector<std::pair<QString, QString>>& stickyColors() {
    static const QVector<std::pair<QString, QString>> v = {
        {"#FEF08A", "#713F12"},
        {"#BBF7D0", "#14532D"},
        {"#BAE6FD", "#0C4A6E"},
        {"#FBCFE8", "#831843"},
        {"#DDD6FE", "#4C1D95"},
        {"#FED7AA", "#7C2D12"},
    };
    return v;
}

const QVector<std::pair<QString, QString>>& bgPresetsDark() {
    static const QVector<std::pair<QString, QString>> v = {
        {"Obsidian", "#12141A"},
        {"Charcoal", "#1E2028"},
        {"Midnight", "#0F172A"},
        {"Deep Slate", "#1A2234"},
        {"Forest", "#111D18"},
        {"OLED", "#000000"},
    };
    return v;
}

const QVector<std::pair<QString, QString>>& bgPresetsLight() {
    static const QVector<std::pair<QString, QString>> v = {
        {"White", "#FFFFFF"},
        {"Paper", "#F8F7F4"},
        {"Slate", "#F1F5F9"},
        {"Mint", "#ECFDF5"},
        {"Sky", "#F0F9FF"},
        {"Cream", "#FEFCE8"},
    };
    return v;
}

const QVector<std::pair<QString, QString>>& backgroundPatterns() {
    static const QVector<std::pair<QString, QString>> v = {
        {"none", "Plain"},
        {"dots", "Dots"},
        {"grid", "Graph"},
        {"wide_grid", "Wide"},
        {"ruled", "Ruled"},
        {"isometric", "Isometric"},
        {"hybrid", "Blueprint"},
    };
    return v;
}

const QVector<PageSizeDef>& pageSizes() {
    static const QVector<PageSizeDef> v = {
        {"A4", "A4", 794.0, 1123.0},
        {"A3", "A3", 1123.0, 1587.0},
        {"A5", "A5", 559.0, 794.0},
        {"Letter", "US Letter", 816.0, 1056.0},
        {"Legal", "US Legal", 816.0, 1344.0},
        {"16:9", "16:9 Slide", 1280.0, 720.0},
        {"4:3", "4:3 Slide", 1024.0, 768.0},
    };
    return v;
}

QSizeF pageDimensions(const QString& sizeKey, const QString& orientation) {
    double w = 794.0, h = 1123.0;
    for (const auto& def : pageSizes()) {
        if (def.key == sizeKey) {
            w = def.width;
            h = def.height;
            break;
        }
    }
    if (orientation == "landscape") {
        return QSizeF(std::max(w, h), std::min(w, h));
    }
    return QSizeF(std::min(w, h), std::max(w, h));
}

void drawFloatingCard(QPainter& p, const QRectF& rect, const ThemePalette& theme, double radius) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);

    for (int i = 0; i < 3; ++i) {
        const double inset = i * 0.9 + 0.5;
        QColor s = theme.shadowColor;
        s.setAlpha(static_cast<int>(theme.shadowColor.alpha() * (0.28 + i * 0.25)));
        p.setPen(QPen(s, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect.adjusted(inset, inset, -inset, -inset), radius - i * 0.4, radius - i * 0.4);
    }

    const QRectF cardRect = rect.adjusted(2.5, 2.5, -2.5, -2.5);
    const double innerR = std::max(4.0, radius - 2.0);

    p.setPen(Qt::NoPen);
    p.setBrush(theme.cardBg);
    p.drawRoundedRect(cardRect, innerR, innerR);

    QPainterPath clip;
    clip.addRoundedRect(cardRect, innerR, innerR);
    p.setClipPath(clip);
    p.setPen(QPen(theme.cardHighlight, 1.0));
    p.drawLine(QPointF(cardRect.left() + innerR, cardRect.top() + 0.7),
               QPointF(cardRect.right() - innerR, cardRect.top() + 0.7));
    p.setClipping(false);

    p.setPen(QPen(theme.cardBorder, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(cardRect, innerR, innerR);
    p.restore();
}

QIcon makeIcon(const QString& name, const QColor& color, int size) {
    constexpr int dpr = 2;
    QPixmap pm(size * dpr, size * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.scale(size / 24.0, size / 24.0);

    QPen pen(color, 1.9, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    if (name == "select") {
        QPolygonF poly = {QPointF(6, 4), QPointF(6, 19), QPointF(10.2, 15.2), QPointF(13.2, 20),
                          QPointF(15.2, 18.8), QPointF(12.2, 14), QPointF(17.5, 13.5)};
        p.drawPolygon(poly);
    } else if (name == "pan") {
        p.drawRoundedRect(QRectF(6, 10.5, 12, 9.5), 4.2, 4.2);
        p.drawLine(QPointF(8.5, 11), QPointF(8.5, 5.5));
        p.drawLine(QPointF(11.3, 10.5), QPointF(11.3, 4.2));
        p.drawLine(QPointF(14.1, 10.5), QPointF(14.1, 4.8));
        p.drawLine(QPointF(16.9, 11), QPointF(16.9, 6.8));
    } else if (name == "pen") {
        QPolygonF poly = {QPointF(4, 20), QPointF(8.2, 19.2), QPointF(19.2, 8.2), QPointF(15.8, 4.8), QPointF(4.8, 15.8)};
        p.drawPolygon(poly);
        p.drawLine(QPointF(13.8, 6.8), QPointF(17.2, 10.2));
    } else if (name == "highlighter") {
        QPen hp(QColor("#FACC15"), 3.8, Qt::SolidLine, Qt::FlatCap);
        p.setPen(hp);
        p.drawLine(QPointF(4.5, 19.5), QPointF(18.5, 19.5));
        p.setPen(pen);
        QPolygonF poly = {QPointF(7.5, 16), QPointF(15.5, 5.5), QPointF(19, 8.2), QPointF(11.2, 18.2), QPointF(7.5, 16)};
        p.drawPolygon(poly);
    } else if (name == "rainbow") {
        const QStringList cols = {"#F43F5E", "#FACC15", "#4ADE80", "#38BDF8"};
        for (int i = 0; i < cols.size(); ++i) {
            p.setPen(QPen(QColor(cols[i]), 2.0, Qt::SolidLine, Qt::RoundCap));
            const double off = i * 2.1;
            p.drawArc(QRectF(3 + off, 7 + off, 18 - 2 * off, 18 - 2 * off), 0, 180 * 16);
        }
    } else if (name == "laser") {
        p.setPen(QPen(QColor("#F43F5E"), 2.1, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(5, 19), QPointF(14.5, 9.5));
        p.setBrush(QColor("#F43F5E"));
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(16.2, 7.8), 3.1, 3.1);
        QColor halo(244, 63, 94, 70);
        p.setBrush(halo);
        p.drawEllipse(QPointF(16.2, 7.8), 5.6, 5.6);
    } else if (name == "eraser") {
        QPainterPath path;
        path.moveTo(4.5, 15.8);
        path.lineTo(14.2, 6.1);
        path.quadTo(15.7, 4.6, 17.2, 6.1);
        path.lineTo(20.1, 9.0);
        path.quadTo(21.6, 10.5, 20.1, 12.0);
        path.lineTo(12.8, 19.3);
        path.lineTo(7.8, 19.3);
        path.closeSubpath();
        p.drawPath(path);
        p.drawLine(QPointF(10.5, 10.2), QPointF(15.6, 15.3));
        p.drawLine(QPointF(4.2, 19.3), QPointF(19.5, 19.3));
    } else if (name == "rect") {
        p.drawRect(QRectF(4, 6, 16, 12));
    } else if (name == "coord2d") {
        p.drawLine(QPointF(3.5, 12), QPointF(20.5, 12));
        p.drawLine(QPointF(12, 3.5), QPointF(12, 20.5));
        p.drawLine(QPointF(18, 9.8), QPointF(20.5, 12));
        p.drawLine(QPointF(18, 14.2), QPointF(20.5, 12));
        p.drawLine(QPointF(6, 9.8), QPointF(3.5, 12));
        p.drawLine(QPointF(6, 14.2), QPointF(3.5, 12));
        p.drawLine(QPointF(9.8, 6), QPointF(12, 3.5));
        p.drawLine(QPointF(14.2, 6), QPointF(12, 3.5));
        p.drawLine(QPointF(9.8, 18), QPointF(12, 20.5));
        p.drawLine(QPointF(14.2, 18), QPointF(12, 20.5));
    } else if (name == "coord3d") {
        p.drawLine(QPointF(3.5, 12), QPointF(20.5, 12));
        p.drawLine(QPointF(12, 3.5), QPointF(12, 20.5));
        p.drawLine(QPointF(5.5, 18.5), QPointF(18.5, 5.5));
        p.drawLine(QPointF(18, 10), QPointF(20.5, 12));
        p.drawLine(QPointF(18, 14), QPointF(20.5, 12));
        p.drawLine(QPointF(10, 6), QPointF(12, 3.5));
        p.drawLine(QPointF(14, 6), QPointF(12, 3.5));
        p.drawLine(QPointF(5.5, 15.8), QPointF(5.5, 18.5));
        p.drawLine(QPointF(8.2, 18.5), QPointF(5.5, 18.5));
    } else if (name == "ellipse") {
        p.drawEllipse(QRectF(3.5, 5.5, 17, 13));
    } else if (name == "diamond") {
        QPolygonF poly = {QPointF(12, 3.8), QPointF(20.2, 12), QPointF(12, 20.2), QPointF(3.8, 12)};
        p.drawPolygon(poly);
    } else if (name == "triangle") {
        QPolygonF poly = {QPointF(12, 4.5), QPointF(20.5, 19), QPointF(3.5, 19)};
        p.drawPolygon(poly);
    } else if (name == "line") {
        p.drawLine(QPointF(4.5, 19.5), QPointF(19.5, 4.5));
    } else if (name == "arrow") {
        p.drawLine(QPointF(4.5, 19.5), QPointF(19.5, 4.5));
        p.drawLine(QPointF(12.5, 4.5), QPointF(19.5, 4.5));
        p.drawLine(QPointF(19.5, 4.5), QPointF(19.5, 11.5));
    } else if (name == "note") {
        p.drawRoundedRect(QRectF(4.5, 4.5, 15, 15), 2.2, 2.2);
        p.drawLine(QPointF(8, 10), QPointF(16, 10));
        p.drawLine(QPointF(8, 14), QPointF(13.5, 14));
    } else if (name == "text") {
        p.setPen(QPen(color, 2.4, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(5.5, 5.5), QPointF(18.5, 5.5));
        p.drawLine(QPointF(12, 5.5), QPointF(12, 19));
        p.drawLine(QPointF(9, 19), QPointF(15, 19));
    } else if (name == "image") {
        p.drawRoundedRect(QRectF(3.8, 5, 16.4, 14), 2.2, 2.2);
        p.drawEllipse(QPointF(8.5, 9.6), 1.5, 1.5);
        p.drawLine(QPointF(4.5, 17), QPointF(10, 12));
        p.drawLine(QPointF(10, 12), QPointF(13.5, 15));
        p.drawLine(QPointF(13.5, 15), QPointF(19.5, 10.5));
    } else if (name == "undo") {
        p.drawArc(QRectF(5.5, 9, 13.5, 11), 0, 165 * 16);
        p.drawLine(QPointF(5.5, 10), QPointF(5.5, 14.5));
        p.drawLine(QPointF(5.5, 14.5), QPointF(10, 14.5));
    } else if (name == "redo") {
        p.drawArc(QRectF(5, 9, 13.5, 11), 15 * 16, 165 * 16);
        p.drawLine(QPointF(18.5, 10), QPointF(18.5, 14.5));
        p.drawLine(QPointF(18.5, 14.5), QPointF(14, 14.5));
    } else if (name == "menu") {
        p.drawLine(QPointF(4.5, 6.5), QPointF(19.5, 6.5));
        p.drawLine(QPointF(4.5, 12), QPointF(19.5, 12));
        p.drawLine(QPointF(4.5, 17.5), QPointF(19.5, 17.5));
    } else if (name == "grid") {
        p.drawRoundedRect(QRectF(4, 4, 16, 16), 2.5, 2.5);
        p.drawLine(QPointF(4, 12), QPointF(20, 12));
        p.drawLine(QPointF(12, 4), QPointF(12, 20));
    } else if (name == "sun") {
        p.drawEllipse(QPointF(12, 12), 4.2, 4.2);
        for (int i = 0; i < 8; ++i) {
            const double a = i * 3.141592653589793 / 4.0;
            p.drawLine(QPointF(12 + 6.8 * std::cos(a), 12 + 6.8 * std::sin(a)),
                       QPointF(12 + 9.2 * std::cos(a), 12 + 9.2 * std::sin(a)));
        }
    } else if (name == "moon") {
        QPainterPath path;
        path.addEllipse(QPointF(12, 12), 7.5, 7.5);
        QPainterPath cut;
        cut.addEllipse(QPointF(15.2, 9.2), 6.2, 6.2);
        p.setBrush(color);
        p.setPen(Qt::NoPen);
        p.drawPath(path.subtracted(cut));
    } else if (name == "zen") {
        p.drawLine(QPointF(4.5, 8.5), QPointF(4.5, 4.5));
        p.drawLine(QPointF(4.5, 4.5), QPointF(8.5, 4.5));
        p.drawLine(QPointF(15.5, 4.5), QPointF(19.5, 4.5));
        p.drawLine(QPointF(19.5, 4.5), QPointF(19.5, 8.5));
        p.drawLine(QPointF(4.5, 15.5), QPointF(4.5, 19.5));
        p.drawLine(QPointF(4.5, 19.5), QPointF(8.5, 19.5));
        p.drawLine(QPointF(15.5, 19.5), QPointF(19.5, 19.5));
        p.drawLine(QPointF(19.5, 19.5), QPointF(19.5, 15.5));
        p.drawEllipse(QPointF(12, 12), 2.3, 2.3);
    } else if (name == "fullscreen") {
        p.drawLine(QPointF(4, 9), QPointF(4, 4));
        p.drawLine(QPointF(4, 4), QPointF(9, 4));
        p.drawLine(QPointF(15, 4), QPointF(20, 4));
        p.drawLine(QPointF(20, 4), QPointF(20, 9));
        p.drawLine(QPointF(4, 15), QPointF(4, 20));
        p.drawLine(QPointF(4, 20), QPointF(9, 20));
        p.drawLine(QPointF(15, 20), QPointF(20, 20));
        p.drawLine(QPointF(20, 20), QPointF(20, 15));
    } else if (name == "plus") {
        p.drawLine(QPointF(12, 5.5), QPointF(12, 18.5));
        p.drawLine(QPointF(5.5, 12), QPointF(18.5, 12));
    } else if (name == "minus") {
        p.drawLine(QPointF(5.5, 12), QPointF(18.5, 12));
    } else if (name == "chevron_left") {
        p.drawLine(QPointF(15, 6), QPointF(9, 12));
        p.drawLine(QPointF(9, 12), QPointF(15, 18));
    } else if (name == "chevron_right") {
        p.drawLine(QPointF(9, 6), QPointF(15, 12));
        p.drawLine(QPointF(15, 12), QPointF(9, 18));
    } else if (name == "trash") {
        p.drawLine(QPointF(5, 7), QPointF(19, 7));
        p.drawLine(QPointF(9.5, 7), QPointF(9.5, 4.5));
        p.drawLine(QPointF(9.5, 4.5), QPointF(14.5, 4.5));
        p.drawLine(QPointF(14.5, 4.5), QPointF(14.5, 7));
        p.drawRoundedRect(QRectF(7, 7, 10, 12.5), 1.5, 1.5);
    } else if (name == "front") {
        p.drawRoundedRect(QRectF(4.5, 8.5, 10.5, 10.5), 1.8, 1.8);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(9, 4.5, 10.5, 10.5), 1.8, 1.8);
    } else if (name == "back") {
        p.drawRoundedRect(QRectF(9, 4.5, 10.5, 10.5), 1.8, 1.8);
        p.drawRoundedRect(QRectF(4.5, 8.5, 10.5, 10.5), 1.8, 1.8);
    } else if (name == "settings") {
        p.drawEllipse(QPointF(12, 12), 3.2, 3.2);
        p.drawEllipse(QPointF(12, 12), 7.2, 7.2);
    } else if (name == "export") {
        p.drawLine(QPointF(12, 4), QPointF(12, 15));
        p.drawLine(QPointF(8, 8), QPointF(12, 4));
        p.drawLine(QPointF(12, 4), QPointF(16, 8));
        p.drawLine(QPointF(5, 14), QPointF(5, 19));
        p.drawLine(QPointF(5, 19), QPointF(19, 19));
        p.drawLine(QPointF(19, 19), QPointF(19, 14));
    }

    p.end();
    return QIcon(pm);
}

}  // namespace slate
