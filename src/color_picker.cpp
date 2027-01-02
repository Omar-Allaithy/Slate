#include "color_picker.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <functional>

namespace slate {

namespace {

class SvPlaneWidget : public QWidget {
public:
    explicit SvPlaneWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedSize(276, 176);
        setCursor(Qt::CrossCursor);
    }
    void setHsv(double h, double s, double v) {
        h_ = h; s_ = s; v_ = v;
        update();
    }
    std::function<void(double, double)> onPick;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        QImage img(width(), height(), QImage::Format_RGB32);
        const QColor pure = QColor::fromHsvF(std::clamp(h_ / 360.0, 0.0, 0.9999), 1.0, 1.0);
        const double pr = pure.redF(), pg = pure.greenF(), pb = pure.blueF();
        for (int y = 0; y < height(); ++y) {
            const double val = 1.0 - static_cast<double>(y) / std::max(1, height() - 1);
            QRgb* row = reinterpret_cast<QRgb*>(img.scanLine(y));
            for (int x = 0; x < width(); ++x) {
                const double sat = static_cast<double>(x) / std::max(1, width() - 1);
                const double rr = ((1.0 - sat) + sat * pr) * val;
                const double gg = ((1.0 - sat) + sat * pg) * val;
                const double bb = ((1.0 - sat) + sat * pb) * val;
                row[x] = qRgb(qRound(rr * 255.0), qRound(gg * 255.0), qRound(bb * 255.0));
            }
        }
        QPainterPath clip;
        clip.addRoundedRect(r, 9, 9);
        p.setClipPath(clip);
        p.drawImage(0, 0, img);
        p.setClipping(false);

        p.setPen(QPen(QColor(255, 255, 255, 45), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 9, 9);

        const double cx = s_ * (width() - 1);
        const double cy = (1.0 - v_) * (height() - 1);
        p.setPen(QPen(QColor(0, 0, 0, 160), 2.5));
        p.drawEllipse(QPointF(cx, cy), 6.5, 6.5);
        p.setPen(QPen(Qt::white, 1.8));
        p.drawEllipse(QPointF(cx, cy), 6.5, 6.5);
    }

    void mousePressEvent(QMouseEvent* e) override { pickAt(e->position()); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons().testFlag(Qt::LeftButton)) pickAt(e->position());
    }

private:
    void pickAt(const QPointF& pos) {
        const double s = std::clamp(pos.x() / std::max(1, width() - 1), 0.0, 1.0);
        const double v = std::clamp(1.0 - pos.y() / std::max(1, height() - 1), 0.0, 1.0);
        if (onPick) onPick(s, v);
    }

    double h_ = 0.0, s_ = 1.0, v_ = 1.0;
};

class HueBarWidget : public QWidget {
public:
    explicit HueBarWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedSize(22, 176);
        setCursor(Qt::PointingHandCursor);
    }
    void setHue(double h) { h_ = h; update(); }
    std::function<void(double)> onPick;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QLinearGradient grad(0, 0, 0, height());
        for (int i = 0; i <= 6; ++i) {
            grad.setColorAt(i / 6.0, QColor::fromHsvF(std::min(0.999, i / 6.0), 1.0, 1.0));
        }
        QPainterPath clip;
        clip.addRoundedRect(r, 7, 7);
        p.setClipPath(clip);
        p.fillRect(r, grad);
        p.setClipping(false);

        p.setPen(QPen(QColor(255, 255, 255, 50), 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 7, 7);

        const double y = std::clamp((h_ / 360.0) * (height() - 1), 3.0, height() - 4.0);
        p.setPen(QPen(QColor(0, 0, 0, 160), 2.2));
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(2.0, y - 3.0, width() - 4.0, 6.0), 3.0, 3.0);
    }

    void mousePressEvent(QMouseEvent* e) override { pickAt(e->position().y()); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons().testFlag(Qt::LeftButton)) pickAt(e->position().y());
    }

