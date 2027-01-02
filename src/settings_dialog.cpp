#include "settings_dialog.h"
#include "color_picker.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QVBoxLayout>
#include <algorithm>

namespace slate {

namespace {

QString oppositeEdge(const QString& edge) {
    if (edge == "top") return QStringLiteral("bottom");
    if (edge == "bottom") return QStringLiteral("top");
    if (edge == "left") return QStringLiteral("right");
    return QStringLiteral("left");
}

QString edgeDisplayLabel(const QString& key) {
    if (key == "top") return QStringLiteral("Top Edge");
    if (key == "bottom") return QStringLiteral("Bottom Edge");
    if (key == "left") return QStringLiteral("Left Edge");
    return QStringLiteral("Right Edge");
}

}  // namespace

SlateSettingsDialog::SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme, QWidget* parent)
    : SlateSettingsDialog(prefs, theme, detectGraphicsTablet(), parent) {}

SlateSettingsDialog::SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme,
                                         const TabletDeviceInfo& tabletOverride, QWidget* parent)
    : QDialog(parent), prefs_(prefs), theme_(theme) {
    initUi(tabletOverride);
}

void SlateSettingsDialog::initUi(const TabletDeviceInfo& initialTablet) {
    setWindowTitle("Slate Settings");
    resize(880, 640);
    setMinimumSize(780, 560);

    const QString bg = theme_.isDark ? "#161820" : "#F8FAFC";
    const QString sideBg = theme_.isDark ? "#111319" : "#F1F5F9";
    const QString cardBg = theme_.isDark ? "#1D202B" : "#FFFFFF";
    const QString fieldBg = theme_.isDark ? "#252936" : "#F8FAFC";
    const QString border = theme_.isDark ? "#2F3445" : "#E2E8F0";
    const QString fieldBorder = theme_.isDark ? "#383E52" : "#CBD5E1";
    const QString fg = theme_.text.name();
    const QString muted = theme_.textMuted.name();
    const QString acc = theme_.accent.name();

    const QString sbTrack = theme_.isDark ? "#1C1F2B" : "#E2E8F0";
    const QString sbHandle = theme_.isDark ? "#4B5368" : "#94A3B8";
    const QString sbHover = theme_.isDark ? "#646F8A" : "#64748B";

    setStyleSheet(QString(
        "QDialog { background: %1; color: %2; }"
        "QLabel { color: %2; font-size: 13px; background: transparent; }"
        "QFrame#settingsCard { background: %8; border: 1px solid %9; border-radius: 12px; }"
        "QComboBox { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 6px 10px; min-height: 22px; min-width: 195px; font-size: 13px; }"
        "QComboBox:hover, QComboBox:focus { border-color: %6; }"
        "QComboBox::drop-down { border: none; width: 22px; }"
        "QComboBox QAbstractItemView { background: %3; color: %2; border: 1px solid %4; selection-background-color: %6; selection-color: #FFFFFF; outline: none; }"
        "QSpinBox { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 5px 8px; font-size: 13px; }"
        "QListWidget { background: %5; border: none; padding: 8px; outline: none; font-size: 13px; }"
        "QListWidget::item { color: %7; padding: 10px 14px; border-radius: 9px; margin-bottom: 4px; }"
        "QListWidget::item:selected { background: %6; color: #FFFFFF; font-weight: 600; }"
        "QListWidget::item:hover:!selected { background: %3; color: %2; }"
        "QPushButton { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 7px 14px; font-size: 13px; min-height: 20px; }"
        "QPushButton:hover { border-color: %6; }"
        "QCheckBox { color: %2; spacing: 9px; font-size: 13px; background: transparent; }"
        "QCheckBox::indicator { width: 17px; height: 17px; border-radius: 4px; border: 1px solid %4; background: %3; }"
        "QCheckBox::indicator:checked { background: %6; border-color: %6; }"
        "QCheckBox:disabled { color: %7; }"
        "QComboBox:disabled { color: %7; background: %1; border-color: %9; }"
        "QLabel:disabled { color: %7; }"
        "QSlider::groove:horizontal { height: 5px; background: %4; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; border-radius: 8px; background: %6; }"
        "QSlider::sub-page:horizontal { background: %6; border-radius: 2px; }"
        "QScrollBar:vertical { width: 8px; background: %10; border: none; border-radius: 4px; margin: 2px 0; }"
        "QScrollBar::handle:vertical { background: %11; border: none; border-radius: 4px; min-height: 30px; }"
        "QScrollBar::handle:vertical:hover { background: %12; }"
        "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: transparent; }"
        "QScrollBar::up-arrow:vertical, QScrollBar::down-arrow:vertical { width: 0px; height: 0px; image: none; border: none; }"
        "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
    ).arg(bg, fg, fieldBg, fieldBorder, sideBg, acc, muted, cardBg, border, sbTrack, sbHandle, sbHover));

    auto* root = new QHBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Sidebar
    auto* navWrap = new QWidget(this);
    navWrap->setFixedWidth(212);
    navWrap->setStyleSheet(QString("background: %1; border-right: 1px solid %2;").arg(sideBg, border));
    auto* navLay = new QVBoxLayout(navWrap);
    navLay->setContentsMargins(12, 22, 12, 16);
    auto* titleLbl = new QLabel("Settings", navWrap);
    titleLbl->setStyleSheet("font-size: 20px; font-weight: 700; border: none; padding: 0 8px 14px 8px;");
    navLay->addWidget(titleLbl);

    auto* nav = new QListWidget(navWrap);
    nav->setStyleSheet("border: none;");
    nav->addItems({"Canvas & Defaults", "Workspace & Theme", "Writing & Tools", "Color Palettes", "Tablet & Pen"});
    nav->setCurrentRow(0);
    navLay->addWidget(nav, 1);

    auto* verLbl = new QLabel(QString("Slate v%1").arg(SLATE_VERSION), navWrap);
    verLbl->setStyleSheet(QString("color: %1; font-size: 11px; border: none; padding: 4px 8px;").arg(muted));
    navLay->addWidget(verLbl);
    root->addWidget(navWrap);

    // Content area
    auto* right = new QVBoxLayout();
    right->setContentsMargins(26, 22, 26, 18);
    right->setSpacing(14);
    auto* stack = new QStackedWidget(this);

    auto makeHeader = [&](const QString& title, const QString& sub, QVBoxLayout* target) {
        auto* t = new QLabel(title);
        t->setStyleSheet("font-size: 20px; font-weight: 700;");
        auto* s = new QLabel(sub);
        s->setWordWrap(true);
        s->setStyleSheet(QString("color: %1; margin-bottom: 4px;").arg(muted));
        target->addWidget(t);
        target->addWidget(s);
    };

    auto makeCard = [&](const QString& title, const QString& desc, QVBoxLayout* parentLay) -> QVBoxLayout* {
        auto* card = new QFrame();
        card->setObjectName("settingsCard");
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(16, 14, 16, 14);
        cl->setSpacing(10);
        if (!title.isEmpty()) {
            auto* lbl = new QLabel(title, card);
            lbl->setStyleSheet("font-size: 13px; font-weight: 700;");
            cl->addWidget(lbl);
        }
        if (!desc.isEmpty()) {
            auto* dl = new QLabel(desc, card);
            dl->setWordWrap(true);
            dl->setStyleSheet(QString("font-size: 11px; color: %1; margin-top: -4px;").arg(muted));
            cl->addWidget(dl);
        }
        parentLay->addWidget(card);
        return cl;
    };

    auto newForm = []() {
        auto* f = new QFormLayout();
        f->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        f->setHorizontalSpacing(22);
        f->setVerticalSpacing(11);
        return f;
    };

    // --- Page 0: Canvas & Defaults ---
    auto* docPage = new QWidget();
    auto* docLay = new QVBoxLayout(docPage);
    docLay->setContentsMargins(0, 0, 0, 0);
    docLay->setSpacing(12);
    makeHeader("Canvas & Defaults", "Default board layout, page size, paper background, and saving preferences.", docLay);

    auto* docCard1 = makeCard("New Board Layout", "Applies when opening Slate or creating a blank board.", docLay);
    auto* docForm = newForm();

    auto* layoutCombo = new QComboBox();
    layoutCombo->addItem("Infinite Canvas", "infinite");
    layoutCombo->addItem("Continuous Pages", "continuous");
    layoutCombo->addItem("Fixed Pages", "fixed");
    const QString curLay = prefs_.value("default_layout", "infinite").toString();
    layoutCombo->setCurrentIndex(curLay == "continuous" ? 1 : (curLay == "fixed" ? 2 : 0));
    docForm->addRow("Canvas Layout", layoutCombo);

    auto* sizeCombo = new QComboBox();
    sizeCombo->setObjectName("defaultPageSizeCombo");
    int sizeIdx = 0;
    const QString curSize = prefs_.value("default_page_size", "A4").toString();
    const bool curIsCustom = curSize.startsWith("Custom:");
    for (int i = 0; i < pageSizes().size(); ++i) {
        sizeCombo->addItem(pageSizes()[i].label, pageSizes()[i].key);
        if (!curIsCustom && pageSizes()[i].key == curSize) sizeIdx = i;
    }
    sizeCombo->addItem("Custom...", "Custom");
    if (curIsCustom) sizeIdx = sizeCombo->count() - 1;
    sizeCombo->setCurrentIndex(sizeIdx);
    docForm->addRow("Page Size", sizeCombo);

    const QSizeF initCustomSz = pageDimensions(curSize, prefs_.value("default_orientation", "portrait").toString());
    auto* customSizeWrap = new QWidget();
    auto* customSizeLay = new QHBoxLayout(customSizeWrap);
    customSizeLay->setContentsMargins(0, 0, 0, 0);
    customSizeLay->setSpacing(6);
    auto* defWSpin = new QSpinBox();
    defWSpin->setObjectName("defaultCustomPageWidth");
    defWSpin->setRange(200, 4000);
    defWSpin->setSingleStep(20);
    defWSpin->setSuffix(" px");
    defWSpin->setValue(qRound(initCustomSz.width()));
    auto* defHSpin = new QSpinBox();
    defHSpin->setObjectName("defaultCustomPageHeight");
    defHSpin->setRange(200, 4000);
    defHSpin->setSingleStep(20);
    defHSpin->setSuffix(" px");
    defHSpin->setValue(qRound(initCustomSz.height()));
    customSizeLay->addWidget(defWSpin, 1);
    customSizeLay->addWidget(new QLabel("×"));
    customSizeLay->addWidget(defHSpin, 1);
    docForm->addRow("Custom Dimensions", customSizeWrap);
    auto syncCustomVisible = [sizeCombo, docForm, customSizeWrap]() {
        const bool isCust = (sizeCombo->currentData().toString() == "Custom");
        customSizeWrap->setVisible(isCust);
        if (auto* lbl = docForm->labelForField(customSizeWrap)) lbl->setVisible(isCust);
    };
    syncCustomVisible();
    connect(sizeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [syncCustomVisible](int) {
        syncCustomVisible();
    });

    auto* orientCombo = new QComboBox();
    orientCombo->addItem("Portrait", "portrait");
    orientCombo->addItem("Landscape", "landscape");
    orientCombo->setCurrentIndex(prefs_.value("default_orientation", "portrait").toString() == "landscape" ? 1 : 0);
    docForm->addRow("Orientation", orientCombo);
    docCard1->addLayout(docForm);

    auto* bordersCheck = new QCheckBox("Show page borders in Fixed / Continuous modes");
    bordersCheck->setChecked(prefs_.value("show_page_borders", true).toBool());
    docCard1->addWidget(bordersCheck);

    auto* paperCard = makeCard("Paper Color & Pattern", "Separate paper defaults per Dark/Light theme and optional grid styling.", docLay);
    auto* paperForm = newForm();

    auto* chosenBgDark = new QString(prefs_.value("default_bg_color_dark", darkTheme().defaultCanvasBg.name()).toString());
    auto* chosenBgLight = new QString(prefs_.value("default_bg_color_light", lightTheme().defaultCanvasBg.name()).toString());
    auto* bgDarkBtns = new QVector<std::pair<QString, QPushButton*>>();
    auto* bgLightBtns = new QVector<std::pair<QString, QPushButton*>>();
    auto makeBgRow = [&](const QString& label, const QVector<std::pair<QString, QString>>& presets,
                         QString* target, QVector<std::pair<QString, QPushButton*>>* btns, const QString& objPrefix) {
        auto* row = new QHBoxLayout();
        row->setSpacing(8);
        auto refresh = [btns, target, this]() {
            const QString offRing = theme_.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
            for (const auto& pair : *btns) {
                const bool sel = pair.first.compare(*target, Qt::CaseInsensitive) == 0;
                pair.second->setStyleSheet(QString("QPushButton { background: %1; border-radius: 13px; border: %2px solid %3; min-height: 0; padding: 0; }")
                                               .arg(pair.first, sel ? "2" : "1", sel ? theme_.accent.name() : offRing));
            }
        };
        for (const auto& pair : presets) {
            auto* btn = new QPushButton();
            btn->setObjectName(objPrefix + "_" + pair.second.mid(1).toLower());
            btn->setFixedSize(26, 26);
            btn->setToolTip(pair.first);
            btn->setCursor(Qt::PointingHandCursor);
            btns->append({pair.second, btn});
            connect(btn, &QPushButton::clicked, this, [target, hex = pair.second, refresh]() {
                *target = hex;
                refresh();
            });
            row->addWidget(btn);
        }
        refresh();
        auto* customBtn = new QPushButton("Custom...");
        customBtn->setObjectName(objPrefix + "_custom");
        connect(customBtn, &QPushButton::clicked, this, [this, label, target, refresh]() {
            const QColor c = SlateColorPickerDialog::getColor(QColor(*target), theme_, this, "Pick " + label);
            if (c.isValid()) {
                *target = c.name();
                refresh();
            }
        });
        row->addWidget(customBtn);
        row->addStretch();
        paperForm->addRow(label, row);
    };
    makeBgRow("Dark Background", bgPresetsDark(), chosenBgDark, bgDarkBtns, "defaultBgDark");
    makeBgRow("Light Background", bgPresetsLight(), chosenBgLight, bgLightBtns, "defaultBgLight");

    auto* patCombo = new QComboBox();
    int patIdx = 0;
    const QString curPat = prefs_.value("default_pattern", "dots").toString();
    for (int i = 0; i < backgroundPatterns().size(); ++i) {
        patCombo->addItem(backgroundPatterns()[i].second, backgroundPatterns()[i].first);
        if (backgroundPatterns()[i].first == curPat) patIdx = i;
    }
    patCombo->setCurrentIndex(patIdx);
    paperForm->addRow("Default Pattern", patCombo);

    auto* chosenPatColor = new QString(prefs_.value("default_pattern_color", QString()).toString());
    auto* patColorBtns = new QVector<std::pair<QString, QPushButton*>>();
    auto* patColWrap = new QWidget();
    QPushButton* patAutoBtn = nullptr;
    {
        auto* patColRow = new QHBoxLayout(patColWrap);
        patColRow->setContentsMargins(0, 0, 0, 0);
        patColRow->setSpacing(7);
        patAutoBtn = new QPushButton("Auto");
        patAutoBtn->setObjectName("defaultPatternColor_auto");
        patAutoBtn->setCursor(Qt::PointingHandCursor);
        patAutoBtn->setFixedHeight(26);
        patColRow->addWidget(patAutoBtn);

        for (const auto& pair : patternColorPresets()) {
            auto* btn = new QPushButton();
            btn->setObjectName("defaultPatternColor_" + pair.second.mid(1).toLower());
            btn->setFixedSize(24, 24);
            btn->setToolTip(pair.first);
            btn->setCursor(Qt::PointingHandCursor);
            patColorBtns->append({pair.second, btn});
            patColRow->addWidget(btn);
        }
        auto* custPatColBtn = new QPushButton("Custom...");
        custPatColBtn->setObjectName("defaultPatternColor_custom");
        patColRow->addWidget(custPatColBtn);
        patColRow->addStretch();
        paperForm->addRow("Pattern Color", patColWrap);

        auto refreshPatCol = [patColorBtns, patAutoBtn, chosenPatColor, this]() {
            const bool isAuto = chosenPatColor->isEmpty();
            patAutoBtn->setStyleSheet(QString(
                "QPushButton { background: %1; color: %2; border-radius: 7px; border: 1px solid %3; padding: 3px 10px; font-size: 12px; font-weight: 600; min-height: 0; }"
            ).arg(isAuto ? theme_.accent.name() : (theme_.isDark ? "#252936" : "#F8FAFC"),
                  isAuto ? "#FFFFFF" : theme_.text.name(),
                  isAuto ? theme_.accent.name() : (theme_.isDark ? "#383E52" : "#CBD5E1")));
            const QString offRing = theme_.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
            for (const auto& pair : *patColorBtns) {
                const bool sel = !isAuto && pair.first.compare(*chosenPatColor, Qt::CaseInsensitive) == 0;
                pair.second->setStyleSheet(QString("QPushButton { background: %1; border-radius: 12px; border: %2px solid %3; min-height: 0; padding: 0; }")
                                               .arg(pair.first, sel ? "2" : "1", sel ? theme_.accent.name() : offRing));
            }
        };
        connect(patAutoBtn, &QPushButton::clicked, this, [chosenPatColor, refreshPatCol]() {
            *chosenPatColor = QString();
            refreshPatCol();
        });
        for (const auto& pair : *patColorBtns) {
            connect(pair.second, &QPushButton::clicked, this, [chosenPatColor, pHex = pair.first, refreshPatCol]() {
                *chosenPatColor = pHex;
                refreshPatCol();
            });
        }
        connect(custPatColBtn, &QPushButton::clicked, this, [this, chosenPatColor, refreshPatCol]() {
            const QColor init = chosenPatColor->isEmpty() ? QColor("#64748B") : QColor(*chosenPatColor);
            const QColor c = SlateColorPickerDialog::getColor(init, theme_, this, "Pick Default Pattern Color");
            if (c.isValid()) {
                *chosenPatColor = c.name();
                refreshPatCol();
            }
        });
        refreshPatCol();
    }

    auto* spacingLbl = new QLabel(QString("Grid Spacing (%1 px)").arg(prefs_.value("default_grid_spacing", 32).toInt()));
    auto* spacingSlider = new QSlider(Qt::Horizontal);
    spacingSlider->setMinimumWidth(240);
    spacingSlider->setRange(16, 64);
    spacingSlider->setValue(prefs_.value("default_grid_spacing", 32).toInt());
    connect(spacingSlider, &QSlider::valueChanged, this, [spacingLbl](int v) {
        spacingLbl->setText(QString("Grid Spacing (%1 px)").arg(v));
    });
    paperForm->addRow(spacingLbl, spacingSlider);

    const int opVal = qRound(prefs_.value("default_grid_opacity", 0.22).toDouble() * 100.0);
    auto* opLbl = new QLabel(QString("Grid Opacity (%1%)").arg(opVal));
    auto* opSlider = new QSlider(Qt::Horizontal);
    opSlider->setMinimumWidth(240);
    opSlider->setRange(5, 80);
    opSlider->setValue(opVal);
    connect(opSlider, &QSlider::valueChanged, this, [opLbl](int v) {
        opLbl->setText(QString("Grid Opacity (%1%)").arg(v));
    });
    paperForm->addRow(opLbl, opSlider);

    auto syncPatternFields = [patCombo, paperForm, patColWrap, spacingLbl, spacingSlider, opLbl, opSlider]() {
        const bool hasPat = (patCombo->currentData().toString() != "none");
        patColWrap->setVisible(hasPat);
        if (auto* l = paperForm->labelForField(patColWrap)) l->setVisible(hasPat);
        spacingLbl->setVisible(hasPat);
        spacingSlider->setVisible(hasPat);
        opLbl->setVisible(hasPat);
        opSlider->setVisible(hasPat);
    };
    syncPatternFields();
    connect(patCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [syncPatternFields](int) {
        syncPatternFields();
    });
    paperCard->addLayout(paperForm);

    auto* docBehCard = makeCard("Saving & Navigation", "", docLay);
    auto* savePromptCheck = new QCheckBox("Prompt to save unsaved changes before closing");
    savePromptCheck->setChecked(prefs_.value("prompt_save_on_close", true).toBool());
    auto* autoSaveCheck = new QCheckBox("Auto-save saved boards every 30 seconds and keep crash recovery");
    autoSaveCheck->setObjectName("autoSaveCheck");
    autoSaveCheck->setChecked(prefs_.value("auto_save", true).toBool());
    auto* allowPdfPanCheck = new QCheckBox("Allow horizontal panning in PDF-Only, Continuous & Fixed modes");
    allowPdfPanCheck->setObjectName("allowPdfOnlyPanXCheck");
    allowPdfPanCheck->setChecked(prefs_.value("allow_pdf_only_pan_x", false).toBool());
    auto* startMaxCheck = new QCheckBox("Open Slate maximized on launch");
    startMaxCheck->setObjectName("startMaximizedCheck");
    startMaxCheck->setChecked(prefs_.value("start_maximized", true).toBool());
    docBehCard->addWidget(savePromptCheck);
    docBehCard->addWidget(autoSaveCheck);
    docBehCard->addWidget(allowPdfPanCheck);
    docBehCard->addWidget(startMaxCheck);
    docLay->addStretch();

    // --- Page 1: Workspace & Theme ---
    auto* appPage = new QWidget();
    auto* appLay = new QVBoxLayout(appPage);
    appLay->setContentsMargins(0, 0, 0, 0);
    appLay->setSpacing(12);
    makeHeader("Workspace & Theme", "Customize theme, accent color, dock orientation, and floating HUD overlays.", appLay);

    auto* themeCard = makeCard("Theme & Accent", "", appLay);
    auto* appForm = newForm();

    auto* themeCombo = new QComboBox();
    themeCombo->addItem("Dark", "dark");
    themeCombo->addItem("Light", "light");
    themeCombo->setCurrentIndex(prefs_.value("theme", "dark").toString() == "light" ? 1 : 0);
    appForm->addRow("Theme", themeCombo);

    auto* accentRow = new QHBoxLayout();
    accentRow->setSpacing(8);
    auto* chosenAccent = new QString(prefs_.value("accent_color", "#3B82F6").toString());
    auto* accentBtns = new QVector<std::pair<QString, QPushButton*>>();
    auto refreshAccentBtns = [accentBtns, chosenAccent]() {
        for (const auto& pair : *accentBtns) {
            const bool sel = pair.first.compare(*chosenAccent, Qt::CaseInsensitive) == 0;
            pair.second->setStyleSheet(QString("background: %1; border-radius: 14px; border: %2px solid %3; min-height: 0; padding: 0;")
                                           .arg(pair.first, sel ? "3" : "1", sel ? "#FFFFFF" : "rgba(128,128,128,80)"));
        }
    };
    for (const auto& pair : accentPresets()) {
        auto* btn = new QPushButton();
        btn->setFixedSize(28, 28);
        btn->setToolTip(pair.first);
        btn->setCursor(Qt::PointingHandCursor);
        accentBtns->append({pair.second, btn});
        connect(btn, &QPushButton::clicked, this, [chosenAccent, hex = pair.second, refreshAccentBtns]() {
            *chosenAccent = hex;
            refreshAccentBtns();
        });
        accentRow->addWidget(btn);
    }
    refreshAccentBtns();
    auto* customAcc = new QPushButton("Custom...");
    connect(customAcc, &QPushButton::clicked, this, [this, chosenAccent, refreshAccentBtns]() {
        const QColor c = SlateColorPickerDialog::getColor(QColor(*chosenAccent), theme_, this, "Pick Accent Color");
        if (c.isValid()) {
            *chosenAccent = c.name();
            refreshAccentBtns();
        }
    });
    accentRow->addWidget(customAcc);
    accentRow->addStretch();
    appForm->addRow("Accent Color", accentRow);

    auto* cursorCombo = new QComboBox();
    cursorCombo->addItem("Plus / Crosshair", "crosshair");
    cursorCombo->addItem("Minimal Dot", "dot");
    cursorCombo->addItem("Ink Ring", "ring");
    cursorCombo->addItem("System Arrow", "system");
    const QString curCursor = prefs_.value("cursor_style", "crosshair").toString();
    cursorCombo->setCurrentIndex(std::max(0, cursorCombo->findData(curCursor)));
    appForm->addRow("Pen Cursor", cursorCombo);
    themeCard->addLayout(appForm);

    auto* dockCard = makeCard("Toolbars & Layout", "Place the Main Toolbar on any edge, or pin a slim Tool Settings bar separately.", appLay);
    auto* dockForm = newForm();

    auto* dockPos = new QComboBox();
    dockPos->setObjectName("mainToolbarPosCombo");
    dockPos->addItem("Top Edge", "top");
    dockPos->addItem("Bottom Edge", "bottom");
    dockPos->addItem("Left Edge", "left");
    dockPos->addItem("Right Edge", "right");
    const QString initDockPos = prefs_.value("toolbar_pos", "top").toString();
    dockPos->setCurrentIndex(std::max(0, dockPos->findData(initDockPos)));
    dockForm->addRow("Main Toolbar Position", dockPos);

    auto* propsModeCombo = new QComboBox();
    propsModeCombo->setObjectName("toolPropsModeCombo");
    propsModeCombo->addItem("Popover when clicking active tool", "drawer");
    propsModeCombo->addItem("Always visible bar (separate edge)", "pinned");
    const QString initPropsMode = prefs_.value("tool_props_mode", "drawer").toString();
    propsModeCombo->setCurrentIndex(initPropsMode == "pinned" ? 1 : 0);
    dockForm->addRow("Tool Settings Display", propsModeCombo);

    auto* propsPosCombo = new QComboBox();
    propsPosCombo->setObjectName("toolPropsPosCombo");
    propsPosCombo->addItem("Top Edge", "top");
    propsPosCombo->addItem("Bottom Edge", "bottom");
    propsPosCombo->addItem("Left Edge", "left");
    propsPosCombo->addItem("Right Edge", "right");
    QString initPropsPos = prefs_.value("tool_props_pos", oppositeEdge(initDockPos)).toString();
    if (initPropsPos == dockPos->currentData().toString()) initPropsPos = oppositeEdge(initDockPos);
    propsPosCombo->setCurrentIndex(std::max(0, propsPosCombo->findData(initPropsPos)));
    dockForm->addRow("Tool Settings Position", propsPosCombo);

    auto syncDockConflict = [dockPos, propsModeCombo, propsPosCombo, dockForm]() {
        const bool isPinned = (propsModeCombo->currentData().toString() == "pinned");
        propsPosCombo->setVisible(isPinned);
        if (auto* lbl = dockForm->labelForField(propsPosCombo)) lbl->setVisible(isPinned);

        const QString mainEdge = dockPos->currentData().toString();
        if (propsPosCombo->currentData().toString() == mainEdge) {
            const QString alt = oppositeEdge(mainEdge);
            const int altIdx = propsPosCombo->findData(alt);
            if (altIdx >= 0) {
                QSignalBlocker blocker(propsPosCombo);
                propsPosCombo->setCurrentIndex(altIdx);
            }
        }
        if (auto* model = qobject_cast<QStandardItemModel*>(propsPosCombo->model())) {
            for (int i = 0; i < propsPosCombo->count(); ++i) {
                const QString key = propsPosCombo->itemData(i).toString();
                const bool conflict = (key == mainEdge);
                if (QStandardItem* it = model->item(i)) {
                    it->setEnabled(!conflict);
                    it->setText(conflict ? QString("%1 (Main Toolbar)").arg(edgeDisplayLabel(key)) : edgeDisplayLabel(key));
                }
            }
        }
    };
    syncDockConflict();
    connect(dockPos, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [syncDockConflict](int) {
        syncDockConflict();
    });
    connect(propsModeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [syncDockConflict](int) {
        syncDockConflict();
    });
    connect(propsPosCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [syncDockConflict](int) {
        syncDockConflict();
    });
    dockCard->addLayout(dockForm);

    auto* hudCard = makeCard("HUD Overlays", "", appLay);
    auto* showZoom = new QCheckBox("Show floating zoom controls");
    showZoom->setChecked(prefs_.value("show_zoom", true).toBool());
    auto* showScroll = new QCheckBox("Show vertical scrollbar on paged / PDF boards");
    showScroll->setChecked(prefs_.value("show_scrollbar", true).toBool());
    auto* showFavBar = new QCheckBox("Show quick favorite pen slots bar");
    showFavBar->setObjectName("showFavoritesCheck");
    showFavBar->setChecked(prefs_.value("show_favorites_bar", true).toBool());
    auto* tabModeRow = new QHBoxLayout();
    auto* tabModeLbl = new QLabel("Document tab bar");
    auto* tabModeCombo = new QComboBox();
    tabModeCombo->setObjectName("tabBarModeCombo");
    tabModeCombo->addItem("Only when 2+ tabs are open", "multi");
    tabModeCombo->addItem("Always visible", "always");
    tabModeCombo->setCurrentIndex(prefs_.value("tab_bar_mode", "multi").toString() == "always" ? 1 : 0);
    tabModeRow->addWidget(tabModeLbl);
    tabModeRow->addStretch();
    tabModeRow->addWidget(tabModeCombo);
    hudCard->addWidget(showZoom);
    hudCard->addWidget(showScroll);
    hudCard->addWidget(showFavBar);
    hudCard->addLayout(tabModeRow);
    appLay->addStretch();

    // --- Page 2: Writing & Tools ---
    auto* drawPage = new QWidget();
    auto* drawLay = new QVBoxLayout(drawPage);
    drawLay->setContentsMargins(0, 0, 0, 0);
    drawLay->setSpacing(12);
    makeHeader("Writing & Tools", "Tune ink smoothing, stylus response curves, default stroke widths, and smart assists.", drawLay);

    auto* inkCard = makeCard("Ink Feel & Stylus Response", "Controls real-time curve smoothing, stabilization, and nib latency prediction.", drawLay);
    auto* inkForm = newForm();

    const int defStab = std::clamp(prefs_.value("stroke_stabilizer", 0).toInt(), 0, 100);
    auto* stabLbl = new QLabel(QString("Stroke Stabilizer (%1%)").arg(defStab));
    auto* stabSlider = new QSlider(Qt::Horizontal);
    stabSlider->setObjectName("strokeStabilizerSlider");
    stabSlider->setMinimumWidth(240);
    stabSlider->setRange(0, 100);
    stabSlider->setSingleStep(5);
    stabSlider->setValue(defStab);
    connect(stabSlider, &QSlider::valueChanged, this, [stabLbl](int v) {
        stabLbl->setText(QString("Stroke Stabilizer (%1%)").arg(v));
    });
    inkForm->addRow(stabLbl, stabSlider);

    auto* pressureCurveCombo = new QComboBox();
    pressureCurveCombo->setObjectName("pressureCurveCombo");
    pressureCurveCombo->addItem("Soft (light touch thickens faster)", 0.72);
    pressureCurveCombo->addItem("Balanced (natural response)", 1.0);
    pressureCurveCombo->addItem("Firm (controlled fine nib)", 1.35);
    const double curGamma = prefs_.value("pressure_curve", 1.0).toDouble();
    int pCurveIdx = 1;
    if (curGamma < 0.85) pCurveIdx = 0;
    else if (curGamma > 1.15) pCurveIdx = 2;
    pressureCurveCombo->setCurrentIndex(pCurveIdx);
    inkForm->addRow("Pressure Feel", pressureCurveCombo);
    inkCard->addLayout(inkForm);

    auto* pressureCheck = new QCheckBox("Enable stylus pressure sensitivity");
    pressureCheck->setObjectName("pressureSensitivityCheck");
    pressureCheck->setChecked(prefs_.value("pressure_sensitivity", true).toBool());
    auto* tiltCheck = new QCheckBox("Enable stylus tilt sensitivity (widens stroke up to 60°)");
    tiltCheck->setObjectName("tiltSensitivityCheck");
    tiltCheck->setChecked(prefs_.value("tilt_sensitivity", true).toBool());
    auto* smoothCheck = new QCheckBox("Smooth handwriting curves (Catmull-Rom cubic Bézier)");
    smoothCheck->setChecked(prefs_.value("smooth_ink", true).toBool());
    auto* predCheck = new QCheckBox("Predictive ink tip (reduces nib latency during fast writing)");
    predCheck->setObjectName("inkPredictionCheck");
    predCheck->setChecked(prefs_.value("ink_prediction", true).toBool());
    inkCard->addWidget(pressureCheck);
    inkCard->addWidget(tiltCheck);
    inkCard->addWidget(smoothCheck);
    inkCard->addWidget(predCheck);

    auto* toolsCard = makeCard("Default Sizes & Smart Assists", "", drawLay);
    auto* drawForm = newForm();

    const int defPenW = prefs_.value("default_pen_width", 4).toInt();
    auto* penWLbl = new QLabel(QString("Default Pen Width (%1 px)").arg(defPenW));
    auto* penWSlider = new QSlider(Qt::Horizontal);
    penWSlider->setMinimumWidth(240);
    penWSlider->setRange(1, 20);
    penWSlider->setValue(defPenW);
    connect(penWSlider, &QSlider::valueChanged, this, [penWLbl](int v) {
        penWLbl->setText(QString("Default Pen Width (%1 px)").arg(v));
    });
    drawForm->addRow(penWLbl, penWSlider);

    const int defHlW = prefs_.value("default_highlighter_width", 36).toInt();
    auto* hlWLbl = new QLabel(QString("Default Highlighter (%1 px)").arg(defHlW));
    auto* hlWSlider = new QSlider(Qt::Horizontal);
    hlWSlider->setMinimumWidth(240);
    hlWSlider->setRange(16, 72);
    hlWSlider->setValue(defHlW);
    connect(hlWSlider, &QSlider::valueChanged, this, [hlWLbl](int v) {
        hlWLbl->setText(QString("Default Highlighter (%1 px)").arg(v));
    });
    drawForm->addRow(hlWLbl, hlWSlider);

    auto* eraserModeCombo = new QComboBox();
    eraserModeCombo->addItem("Total (delete whole stroke)", "whole");
    eraserModeCombo->addItem("Partial (erase touched part)", "partial");
    const QString curErMode = prefs_.value("eraser_mode", "whole").toString();
    eraserModeCombo->setCurrentIndex(curErMode == "partial" ? 1 : 0);
    drawForm->addRow("Eraser Mode", eraserModeCombo);

    const int defEr = prefs_.value("default_eraser_radius", 24).toInt();
    auto* erLbl = new QLabel(QString("Default Eraser Size (%1 px)").arg(defEr));
    auto* erSlider = new QSlider(Qt::Horizontal);
    erSlider->setMinimumWidth(240);
    erSlider->setRange(10, 80);
    erSlider->setValue(defEr);
    connect(erSlider, &QSlider::valueChanged, this, [erLbl](int v) {
        erLbl->setText(QString("Default Eraser Size (%1 px)").arg(v));
    });
    drawForm->addRow(erLbl, erSlider);

    const int defLaser = prefs_.value("laser_fade_ms", 650).toInt();
    auto* laserLbl = new QLabel(QString("Laser Fade Time (%1 ms)").arg(defLaser));
    auto* laserSlider = new QSlider(Qt::Horizontal);
    laserSlider->setMinimumWidth(240);
    laserSlider->setRange(250, 1500);
    laserSlider->setSingleStep(50);
    laserSlider->setValue(defLaser);
    connect(laserSlider, &QSlider::valueChanged, this, [laserLbl](int v) {
        laserLbl->setText(QString("Laser Fade Time (%1 ms)").arg(v));
    });
    drawForm->addRow(laserLbl, laserSlider);
    toolsCard->addLayout(drawForm);

    auto* shapeSnapCheck = new QCheckBox("Draw-and-hold shape snapping (lines, rects, circles, triangles)");
    shapeSnapCheck->setChecked(prefs_.value("shape_snap", true).toBool());
    auto* hlSnapCheck = new QCheckBox("Draw-and-hold straight-line highlighter snap");
    hlSnapCheck->setObjectName("highlighterSnapCheck");
    hlSnapCheck->setChecked(prefs_.value("highlighter_snap", true).toBool());
    auto* eraserPreviewCheck = new QCheckBox("Fade items smoothly while erasing (Total mode only)");
    eraserPreviewCheck->setChecked(prefs_.value("eraser_fade_preview", true).toBool());
    auto* autoSelectImgCheck = new QCheckBox("Switch to Select tool after inserting an image");
    autoSelectImgCheck->setChecked(prefs_.value("auto_select_image", true).toBool());
    auto* switchTabOnSendCheck = new QCheckBox("Switch to destination tab after sending a PDF snip or page");
    switchTabOnSendCheck->setObjectName("switchTabOnSendCheck");
    switchTabOnSendCheck->setChecked(prefs_.value("switch_tab_on_send", true).toBool());
    toolsCard->addWidget(shapeSnapCheck);
    toolsCard->addWidget(hlSnapCheck);
    toolsCard->addWidget(eraserPreviewCheck);
    toolsCard->addWidget(autoSelectImgCheck);
    toolsCard->addWidget(switchTabOnSendCheck);
    drawLay->addStretch();

    // --- Page 3: Color Palettes ---
    auto* palPage = new QWidget();
    auto* palLay = new QVBoxLayout(palPage);
    palLay->setContentsMargins(0, 0, 0, 0);
    palLay->setSpacing(12);
    makeHeader("Color Palettes", "Customize separate Pen palettes for Dark and Light mode, plus the Highlighter palette.", palLay);

    auto toQSL = [](const QVector<QString>& vec) {
        QStringList l;
        for (const auto& s : vec) l << s;
        return l;
    };
    const QStringList defaultPenDark = toQSL(penSwatchesDark());
    const QStringList defaultPenLight = toQSL(penSwatchesLight());
    const QStringList defaultHlList = toQSL(highlighterSwatches());

    auto* penPaletteDark = new QStringList(prefs_.value("pen_palette_dark", defaultPenDark).toStringList());
    if (penPaletteDark->size() != 8) *penPaletteDark = defaultPenDark;
    auto* penPaletteLight = new QStringList(prefs_.value("pen_palette_light", defaultPenLight).toStringList());
    if (penPaletteLight->size() != 8) *penPaletteLight = defaultPenLight;
    auto* hlPalette = new QStringList(prefs_.value("highlighter_palette", defaultHlList).toStringList());
    if (hlPalette->size() != 6) *hlPalette = defaultHlList;

    auto makePaletteCard = [&](const QString& labelText, QStringList* listPtr, const QStringList& defaults, const QString& objPrefix) {
        auto* cardLay = makeCard("", "", palLay);
        auto* head = new QHBoxLayout();
        auto* lbl = new QLabel(labelText);
        lbl->setStyleSheet("font-size: 13px; font-weight: 700;");
        auto* resetBtn = new QPushButton("Reset Defaults");
        resetBtn->setStyleSheet(QString("padding: 4px 10px; font-size: 11px; color: %1; min-height: 0;").arg(muted));
        head->addWidget(lbl);
        head->addStretch();
        head->addWidget(resetBtn);
        cardLay->addLayout(head);

        auto* grid = new QGridLayout();
        grid->setSpacing(8);
        auto* swatchBtns = new QVector<QPushButton*>();
        auto refresh = [listPtr, swatchBtns]() {
            for (int i = 0; i < swatchBtns->size(); ++i) {
                const QString hex = (*listPtr)[i];
                (*swatchBtns)[i]->setText(hex.toUpper());
                (*swatchBtns)[i]->setStyleSheet(QString(
                    "QPushButton { background: %1; color: %2; border: 2px solid rgba(128,128,128,70); border-radius: 9px; padding: 7px 6px; font-size: 11px; font-weight: 600; min-height: 32px; }"
                    "QPushButton:hover { border-color: #FFFFFF; }"
                ).arg(hex, QColor(hex).lightness() > 125 ? "#0F172A" : "#FFFFFF"));
            }
        };
        for (int i = 0; i < listPtr->size(); ++i) {
            auto* b = new QPushButton();
            b->setObjectName(QString("%1_%2").arg(objPrefix).arg(i));
            b->setCursor(Qt::PointingHandCursor);
            swatchBtns->append(b);
            connect(b, &QPushButton::clicked, this, [this, listPtr, i, refresh]() {
                const QColor c = SlateColorPickerDialog::getColor(QColor((*listPtr)[i]), theme_, this, "Pick Palette Color");
                if (c.isValid()) {
                    (*listPtr)[i] = c.name().toUpper();
                    refresh();
                }
            });
            grid->addWidget(b, i / 4, i % 4);
        }
        connect(resetBtn, &QPushButton::clicked, this, [listPtr, defaults, refresh]() {
            *listPtr = defaults;
            refresh();
        });
        refresh();
        cardLay->addLayout(grid);
    };

    makePaletteCard("Pen Palette — Dark Mode (8 swatches)", penPaletteDark, defaultPenDark, "penPalDark");
    makePaletteCard("Pen Palette — Light Mode (8 swatches)", penPaletteLight, defaultPenLight, "penPalLight");
    makePaletteCard("Highlighter Palette (6 swatches)", hlPalette, defaultHlList, "hlPal");
    palLay->addStretch();

    // --- Page 4: Tablet & Pen ---
    auto* tabPage = new QWidget();
    auto* tabLay = new QVBoxLayout(tabPage);
    tabLay->setContentsMargins(0, 0, 0, 0);
    tabLay->setSpacing(12);
    makeHeader("Tablet & Pen", "Configure detected graphics tablet express buttons and stylus barrel buttons.", tabLay);

    auto* statusCard = new QFrame();
    statusCard->setObjectName("tabletStatusCard");
    statusCard->setStyleSheet(QString("QFrame#tabletStatusCard { background: %1; border: 1px solid %2; border-radius: 12px; }")
                                  .arg(cardBg, border));
    auto* statusRow = new QHBoxLayout(statusCard);
    statusRow->setContentsMargins(16, 12, 16, 12);
    statusRow->setSpacing(10);
    auto* statusCol = new QVBoxLayout();
    statusCol->setSpacing(2);
    tabTitleLbl_ = new QLabel();
    tabTitleLbl_->setObjectName("tabletTitleLabel");
    tabTitleLbl_->setStyleSheet("font-size: 14px; font-weight: 700;");
    tabSubLbl_ = new QLabel();
    tabSubLbl_->setObjectName("tabletCountsLabel");
    tabSubLbl_->setStyleSheet(QString("font-size: 12px; color: %1;").arg(muted));
    statusCol->addWidget(tabTitleLbl_);
    statusCol->addWidget(tabSubLbl_);
    auto* refreshTabBtn = new QPushButton("Refresh");
    refreshTabBtn->setObjectName("tabletRefreshBtn");
    refreshTabBtn->setFixedWidth(92);
    statusRow->addLayout(statusCol, 1);
    statusRow->addWidget(refreshTabBtn);
    tabLay->addWidget(statusCard);

    tabletControlsBox_ = new QWidget();
    tabletControlsBox_->setObjectName("tabletControlsBox");
    auto* tcLay = new QVBoxLayout(tabletControlsBox_);
    tcLay->setContentsMargins(0, 4, 0, 0);
    tcLay->setSpacing(10);

    tabletOverrideCheck_ = new QCheckBox("Let Slate control tablet and pen buttons (uncheck to leave control to your tablet driver)");
    tabletOverrideCheck_->setObjectName("tabletOverrideCheck");
    tabletOverrideCheck_->setChecked(prefs_.value("tablet_override_enabled", true).toBool());
    tcLay->addWidget(tabletOverrideCheck_);

    tabletMapBox_ = new QWidget();
    tabletMapBox_->setObjectName("tabletMappingBox");
    auto* mapScroll = new QScrollArea();
    mapScroll->setWidgetResizable(true);
    mapScroll->setFrameShape(QFrame::NoFrame);
    mapScroll->setStyleSheet("QScrollArea { background: transparent; border: none; } QWidget#tabletMappingBox { background: transparent; }");
    tabletMapLay_ = new QVBoxLayout(tabletMapBox_);
    tabletMapLay_->setContentsMargins(0, 4, 8, 4);
    tabletMapLay_->setSpacing(10);
    mapScroll->setWidget(tabletMapBox_);
    tcLay->addWidget(mapScroll, 1);
    tabLay->addWidget(tabletControlsBox_, 1);

    penActions_ = prefs_.value("pen_btn_actions", defaultPenButtonActions()).toStringList();
    penModes_ = prefs_.value("pen_btn_modes", QStringList{"hold", "hold", "hold"}).toStringList();
    penActivations_ = prefs_.value("pen_btn_activations", QStringList{"nib", "hover", "nib"}).toStringList();
    padActions_ = prefs_.value("tablet_btn_actions", defaultTabletButtonActions()).toStringList();
    padModes_ = prefs_.value("tablet_btn_modes", QStringList{}).toStringList();
    padKeySigs_ = prefs_.value("tablet_btn_key_sigs", QStringList{}).toStringList();

    padCaptureWatcher_ = new TabletPadWatcher(this);
    connect(padCaptureWatcher_, &TabletPadWatcher::padKeyCaptured, this, [this](const QString& sig, const QString& label) {
        if (capturingPadIdx_ < 0 || capturingPadIdx_ >= padBindBtns_.size()) return;
        while (padKeySigs_.size() <= capturingPadIdx_) padKeySigs_.append(QString());
        padKeySigs_[capturingPadIdx_] = sig;
        if (auto* btn = padBindBtns_[capturingPadIdx_]) {
            btn->setText(label.isEmpty() ? "Auto" : label);
            btn->setChecked(false);
        }
        capturingPadIdx_ = -1;
    });

    populateTabletUi(initialTablet);

    connect(tabletOverrideCheck_, &QCheckBox::toggled, this, [this](bool) {
        syncTabletMappingEnabled();
    });
    connect(refreshTabBtn, &QPushButton::clicked, this, [this]() {
        commitTabletCombosToLists();
        populateTabletUi(detectGraphicsTablet());
    });

    auto wrapScroll = [](QWidget* page, const QString& objName) {
        page->setObjectName(objName);
        if (auto* l = page->layout()) l->setContentsMargins(0, 2, 10, 6);
        auto* sc = new QScrollArea();
        sc->setWidgetResizable(true);
        sc->setFrameShape(QFrame::NoFrame);
        sc->setStyleSheet(QString("QScrollArea { background: transparent; border: none; } QWidget#%1 { background: transparent; }").arg(objName));
        sc->setWidget(page);
        return sc;
    };
    stack->addWidget(wrapScroll(docPage, "docPageBody"));
    stack->addWidget(wrapScroll(appPage, "appPageBody"));
    stack->addWidget(wrapScroll(drawPage, "drawPageBody"));
    stack->addWidget(wrapScroll(palPage, "palPageBody"));
    stack->addWidget(tabPage);

    right->addWidget(stack, 1);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel");
    auto* applyBtn = new QPushButton("Apply");
    applyBtn->setStyleSheet(QString("background: %1; color: #FFFFFF; border: none; font-weight: 600;").arg(acc));
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(applyBtn);
    right->addLayout(btnRow);
    root->addLayout(right, 1);

    connect(nav, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(applyBtn, &QPushButton::clicked, this, [
        this, layoutCombo, sizeCombo, defWSpin, defHSpin, orientCombo, patCombo,
        spacingSlider, opSlider, chosenBgDark, chosenBgLight, chosenPatColor,
        bordersCheck, savePromptCheck, autoSaveCheck, allowPdfPanCheck,
        penWSlider, hlWSlider, erSlider, eraserModeCombo, laserSlider,
        pressureCheck, tiltCheck, smoothCheck, stabSlider, pressureCurveCombo,
        predCheck, shapeSnapCheck, hlSnapCheck, eraserPreviewCheck, autoSelectImgCheck,
        switchTabOnSendCheck, themeCombo, dockPos, propsModeCombo, propsPosCombo,
        cursorCombo, showZoom, showScroll, showFavBar, tabModeCombo, startMaxCheck,
        chosenAccent, penPaletteDark, penPaletteLight, hlPalette, accentBtns,
        bgDarkBtns, bgLightBtns, patColorBtns
    ]() {
        prefs_["default_layout"] = layoutCombo->currentData().toString();
        const QString chosenSz = sizeCombo->currentData().toString();
        prefs_["default_page_size"] = (chosenSz == "Custom")
                                         ? QString("Custom:%1x%2").arg(defWSpin->value()).arg(defHSpin->value())
                                         : chosenSz;
        prefs_["default_orientation"] = orientCombo->currentData().toString();
        prefs_["default_pattern"] = patCombo->currentData().toString();
        prefs_["default_grid_spacing"] = spacingSlider->value();
        prefs_["default_grid_opacity"] = opSlider->value() / 100.0;
        prefs_["default_bg_color_dark"] = *chosenBgDark;
        prefs_["default_bg_color_light"] = *chosenBgLight;
        prefs_["default_pattern_color"] = *chosenPatColor;
        prefs_["show_page_borders"] = bordersCheck->isChecked();
        prefs_["prompt_save_on_close"] = savePromptCheck->isChecked();
        prefs_["auto_save"] = autoSaveCheck->isChecked();
        prefs_["allow_pdf_only_pan_x"] = allowPdfPanCheck->isChecked();
        prefs_["default_pen_width"] = penWSlider->value();
        prefs_["default_highlighter_width"] = hlWSlider->value();
        prefs_["default_eraser_radius"] = erSlider->value();
        prefs_["eraser_mode"] = eraserModeCombo->currentData().toString();
        prefs_["laser_fade_ms"] = laserSlider->value();
        prefs_["pressure_sensitivity"] = pressureCheck->isChecked();
        prefs_["tilt_sensitivity"] = tiltCheck->isChecked();
        prefs_["smooth_ink"] = smoothCheck->isChecked();
        prefs_["stroke_stabilizer"] = stabSlider->value();
        prefs_["pressure_curve"] = pressureCurveCombo->currentData().toDouble();
        prefs_["ink_prediction"] = predCheck->isChecked();
        prefs_["shape_snap"] = shapeSnapCheck->isChecked();
        prefs_["highlighter_snap"] = hlSnapCheck->isChecked();
        prefs_["eraser_fade_preview"] = eraserPreviewCheck->isChecked();
        prefs_["auto_select_image"] = autoSelectImgCheck->isChecked();
        prefs_["switch_tab_on_send"] = switchTabOnSendCheck->isChecked();
        prefs_["tab_bar_mode"] = tabModeCombo->currentData().toString();
        commitTabletCombosToLists();
        prefs_["tablet_override_enabled"] = tabletOverrideCheck_->isChecked();
        prefs_["pen_btn_actions"] = penActions_;
        prefs_["pen_btn_modes"] = penModes_;
        prefs_["pen_btn_activations"] = penActivations_;
        prefs_["tablet_btn_actions"] = padActions_;
        prefs_["tablet_btn_modes"] = padModes_;
        prefs_["tablet_btn_key_sigs"] = padKeySigs_;
        prefs_["theme"] = themeCombo->currentData().toString();
        const QString mPos = dockPos->currentData().toString();
        const QString pMode = propsModeCombo->currentData().toString();
        QString pPos = propsPosCombo->currentData().toString();
        if (pPos == mPos) pPos = oppositeEdge(mPos);
        prefs_["toolbar_pos"] = mPos;
        prefs_["tool_props_mode"] = pMode;
        prefs_["tool_props_pos"] = pPos;
        prefs_["cursor_style"] = cursorCombo->currentData().toString();
        prefs_["show_zoom"] = showZoom->isChecked();
        prefs_["show_scrollbar"] = showScroll->isChecked();
        prefs_["show_favorites_bar"] = showFavBar->isChecked();
        prefs_["start_maximized"] = startMaxCheck->isChecked();
        prefs_["accent_color"] = *chosenAccent;
        prefs_["pen_palette_dark"] = *penPaletteDark;
        prefs_["pen_palette_light"] = *penPaletteLight;
        prefs_["highlighter_palette"] = *hlPalette;
        delete chosenBgDark;
        delete chosenBgLight;
        delete bgDarkBtns;
        delete bgLightBtns;
        delete chosenPatColor;
        delete patColorBtns;
        delete chosenAccent;
        delete accentBtns;
        delete penPaletteDark;
        delete penPaletteLight;
        delete hlPalette;
        accept();
    });
    connect(this, &QDialog::rejected, this, [chosenBgDark, chosenBgLight, bgDarkBtns, bgLightBtns, chosenPatColor, patColorBtns, chosenAccent, accentBtns, penPaletteDark, penPaletteLight, hlPalette]() {
        delete chosenBgDark;
        delete chosenBgLight;
        delete bgDarkBtns;
        delete bgLightBtns;
        delete chosenPatColor;
        delete patColorBtns;
        delete chosenAccent;
        delete accentBtns;
        delete penPaletteDark;
        delete penPaletteLight;
        delete hlPalette;
    });
}

static bool isToolActionKey(const QString& key) {
    for (const auto& d : tabletActionDefs()) {
        if (d.key == key) return d.isHoldTool;
    }
    return false;
}

static void clearLayoutItems(QLayout* l) {
    if (!l) return;
    if (auto* fl = qobject_cast<QFormLayout*>(l)) {
        while (fl->rowCount() > 0) fl->removeRow(0);
        return;
    }
    while (QLayoutItem* item = l->takeAt(0)) {
        if (QLayout* sub = item->layout()) {
            clearLayoutItems(sub);
            delete sub;
        } else {
            if (QWidget* w = item->widget()) {
                w->hide();
                w->deleteLater();
            }
            delete item;
        }
    }
}

void SlateSettingsDialog::syncTabletMappingEnabled() {
    if (tabletControlsBox_) tabletControlsBox_->setEnabled(tabletConnected_);
    if (tabletMapBox_ && tabletOverrideCheck_) {
        tabletMapBox_->setEnabled(tabletConnected_ && tabletOverrideCheck_->isChecked());
    }
}

void SlateSettingsDialog::commitTabletCombosToLists() {
    for (int i = 0; i < penCombos_.size(); ++i) {
        while (penActions_.size() <= i) penActions_.append("none");
        while (penModes_.size() <= i) penModes_.append("hold");
        while (penActivations_.size() <= i) penActivations_.append("nib");
        if (penCombos_[i]) penActions_[i] = penCombos_[i]->currentData().toString();
        if (i < penModeCombos_.size() && penModeCombos_[i]) {
            penModes_[i] = penModeCombos_[i]->currentData().toString();
        }
        if (i < penActCombos_.size() && penActCombos_[i]) {
            penActivations_[i] = penActCombos_[i]->currentData().toString();
        }
    }
    for (int i = 0; i < padCombos_.size(); ++i) {
        while (padActions_.size() <= i) padActions_.append("none");
        while (padModes_.size() <= i) padModes_.append("toggle");
        if (padCombos_[i]) padActions_[i] = padCombos_[i]->currentData().toString();
        if (i < padModeCombos_.size() && padModeCombos_[i]) {
            padModes_[i] = padModeCombos_[i]->currentData().toString();
        }
    }
}

void SlateSettingsDialog::populateTabletUi(const TabletDeviceInfo& tinfo) {
    if (!tabletMapLay_) return;
    tabletConnected_ = tinfo.connected;
    clearLayoutItems(tabletMapLay_);
    penCombos_.clear();
    penModeCombos_.clear();
    penActCombos_.clear();
    padCombos_.clear();
    padModeCombos_.clear();
    padBindBtns_.clear();
    capturingPadIdx_ = -1;
    if (padCaptureWatcher_) {
        padCaptureWatcher_->setEnabled(tinfo.connected && tinfo.hasVirtualPadKeyboard, tinfo.eventNodes);
    }

    const QString muted = theme_.textMuted.name();
    if (tinfo.connected) {
        tabTitleLbl_->setText(QString("Connected: %1").arg(tinfo.name));
        tabTitleLbl_->setStyleSheet("font-size: 14px; font-weight: 700; color: #10B981;");
        tabSubLbl_->setText(QString("Detected %1 tablet %2  ·  %3 pen %4")
                                .arg(tinfo.tabletButtonCount)
                                .arg(tinfo.tabletButtonCount == 1 ? "button" : "buttons")
                                .arg(tinfo.penButtonCount)
                                .arg(tinfo.penButtonCount == 1 ? "button" : "buttons"));
    } else {
        tabTitleLbl_->setText("No graphics tablet detected");
        tabTitleLbl_->setStyleSheet(QString("font-size: 14px; font-weight: 700; color: %1;").arg(muted));
        tabSubLbl_->setText("Connect a graphics tablet to activate tablet and pen button customization.");
    }

    auto makeButtonRow = [&](const QString& curAct, const QString& curMode, const QString& curActivation,
                             const QString& actObjName, const QString& modeObjName, const QString& activationObjName,
                             QVector<QComboBox*>& actVec, QVector<QComboBox*>& modeVec,
                             QVector<QComboBox*>* activationVec) -> QWidget* {
        auto* rowW = new QWidget();
        auto* hl = new QHBoxLayout(rowW);
        hl->setContentsMargins(0, 0, 0, 0);
        hl->setSpacing(8);

        auto* actCb = new QComboBox();
        actCb->setObjectName(actObjName);
        actCb->setStyleSheet("QComboBox { min-width: 145px; }");
        int selIdx = 0;
        const auto& defs = tabletActionDefs();
        for (int i = 0; i < defs.size(); ++i) {
            actCb->addItem(defs[i].label, defs[i].key);
            if (defs[i].key == curAct) selIdx = i;
        }
        actCb->setCurrentIndex(selIdx);

        auto* modeCb = new QComboBox();
        modeCb->setObjectName(modeObjName);
        modeCb->setStyleSheet("QComboBox { min-width: 130px; }");
        modeCb->addItem("Temporary (Hold)", "hold");
        modeCb->addItem("Toggle (Press)", "toggle");
        modeCb->setCurrentIndex(curMode == "toggle" ? 1 : 0);
        modeCb->setVisible(isToolActionKey(actCb->currentData().toString()));

        QComboBox* activationCb = nullptr;
        if (activationVec) {
            activationCb = new QComboBox();
            activationCb->setObjectName(activationObjName);
            activationCb->setStyleSheet("QComboBox { min-width: 120px; }");
            activationCb->addItem("Nib Down Only", "nib");
            activationCb->addItem("Hover & Nib", "hover");
            activationCb->setCurrentIndex(curActivation == "hover" ? 1 : 0);
            activationCb->setVisible(isToolActionKey(actCb->currentData().toString()));
        }

        connect(actCb, QOverload<int>::of(&QComboBox::currentIndexChanged), modeCb, [actCb, modeCb, activationCb](int) {
            const bool isTool = isToolActionKey(actCb->currentData().toString());
            modeCb->setVisible(isTool);
            if (activationCb) activationCb->setVisible(isTool);
        });

        hl->addWidget(actCb, 1);
        hl->addWidget(modeCb);
        if (activationCb) {
            hl->addWidget(activationCb);
            activationVec->append(activationCb);
        }
        actVec.append(actCb);
        modeVec.append(modeCb);
        return rowW;
    };

    auto* penHdr = new QLabel("Pen / Stylus Buttons");
    penHdr->setStyleSheet("font-size: 13px; font-weight: 700; margin-top: 2px;");
    tabletMapLay_->addWidget(penHdr);
    const int penCount = tinfo.connected ? tinfo.penButtonCount : 2;
    if (tinfo.connected && penCount == 0) {
        auto* noneLbl = new QLabel("No pen buttons reported on this stylus.");
        noneLbl->setStyleSheet(QString("color: %1; font-size: 12px;").arg(muted));
        tabletMapLay_->addWidget(noneLbl);
    } else {
        auto* penForm = new QFormLayout();
        penForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        penForm->setHorizontalSpacing(18);
        penForm->setVerticalSpacing(8);
        const QStringList defPen = defaultPenButtonActions();
        for (int i = 0; i < penCount; ++i) {
            const QString curAct = (i < penActions_.size()) ? penActions_[i] : defPen.value(i, "none");
            const QString curMode = (i < penModes_.size()) ? penModes_[i] : QStringLiteral("hold");
            const QString defActMode = (curAct == "pan") ? QStringLiteral("hover") : QStringLiteral("nib");
            const QString curActivation = (i < penActivations_.size()) ? penActivations_[i] : defActMode;
            penForm->addRow(QString("Pen Button %1").arg(i + 1),
                            makeButtonRow(curAct, curMode, curActivation,
                                          QString("penBtnCombo_%1").arg(i),
                                          QString("penBtnMode_%1").arg(i),
                                          QString("penBtnAct_%1").arg(i),
                                          penCombos_, penModeCombos_, &penActCombos_));
        }
        tabletMapLay_->addLayout(penForm);
    }

    auto* padHdr = new QLabel("Tablet Express Buttons");
    padHdr->setStyleSheet("font-size: 13px; font-weight: 700; margin-top: 8px;");
    tabletMapLay_->addWidget(padHdr);
    const int padCount = tinfo.connected ? tinfo.tabletButtonCount : 4;
    if (tinfo.connected && padCount == 0) {
        auto* noneLbl = new QLabel("No express buttons detected on this tablet.");
        noneLbl->setStyleSheet(QString("color: %1; font-size: 12px;").arg(muted));
        tabletMapLay_->addWidget(noneLbl);
    } else {
        auto* padForm = new QFormLayout();
        padForm->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        padForm->setHorizontalSpacing(18);
        padForm->setVerticalSpacing(8);
        const QStringList defPad = defaultTabletButtonActions();
        for (int i = 0; i < padCount; ++i) {
            const QString curAct = (i < padActions_.size()) ? padActions_[i] : defPad.value(i, "none");
            const QString curMode = (i < padModes_.size()) ? padModes_[i] : QStringLiteral("toggle");
            QWidget* rowW = makeButtonRow(curAct, curMode, QString(),
                                          QString("tabletBtnCombo_%1").arg(i),
                                          QString("tabletBtnMode_%1").arg(i),
                                          QString(),
                                          padCombos_, padModeCombos_, nullptr);
            if (tinfo.hasVirtualPadKeyboard || (i < padKeySigs_.size() && !padKeySigs_[i].isEmpty())) {
                const QString sig = (i < padKeySigs_.size()) ? padKeySigs_[i] : QString();
                const QString lbl = sig.isEmpty() ? QStringLiteral("Bind Key") : humanEvdevKeyLabel(sig);
                auto* bindBtn = new QPushButton(lbl.isEmpty() ? QStringLiteral("Bind Key") : lbl);
                bindBtn->setObjectName(QString("tabletPadBind_%1").arg(i));
                bindBtn->setCheckable(true);
                bindBtn->setStyleSheet("QPushButton { min-width: 82px; padding: 5px 8px; }");
                bindBtn->setToolTip("Click, then press this physical tablet button to record its key shortcut");
                connect(bindBtn, &QPushButton::clicked, this, [this, i, bindBtn]() {
                    for (int j = 0; j < padBindBtns_.size(); ++j) {
                        if (j != i && padBindBtns_[j]) {
                            padBindBtns_[j]->setChecked(false);
                            const QString s = (j < padKeySigs_.size()) ? padKeySigs_[j] : QString();
                            padBindBtns_[j]->setText(s.isEmpty() ? QStringLiteral("Bind Key") : humanEvdevKeyLabel(s));
                        }
                    }
                    if (bindBtn->isChecked()) {
                        capturingPadIdx_ = i;
                        bindBtn->setText("Press key...");
                        if (padCaptureWatcher_) padCaptureWatcher_->startCapture();
                    } else {
                        capturingPadIdx_ = -1;
                        const QString s = (i < padKeySigs_.size()) ? padKeySigs_[i] : QString();
                        bindBtn->setText(s.isEmpty() ? QStringLiteral("Bind Key") : humanEvdevKeyLabel(s));
                        if (padCaptureWatcher_) padCaptureWatcher_->stopCapture();
                    }
                });
                if (auto* hl = qobject_cast<QHBoxLayout*>(rowW->layout())) {
                    hl->addWidget(bindBtn);
                }
                padBindBtns_.append(bindBtn);
            } else {
                padBindBtns_.append(nullptr);
            }
            padForm->addRow(QString("Tablet Button %1").arg(i + 1), rowW);
        }
        tabletMapLay_->addLayout(padForm);
    }
    tabletMapLay_->addStretch();
    syncTabletMappingEnabled();
}

}  // namespace slate
