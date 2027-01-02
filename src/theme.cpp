#include "theme.h"

#include <QFile>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPolygonF>
#include <QSvgRenderer>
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

const QVector<std::pair<QString, QString>>& patternColorPresets() {
    static const QVector<std::pair<QString, QString>> v = {
        {"Slate", "#64748B"},
        {"Sky", "#38BDF8"},
        {"Teal", "#14B8A6"},
        {"Amber", "#F59E0B"},
        {"Rose", "#F43F5E"},
        {"Ink Dark", "#1E293B"},
        {"Ink Light", "#E2E8F0"},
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
        {"margin_ruled", "Margin"},
        {"cornell", "Cornell"},
        {"isometric", "Isometric"},
        {"hybrid", "Blueprint"},
    };
    return v;
}

const QVector<PageSizeDef>& pageSizes() {
    static const QVector<PageSizeDef> v = {
        {"A5", "A5", 559.0, 794.0},
        {"A4", "A4", 794.0, 1123.0},
        {"A3", "A3", 1123.0, 1587.0},
        {"B5", "B5", 665.0, 945.0},
        {"Letter", "US Letter", 816.0, 1056.0},
        {"Legal", "US Legal", 816.0, 1344.0},
        {"Tabloid", "Tabloid", 1056.0, 1632.0},
        {"16:9", "16:9 Slide", 1280.0, 720.0},
        {"4:3", "4:3 Slide", 1024.0, 768.0},
        {"Square", "1:1 Square", 1000.0, 1000.0},
    };
    return v;
}

QSizeF pageDimensions(const QString& sizeKey, const QString& orientation) {
    if (sizeKey.startsWith("Custom:")) {
        const QStringList parts = sizeKey.mid(7).split('x');
        if (parts.size() == 2) {
            const double cw = std::clamp(parts[0].toDouble(), 200.0, 4000.0);
            const double ch = std::clamp(parts[1].toDouble(), 200.0, 4000.0);
            return QSizeF(cw, ch);
        }
    }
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

    QFile f(QStringLiteral(":/icons/ui/%1.svg").arg(name));
    if (f.open(QIODevice::ReadOnly)) {
        QByteArray svg = f.readAll();
        svg.replace("currentColor", color.name(QColor::HexRgb).toUtf8());
        QSvgRenderer renderer(svg);
        if (renderer.isValid()) {
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            renderer.render(&p, QRectF(0, 0, size, size));
            p.end();
        }
    }
    return QIcon(pm);
}

}  // namespace slate