private:
    void pickAt(double y) {
        const double h = std::clamp(y / std::max(1, height() - 1), 0.0, 0.999) * 360.0;
        if (onPick) onPick(h);
    }
    double h_ = 0.0;
};

class AlphaBarWidget : public QWidget {
public:
    explicit AlphaBarWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedHeight(20);
        setCursor(Qt::PointingHandCursor);
    }
    void setColorAlpha(const QColor& c) { color_ = c; update(); }
    std::function<void(int)> onPick;

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(r, 6, 6);
        p.setClipPath(clip);
        for (int y = 0; y < height(); y += 6) {
            for (int x = 0; x < width(); x += 6) {
                p.fillRect(x, y, 6, 6, (((x / 6) + (y / 6)) % 2) ? QColor("#CBD5E1") : QColor("#F8FAFC"));
            }
        }
        QColor left = color_; left.setAlpha(0);
        QColor right = color_; right.setAlpha(255);
        QLinearGradient grad(0, 0, width(), 0);
        grad.setColorAt(0.0, left);
        grad.setColorAt(1.0, right);
        p.fillRect(r, grad);
        p.setClipping(false);
        p.setPen(QPen(QColor(148, 163, 184, 120), 1.0));
        p.drawRoundedRect(r, 6, 6);

        const double x = std::clamp((color_.alpha() / 255.0) * (width() - 6.0) + 3.0, 3.0, width() - 4.0);
        p.setPen(QPen(QColor(15, 23, 42, 180), 1.6));
        p.setBrush(Qt::white);
        p.drawRoundedRect(QRectF(x - 3.5, 2.0, 7.0, height() - 4.0), 3.0, 3.0);
    }

    void mousePressEvent(QMouseEvent* e) override { pickAt(e->position().x()); }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (e->buttons().testFlag(Qt::LeftButton)) pickAt(e->position().x());
    }

private:
    void pickAt(double x) {
        const int a = qRound(std::clamp(x / std::max(1, width() - 1), 0.0, 1.0) * 255.0);
        if (onPick) onPick(a);
    }
    QColor color_ = Qt::blue;
};

}  // namespace

