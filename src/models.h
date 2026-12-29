#pragma once

#include <QByteArray>
#include <QImage>
#include <QJsonObject>
#include <QPainterPath>
#include <QRectF>
#include <QSet>
#include <QString>
#include <QVector>
#include <memory>

namespace slate {

QString newId();

struct StrokePoint {
    double x = 0.0;
    double y = 0.0;
    double pressure = 0.7;
};

struct BoardItem {
    enum class Kind { Stroke, Shape, Note, Text, Image };

    Kind kind = Kind::Stroke;
    QString id = newId();

    // Stroke
    QVector<StrokePoint> points;
    QString color = "#F8FAFC";
    double width = 3.5;
    double opacity = 1.0;
    QString style = "solid";   // solid | dashed | dotted
    QString penType = "pen";   // pen | highlighter | rainbow

    // Shape
    QString shapeType = "rect";  // rect | ellipse | diamond | triangle | line | arrow | coord2d | coord3d
    double x1 = 0.0, y1 = 0.0, x2 = 100.0, y2 = 100.0;
    QString fillColor;

    // Note / Text / Image common geometry
    double x = 0.0, y = 0.0, w = 210.0, h = 190.0;
    QString text;
    QString bgColor = "#FEF08A";
    QString textColor = "#713F12";
    int fontSize = 18;
    bool bold = false;
    QString fontFamily;

    // Image & PDF page link
    QByteArray imageBytes;
    mutable QImage cachedImage;  // decoded once, blitted natively at full speed
    int pdfPageIndex = -1;       // >= 0 when backed by BoardState::pdfBytes / QPdfDocument

    // Geometry & stroke render caches (invalidated on mutation)
    mutable QRectF cachedTightBounds;
    mutable QRectF cachedBounds;
    mutable bool boundsDirty = true;
    mutable QPainterPath cachedSplinePath;
    mutable bool pathDirty = true;
    mutable bool cachedSmooth = true;

    void invalidateGeometry() const;
    QRectF boundingRect() const;
    QRectF tightBounds() const;
    const QPainterPath& ensureSplinePath(bool smooth) const;
    void translate(double dx, double dy);
    const QImage& ensureImage() const;
    std::shared_ptr<BoardItem> clone() const;
    QJsonObject toJson() const;
    static std::shared_ptr<BoardItem> fromJson(const QJsonObject& obj);
};

struct BoardState {
    QVector<std::shared_ptr<BoardItem>> items;
    QString bgColor = "#12141A";
    QString bgPattern = "dots";
    int gridSpacing = 32;
    double gridOpacity = 0.22;
    QString mode = "board";              // board | pdf
    QString layoutMode = "infinite";     // infinite | continuous | fixed
    QString pageSize = "A4";
    QString pageOrientation = "portrait";
    int pageCount = 1;
    bool showPageBorders = true;
    QVector<double> pageOffsets;
    QSet<QString> lockedIds;
    QString sourcePdfPath;
    QByteArray pdfBytes;                 // original embedded PDF for .slate v4 vector zoom & overlay
    double camX = 0.0;
    double camY = 0.0;
    double zoom = 1.0;
};

bool saveSlateFile(const QString& path, const BoardState& state, QString* errOut = nullptr);
bool loadSlateFile(const QString& path, BoardState& out, QString* errOut = nullptr);
bool exportSvgFile(const QString& path, const BoardState& state, QString* errOut = nullptr);

}  // namespace slate
