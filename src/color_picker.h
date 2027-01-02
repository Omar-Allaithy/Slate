#pragma once

#include "theme.h"
#include <QColor>
#include <QDialog>

class QLineEdit;
class QWidget;

namespace slate {

class SlateColorPickerDialog : public QDialog {
    Q_OBJECT

public:
    explicit SlateColorPickerDialog(const QColor& initial, const ThemePalette& theme,
                                    const QString& title = QStringLiteral("Pick Color"),
                                    bool allowAlpha = false, QWidget* parent = nullptr);

    QColor selectedColor() const { return current_; }

    static QColor getColor(const QColor& initial, const ThemePalette& theme, QWidget* parent = nullptr,
                           const QString& title = QStringLiteral("Pick Color"), bool allowAlpha = false);

private:
    void setFromHsv(double h, double s, double v, int alpha);
    void setFromColor(const QColor& c, bool updateHexText = true);
    void syncUi();

    ThemePalette theme_;
    bool allowAlpha_ = false;
    double h_ = 0.0;   // 0..359.999
    double s_ = 1.0;   // 0..1
    double v_ = 1.0;   // 0..1
    int alpha_ = 255;  // 0..255
    QColor initial_;
    QColor current_;

    QWidget* svArea_ = nullptr;
    QWidget* hueBar_ = nullptr;
    QWidget* alphaBar_ = nullptr;
    QWidget* previewOld_ = nullptr;
    QWidget* previewNew_ = nullptr;
    QLineEdit* hexEdit_ = nullptr;
    bool syncingText_ = false;
};

}  // namespace slate