SlateColorPickerDialog::SlateColorPickerDialog(const QColor& initial, const ThemePalette& theme,
                                               const QString& title, bool allowAlpha, QWidget* parent)
    : QDialog(parent), theme_(theme), allowAlpha_(allowAlpha),
      initial_(initial.isValid() ? initial : QColor("#3B82F6")) {
    setObjectName("slateColorPickerDialog");
    setWindowTitle(title.isEmpty() ? QStringLiteral("Pick Color") : title);
    setModal(true);
    setFixedWidth(342);

    const QString bg = theme_.isDark ? "#181B24" : "#FFFFFF";
    const QString card = theme_.isDark ? "#222634" : "#F8FAFC";
    const QString bd = theme_.isDark ? "#34394B" : "#CBD5E1";
    const QString fg = theme_.text.name();
    const QString muted = theme_.textMuted.name();
    const QString acc = theme_.accent.name();

    setStyleSheet(QString(
        "QDialog { background: %1; color: %2; }"
        "QLabel { color: %2; background: transparent; font-size: 12px; }"
        "QLineEdit { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 6px 9px; font-family: monospace; font-size: 12px; font-weight: 600; }"
        "QLineEdit:focus { border-color: %5; }"
        "QPushButton { background: %3; color: %2; border: 1px solid %4; border-radius: 8px; padding: 7px 14px; font-size: 12px; font-weight: 600; }"
        "QPushButton:hover { border-color: %5; }"
    ).arg(bg, fg, card, bd, acc));

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(12);

    auto* hdrRow = new QHBoxLayout();
    auto* hdrLbl = new QLabel(windowTitle(), this);
    hdrLbl->setStyleSheet("font-size: 15px; font-weight: 700;");
    hdrRow->addWidget(hdrLbl);
    hdrRow->addStretch();

    auto* previewWrap = new QHBoxLayout();
    previewWrap->setSpacing(0);
    previewOld_ = new QWidget(this);
    previewOld_->setFixedSize(26, 22);
    previewNew_ = new QWidget(this);
    previewNew_->setFixedSize(26, 22);
    previewWrap->addWidget(previewOld_);
    previewWrap->addWidget(previewNew_);
    hdrRow->addLayout(previewWrap);
    root->addLayout(hdrRow);

    auto* pickerRow = new QHBoxLayout();
    pickerRow->setSpacing(10);
    auto* sv = new SvPlaneWidget(this);
    auto* hue = new HueBarWidget(this);
    svArea_ = sv;
    hueBar_ = hue;
    sv->onPick = [this](double s, double v) { setFromHsv(h_, s, v, alpha_); };
    hue->onPick = [this](double h) { setFromHsv(h, s_, v_, alpha_); };
    pickerRow->addWidget(sv);
    pickerRow->addWidget(hue);
    root->addLayout(pickerRow);

    if (allowAlpha_) {
        auto* alphaRow = new QHBoxLayout();
        alphaRow->setSpacing(8);
        auto* alLbl = new QLabel("Opacity", this);
        alLbl->setStyleSheet(QString("color: %1; font-weight: 600;").arg(muted));
        auto* ab = new AlphaBarWidget(this);
        alphaBar_ = ab;
        ab->onPick = [this](int a) { setFromHsv(h_, s_, v_, a); };
        alphaRow->addWidget(alLbl);
        alphaRow->addWidget(ab, 1);
        root->addLayout(alphaRow);
    }

    auto* hexRow = new QHBoxLayout();
    hexRow->setSpacing(8);
    auto* hexLbl = new QLabel("Hex", this);
    hexLbl->setStyleSheet(QString("color: %1; font-weight: 600;").arg(muted));
    hexEdit_ = new QLineEdit(this);
    hexEdit_->setObjectName("colorPickerHexInput");
    hexEdit_->setPlaceholderText(allowAlpha_ ? "#AARRGGBB" : "#RRGGBB");
    connect(hexEdit_, &QLineEdit::textEdited, this, [this](const QString& txt) {
        if (syncingText_) return;
        QString norm = txt.trimmed();
        if (!norm.startsWith('#')) norm.prepend('#');
        const QColor parsed(norm);
        if (parsed.isValid()) {
            setFromColor(parsed, false);
        }
    });
    hexRow->addWidget(hexLbl);
    hexRow->addWidget(hexEdit_, 1);
    root->addLayout(hexRow);

    auto* swGrid = new QGridLayout();
    swGrid->setSpacing(6);
    const QStringList quickSwatches = {
        "#0F172A", "#475569", "#94A3B8", "#F8FAFC", "#F43F5E", "#FB923C",
        "#FACC15", "#22C55E", "#14B8A6", "#38BDF8", "#3B82F6", "#A855F7"
    };
    const QString ringOff = theme_.isDark ? "rgba(255,255,255,70)" : "rgba(15,23,42,60)";
    for (int i = 0; i < quickSwatches.size(); ++i) {
        auto* sb = new QToolButton(this);
        sb->setFixedSize(21, 21);
        sb->setCursor(Qt::PointingHandCursor);
        sb->setStyleSheet(QString("QToolButton { background: %1; border-radius: 6px; border: 1px solid %2; padding: 0; }")
                              .arg(quickSwatches[i], ringOff));
        connect(sb, &QToolButton::clicked, this, [this, hex = quickSwatches[i]]() {
            QColor c(hex);
            c.setAlpha(allowAlpha_ ? alpha_ : 255);
            setFromColor(c, true);
        });
        swGrid->addWidget(sb, 0, i);
    }
    root->addLayout(swGrid);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", this);
    auto* okBtn = new QPushButton("Select Color", this);
    okBtn->setObjectName("colorPickerOkBtn");
    okBtn->setStyleSheet(QString("QPushButton { background: %1; color: #FFFFFF; border: none; border-radius: 8px; padding: 7px 16px; font-weight: 600; }")
                             .arg(acc));
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, this, &QDialog::accept);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    root->addLayout(btnRow);

    setFromColor(initial_, true);
}

