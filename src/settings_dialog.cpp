#include "settings_dialog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSlider>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace slate {

SlateSettingsDialog::SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme, QWidget* parent)
    : QDialog(parent), prefs_(prefs), theme_(theme) {
    setWindowTitle("Slate Settings");
    resize(740, 520);

    const QString bg = theme_.isDark ? "#181A22" : "#FFFFFF";
    const QString sideBg = theme_.isDark ? "#12141B" : "#F1F5F9";
    const QString border = theme_.isDark ? "rgba(255,255,255,26)" : "rgba(15,23,42,26)";
    const QString fg = theme_.text.name();
    const QString muted = theme_.textMuted.name();
    const QString acc = theme_.accent.name();

    setStyleSheet(QString(
        "QDialog { background: %1; color: %2; }"
        "QLabel { color: %2; }"
        "QComboBox { background: %3; color: %2; border: 1px solid %4; border-radius: 8px; padding: 6px 10px; }"
        "QListWidget { background: %3; border: none; border-right: 1px solid %4; padding: 12px 8px; outline: none; }"
        "QListWidget::item { color: %5; padding: 10px 14px; border-radius: 8px; margin-bottom: 4px; }"
        "QListWidget::item:selected { background: %6; color: #FFFFFF; font-weight: 600; }"
        "QPushButton { background: %3; color: %2; border: 1px solid %4; border-radius: 8px; padding: 7px 14px; }"
        "QPushButton:hover { border-color: %6; }"
        "QCheckBox { color: %2; spacing: 8px; }"
        "QSlider::groove:horizontal { height: 5px; background: %4; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; background: %6; }"
        "QSlider::sub-page:horizontal { background: %6; border-radius: 2px; }"
    ).arg(bg, fg, sideBg, border, muted, acc));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Sidebar
    auto* navWrap = new QWidget(this);
    navWrap->setFixedWidth(185);
    navWrap->setStyleSheet(QString("background: %1; border-right: 1px solid %2;").arg(sideBg, border));
    auto* navLay = new QVBoxLayout(navWrap);
    navLay->setContentsMargins(10, 18, 10, 14);
    auto* titleLbl = new QLabel("Settings", navWrap);
    titleLbl->setStyleSheet("font-size: 18px; font-weight: 700; border: none; padding: 0 8px 10px 8px;");
    navLay->addWidget(titleLbl);

    auto* nav = new QListWidget(navWrap);
    nav->setStyleSheet("border: none;");
    nav->addItems({"Document", "Appearance", "Tool Palettes"});
    nav->setCurrentRow(0);
    navLay->addWidget(nav, 1);
    root->addWidget(navWrap);

    // Content area
    auto* right = new QVBoxLayout();
    right->setContentsMargins(26, 22, 26, 18);
    auto* stack = new QStackedWidget(this);

    // --- Page 0: Document Defaults ---
    auto* docPage = new QWidget();
    auto* docLay = new QVBoxLayout(docPage);
    docLay->setContentsMargins(0, 0, 0, 0);
    auto* docTitle = new QLabel("Document Defaults");
    docTitle->setStyleSheet("font-size: 19px; font-weight: 700;");
    auto* docSub = new QLabel("Applied when Slate opens a new board.");
    docSub->setStyleSheet(QString("color: %1; margin-bottom: 10px;").arg(muted));
    docLay->addWidget(docTitle);
    docLay->addWidget(docSub);

    auto* docForm = new QFormLayout();
    docForm->setSpacing(12);

    auto* modeCombo = new QComboBox();
    modeCombo->addItem("Whiteboard Mode", "board");
    modeCombo->addItem("PDF Annotate Mode", "pdf");
    modeCombo->setCurrentIndex(prefs_.value("default_mode", "board").toString() == "pdf" ? 1 : 0);
    docForm->addRow("Startup Mode", modeCombo);

    auto* layoutCombo = new QComboBox();
    layoutCombo->addItem("Infinite Canvas", "infinite");
    layoutCombo->addItem("Continuous Pages", "continuous");
    layoutCombo->addItem("Fixed Pages", "fixed");
    const QString curLay = prefs_.value("default_layout", "infinite").toString();
    layoutCombo->setCurrentIndex(curLay == "continuous" ? 1 : (curLay == "fixed" ? 2 : 0));
    docForm->addRow("Canvas Layout", layoutCombo);

    auto* sizeCombo = new QComboBox();
    int sizeIdx = 0;
    const QString curSize = prefs_.value("default_page_size", "A4").toString();
    for (int i = 0; i < pageSizes().size(); ++i) {
        sizeCombo->addItem(pageSizes()[i].label, pageSizes()[i].key);
        if (pageSizes()[i].key == curSize) sizeIdx = i;
    }
    sizeCombo->setCurrentIndex(sizeIdx);
    docForm->addRow("Page Size", sizeCombo);

    auto* orientCombo = new QComboBox();
    orientCombo->addItem("Portrait", "portrait");
    orientCombo->addItem("Landscape", "landscape");
    orientCombo->setCurrentIndex(prefs_.value("default_orientation", "portrait").toString() == "landscape" ? 1 : 0);
    docForm->addRow("Orientation", orientCombo);

    auto* patCombo = new QComboBox();
    int patIdx = 0;
    const QString curPat = prefs_.value("default_pattern", "dots").toString();
    for (int i = 0; i < backgroundPatterns().size(); ++i) {
        patCombo->addItem(backgroundPatterns()[i].second, backgroundPatterns()[i].first);
        if (backgroundPatterns()[i].first == curPat) patIdx = i;
    }
    patCombo->setCurrentIndex(patIdx);
    docForm->addRow("Default Pattern", patCombo);

    auto* spacingLbl = new QLabel(QString("Grid Spacing (%1 px)").arg(prefs_.value("default_grid_spacing", 32).toInt()));
    auto* spacingSlider = new QSlider(Qt::Horizontal);
    spacingSlider->setRange(16, 64);
    spacingSlider->setValue(prefs_.value("default_grid_spacing", 32).toInt());
    connect(spacingSlider, &QSlider::valueChanged, this, [spacingLbl](int v) {
        spacingLbl->setText(QString("Grid Spacing (%1 px)").arg(v));
    });
    docForm->addRow(spacingLbl, spacingSlider);

    const int opVal = qRound(prefs_.value("default_grid_opacity", 0.22).toDouble() * 100.0);
    auto* opLbl = new QLabel(QString("Grid Opacity (%1%)").arg(opVal));
    auto* opSlider = new QSlider(Qt::Horizontal);
    opSlider->setRange(5, 80);
    opSlider->setValue(opVal);
    connect(opSlider, &QSlider::valueChanged, this, [opLbl](int v) {
        opLbl->setText(QString("Grid Opacity (%1%)").arg(v));
    });
    docForm->addRow(opLbl, opSlider);

    auto* bordersCheck = new QCheckBox("Show page borders in Fixed / Continuous modes");
    bordersCheck->setChecked(prefs_.value("show_page_borders", true).toBool());
    docLay->addLayout(docForm);
    docLay->addSpacing(8);
    docLay->addWidget(bordersCheck);
    docLay->addStretch();
    stack->addWidget(docPage);

    // --- Page 1: Appearance ---
    auto* appPage = new QWidget();
    auto* appLay = new QVBoxLayout(appPage);
    appLay->setContentsMargins(0, 0, 0, 0);
    auto* appTitle = new QLabel("Appearance");
    appTitle->setStyleSheet("font-size: 19px; font-weight: 700;");
    appLay->addWidget(appTitle);
    appLay->addSpacing(12);

    auto* appForm = new QFormLayout();
    appForm->setSpacing(12);

    auto* themeCombo = new QComboBox();
    themeCombo->addItem("Dark", "dark");
    themeCombo->addItem("Light", "light");
    themeCombo->setCurrentIndex(prefs_.value("theme", "dark").toString() == "light" ? 1 : 0);
    appForm->addRow("Theme", themeCombo);

    auto* accentRow = new QHBoxLayout();
    QString* chosenAccent = new QString(prefs_.value("accent_color", "#3B82F6").toString());
    for (const auto& pair : accentPresets()) {
        auto* btn = new QPushButton();
        btn->setFixedSize(28, 28);
        btn->setToolTip(pair.first);
        btn->setStyleSheet(QString("background: %1; border-radius: 14px; border: 2px solid %2;")
                               .arg(pair.second, *chosenAccent == pair.second ? "#FFFFFF" : "transparent"));
        connect(btn, &QPushButton::clicked, this, [chosenAccent, hex = pair.second, this]() {
            *chosenAccent = hex;
            prefs_["accent_color"] = hex;
        });
        accentRow->addWidget(btn);
    }
    auto* customAcc = new QPushButton("Custom...");
    connect(customAcc, &QPushButton::clicked, this, [this, chosenAccent]() {
        const QColor c = QColorDialog::getColor(QColor(*chosenAccent), this, "Pick Accent Color");
        if (c.isValid()) {
            *chosenAccent = c.name();
            prefs_["accent_color"] = c.name();
        }
    });
    accentRow->addWidget(customAcc);
    accentRow->addStretch();
    appForm->addRow("Accent Color", accentRow);

    auto* dockPos = new QComboBox();
    dockPos->addItem("Top", "top");
    dockPos->addItem("Bottom", "bottom");
    dockPos->setCurrentIndex(prefs_.value("toolbar_pos", "top").toString() == "bottom" ? 1 : 0);
    appForm->addRow("Toolbar Position", dockPos);

    auto* showZoom = new QCheckBox("Show floating zoom controls");
    showZoom->setChecked(prefs_.value("show_zoom", true).toBool());
    appLay->addLayout(appForm);
    appLay->addSpacing(10);
    appLay->addWidget(showZoom);
    appLay->addStretch();
    stack->addWidget(appPage);

    // --- Page 2: Tool Palettes ---
    auto* palPage = new QWidget();
    auto* palLay = new QVBoxLayout(palPage);
    palLay->setContentsMargins(0, 0, 0, 0);
    auto* palTitle = new QLabel("Tool Palettes");
    palTitle->setStyleSheet("font-size: 19px; font-weight: 700;");
    auto* palSub = new QLabel("Choose default ink colors for Pen and Highlighter.");
    palSub->setStyleSheet(QString("color: %1; margin-bottom: 10px;").arg(muted));
    palLay->addWidget(palTitle);
    palLay->addWidget(palSub);

    auto* penDefBtn = new QPushButton("Default Pen Color");
    const QString curPen = prefs_.value("default_pen_color", theme_.isDark ? "#F8FAFC" : "#0F172A").toString();
    penDefBtn->setStyleSheet(QString("background: %1; color: %2; font-weight: 600; border-radius: 8px; padding: 10px;")
                                 .arg(curPen, QColor(curPen).lightness() > 140 ? "#0F172A" : "#F8FAFC"));
    connect(penDefBtn, &QPushButton::clicked, this, [this, penDefBtn]() {
        const QColor c = QColorDialog::getColor(QColor(prefs_.value("default_pen_color", "#F8FAFC").toString()), this);
        if (c.isValid()) {
            prefs_["default_pen_color"] = c.name();
            penDefBtn->setStyleSheet(QString("background: %1; color: %2; font-weight: 600; border-radius: 8px; padding: 10px;")
                                         .arg(c.name(), c.lightness() > 140 ? "#0F172A" : "#F8FAFC"));
        }
    });

    auto* hlDefBtn = new QPushButton("Default Highlighter Color");
    const QString curHl = prefs_.value("default_highlighter_color", "#FDE047").toString();
    hlDefBtn->setStyleSheet(QString("background: %1; color: #0F172A; font-weight: 600; border-radius: 8px; padding: 10px;").arg(curHl));
    connect(hlDefBtn, &QPushButton::clicked, this, [this, hlDefBtn]() {
        const QColor c = QColorDialog::getColor(QColor(prefs_.value("default_highlighter_color", "#FDE047").toString()), this);
        if (c.isValid()) {
            prefs_["default_highlighter_color"] = c.name();
            hlDefBtn->setStyleSheet(QString("background: %1; color: %2; font-weight: 600; border-radius: 8px; padding: 10px;")
                                        .arg(c.name(), c.lightness() > 140 ? "#0F172A" : "#F8FAFC"));
        }
    });

    palLay->addWidget(penDefBtn);
    palLay->addSpacing(8);
    palLay->addWidget(hlDefBtn);
    palLay->addStretch();
    stack->addWidget(palPage);

    right->addWidget(stack, 1);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel");
    auto* applyBtn = new QPushButton("Apply");
    applyBtn->setStyleSheet(QString("background: %1; color: #FFFFFF; border: none; font-weight: 600; padding: 8px 20px; border-radius: 8px;").arg(acc));
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(applyBtn);
    right->addLayout(btnRow);
    root->addLayout(right, 1);

    connect(nav, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, [=, this]() {
        prefs_["default_mode"] = modeCombo->currentData().toString();
        prefs_["default_layout"] = layoutCombo->currentData().toString();
        prefs_["default_page_size"] = sizeCombo->currentData().toString();
        prefs_["default_orientation"] = orientCombo->currentData().toString();
        prefs_["default_pattern"] = patCombo->currentData().toString();
        prefs_["default_grid_spacing"] = spacingSlider->value();
        prefs_["default_grid_opacity"] = opSlider->value() / 100.0;
        prefs_["show_page_borders"] = bordersCheck->isChecked();
        prefs_["theme"] = themeCombo->currentData().toString();
        prefs_["toolbar_pos"] = dockPos->currentData().toString();
        prefs_["show_zoom"] = showZoom->isChecked();
        prefs_["accent_color"] = *chosenAccent;
        delete chosenAccent;
        accept();
    });
    connect(this, &QDialog::rejected, this, [chosenAccent]() { delete chosenAccent; });
}

}  // namespace slate
