#pragma once

#include <QColor>
#include <QIcon>
#include <QPainter>
#include <QRectF>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <utility>

namespace slate {

struct ThemePalette {
    bool isDark = true;
    QColor cardBg;
    QColor cardBorder;
    QColor cardHighlight;
    QColor shadowColor;
    QColor text;
    QColor textMuted;
    QColor hoverBg;
    QColor pressBg;
    QColor accent;
    QColor accentHover;
    QColor accentText;
    QColor separator;
    QColor defaultCanvasBg;
    QColor gridColor;
};

struct PageSizeDef {
    QString key;
    QString label;
    double width = 794.0;
    double height = 1123.0;
};

inline constexpr double kPageGap = 44.0;

ThemePalette darkTheme();
ThemePalette lightTheme();
ThemePalette withAccent(const ThemePalette& theme, const QString& accentHex);

const QVector<std::pair<QString, QString>>& accentPresets();
const QVector<QString>& penSwatchesDark();
const QVector<QString>& penSwatchesLight();
const QVector<QString>& highlighterSwatches();
const QVector<std::pair<QString, QString>>& stickyColors();
const QVector<std::pair<QString, QString>>& bgPresetsDark();
const QVector<std::pair<QString, QString>>& bgPresetsLight();
const QVector<std::pair<QString, QString>>& patternColorPresets();
const QVector<std::pair<QString, QString>>& backgroundPatterns();
const QVector<PageSizeDef>& pageSizes();
QSizeF pageDimensions(const QString& sizeKey, const QString& orientation);

void drawFloatingCard(QPainter& p, const QRectF& rect, const ThemePalette& theme, double radius = 16.0);
QIcon makeIcon(const QString& name, const QColor& color, int size = 20);

}  // namespace slate