void SlateColorPickerDialog::setFromHsv(double h, double s, double v, int alpha) {
    h_ = std::clamp(h, 0.0, 359.999);
    s_ = std::clamp(s, 0.0, 1.0);
    v_ = std::clamp(v, 0.0, 1.0);
    alpha_ = allowAlpha_ ? std::clamp(alpha, 0, 255) : 255;
    current_ = QColor::fromHsvF(h_ / 360.0, s_, v_, alpha_ / 255.0);
    syncUi();
}

void SlateColorPickerDialog::setFromColor(const QColor& c, bool updateHexText) {
    if (!c.isValid()) return;
    current_ = c;
    if (!allowAlpha_) current_.setAlpha(255);
    double h = current_.hsvHueF();
    double s = current_.hsvSaturationF();
    double v = current_.valueF();
    if (h >= 0.0) h_ = h * 360.0;
    s_ = std::clamp(s, 0.0, 1.0);
    v_ = std::clamp(v, 0.0, 1.0);
    alpha_ = current_.alpha();
    syncUi();
    if (!updateHexText && hexEdit_) {
        // Keep user typing intact
    }
}

void SlateColorPickerDialog::syncUi() {
    if (auto* sv = static_cast<SvPlaneWidget*>(svArea_)) sv->setHsv(h_, s_, v_);
    if (auto* hb = static_cast<HueBarWidget*>(hueBar_)) hb->setHue(h_);
    if (auto* ab = static_cast<AlphaBarWidget*>(alphaBar_)) ab->setColorAlpha(current_);

    const QString bd = theme_.isDark ? "rgba(255,255,255,90)" : "rgba(15,23,42,70)";
    if (previewOld_) {
        previewOld_->setStyleSheet(QString("background: %1; border-top-left-radius: 6px; border-bottom-left-radius: 6px; border: 1px solid %2;")
                                       .arg(initial_.name(QColor::HexArgb), bd));
    }
    if (previewNew_) {
        previewNew_->setStyleSheet(QString("background: %1; border-top-right-radius: 6px; border-bottom-right-radius: 6px; border: 1px solid %2; border-left: none;")
                                       .arg(current_.name(QColor::HexArgb), bd));
    }
    if (hexEdit_ && !hexEdit_->hasFocus()) {
        syncingText_ = true;
        hexEdit_->setText((allowAlpha_ && alpha_ < 255)
                              ? current_.name(QColor::HexArgb).toUpper()
                              : current_.name(QColor::HexRgb).toUpper());
        syncingText_ = false;
    } else if (hexEdit_) {
        const QString curText = hexEdit_->text().trimmed();
        const QColor curParsed(curText.startsWith('#') ? curText : ('#' + curText));
        if (!curParsed.isValid() || curParsed != current_) {
            syncingText_ = true;
            hexEdit_->setText((allowAlpha_ && alpha_ < 255)
                                  ? current_.name(QColor::HexArgb).toUpper()
                                  : current_.name(QColor::HexRgb).toUpper());
            syncingText_ = false;
        }
    }
}

QColor SlateColorPickerDialog::getColor(const QColor& initial, const ThemePalette& theme,
                                        QWidget* parent, const QString& title, bool allowAlpha) {
    SlateColorPickerDialog dlg(initial, theme, title, allowAlpha, parent);
    if (dlg.exec() == QDialog::Accepted) {
        return dlg.selectedColor();
    }
    return QColor();
}

}  // namespace slate
