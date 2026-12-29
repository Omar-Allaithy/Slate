#include "ui.h"
#include "settings_dialog.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

static void initSlateResources() {
    Q_INIT_RESOURCE(resources);
}

namespace slate {

static void clearLayoutRecursive(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QLayout* sub = item->layout()) {
            clearLayoutRecursive(sub);
            delete sub;
        } else if (QWidget* w = item->widget()) {
            w->hide();
            w->setParent(nullptr);
            w->deleteLater();
            delete item;
        } else {
            delete item;
        }
    }
}

FloatingCard::FloatingCard(const ThemePalette& theme, double radius, QWidget* parent)
    : QWidget(parent), theme_(theme), radius_(radius) {
    setAttribute(Qt::WA_TranslucentBackground, true);
}

void FloatingCard::setTheme(const ThemePalette& theme) {
    theme_ = theme;
    update();
}

void FloatingCard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    drawFloatingCard(p, QRectF(rect()), theme_, radius_);
}

SlateMainWindow::SlateMainWindow(QWidget* parent) : QMainWindow(parent) {
    initSlateResources();
    setWindowTitle("Slate");
    setWindowIcon(QIcon(":/icons/slate-whiteboard.svg"));
    resize(1320, 820);
    setMinimumSize(780, 520);

    loadPrefs();
    theme = prefs.value("theme", "dark").toString() == "light" ? lightTheme() : darkTheme();
    theme = withAccent(theme, prefs.value("accent_color", "#3B82F6").toString());

    canvas = new SlateCanvas(theme, this);
    setCentralWidget(canvas);
    applyDocDefaultsToCanvas();

    vScroll_ = new QScrollBar(Qt::Vertical, this);
    vScroll_->setRange(0, 1000);
    vScroll_->hide();

    buildTopBars();
    buildToolBar();
    buildDrawer();
    buildBgPopover();
    buildImageBar();
    buildZoomBar();
    buildProgressPill();
    for (QWidget* card : QVector<QWidget*>{leftPill_, toolDock_, rightPill_, drawer_, bgPopover_, imageBar_, zoomPill_}) {
        if (card) card->installEventFilter(this);
    }
    padWatcher_ = new TabletPadWatcher(this);
    connect(padWatcher_, &TabletPadWatcher::tabletPadButtonEvent, this, [this](int idx, bool pressed) {
        if (!isActiveWindow()) return;
        if (!prefs.value("tablet_override_enabled", true).toBool()) return;
        const QStringList padActs = prefs.value("tablet_btn_actions", defaultTabletButtonActions()).toStringList();
        const QString act = (idx >= 0 && idx < padActs.size())
                                ? padActs[idx]
                                : defaultTabletButtonActions().value(idx, QStringLiteral("none"));
        const QStringList padModes = prefs.value("tablet_btn_modes", QStringList{}).toStringList();
        const QString mode = (idx >= 0 && idx < padModes.size()) ? padModes[idx] : QStringLiteral("toggle");
        const bool isTool = (act == "pen" || act == "highlighter" || act == "laser" ||
                             act == "eraser" || act == "select" || act == "pan" || act == "shape");
        if (isTool && mode == "hold") {
            canvas->setTemporaryTool(pressed ? act : QString());
            return;
        }
        if (!pressed) return;
        executeTabletAction(act, isTool && mode == "toggle");
    });
    connect(canvas, &SlateCanvas::tabletActionTriggered, this, &SlateMainWindow::executeTabletAction);

    // Connections
    connect(canvas, &SlateCanvas::canvasClicked, this, [this]() {
        if (bgPopoverOpen_) toggleBgPopover();
    });
    connect(canvas, &SlateCanvas::zoomChanged, this, [this](double z) {
        if (zoomLbl_) zoomLbl_->setText(QString("%1%").arg(qRound(z * 100.0)));
    });
    connect(canvas, &SlateCanvas::selectionChanged, this, [this](int count) {
        if (count > 0) {
            rebuildImageBar();
            imageBar_->show();
            imageBar_->raise();
        } else {
            imageBar_->hide();
        }
        relayout();
    });
    connect(canvas, &SlateCanvas::imageInserted, this, [this]() {
        syncToolButtons();
        closeDrawer();
    });
    connect(canvas, &SlateCanvas::temporaryToolChanged, this, [this](const QString& key) {
        tempToolHighlight_ = key;
        syncToolButtons();
    });
    connect(canvas, &SlateCanvas::boardModified, this, [this]() {
        markDirty(true);
    });
    connect(canvas, &SlateCanvas::scrollChanged, this, &SlateMainWindow::syncScrollBar);
    connect(canvas, &SlateCanvas::pdfPagesChanged, this, [this](int cur, int total) {
        updatePageHud(cur, total);
        if (bgPopoverOpen_) QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
    });
    connect(canvas, &SlateCanvas::asyncTaskStarted, this, [this](const QString& label) {
        if (!progressPill_ || !progressLbl_) return;
        progressLbl_->setText(label);
        progressPill_->adjustSize();
        progressPill_->show();
        progressPill_->raise();
        relayout();
    });
    connect(canvas, &SlateCanvas::importProgress, this, [this](int cur, int total) {
        if (!progressPill_ || !progressLbl_ || !progressPill_->isVisible()) return;
        progressLbl_->setText(QString("Loading PDF (%1 / %2)...").arg(cur).arg(total));
        progressPill_->adjustSize();
        relayout();
    });
    connect(canvas, &SlateCanvas::asyncTaskFinished, this, [this](bool ok, const QString& msg) {
        if (progressPill_) progressPill_->hide();
        syncScrollBar();
        if (!ok && !msg.isEmpty() && msg != "Cancelled") {
            QMessageBox::warning(this, "PDF Import Failed", msg);
        }
    });
    connect(canvas, &SlateCanvas::inlineEditActive, this, [this](bool active) {
        for (auto* sc : canvasShortcuts_) {
            if (sc) sc->setEnabled(!active);
        }
    });
    connect(vScroll_, &QScrollBar::valueChanged, this, [this](int val) {
        if (syncingScroll_) return;
        const bool paged = canvas->isPagedMode() || (canvas->hasPdf() && !canvas->pageOffsets.isEmpty());
        if (!paged) return;
        double totalH = 1000.0;
        if (canvas->hasPdf() && !canvas->pageOffsets.isEmpty()) {
            totalH = canvas->pageOffsets.last() + 600.0;
        } else {
            totalH = canvas->getPageRects().last().bottom() + 200.0;
        }
        const double targetY = 86.0 - (val / 1000.0) * totalH * canvas->zoom;
        syncingScroll_ = true;
        canvas->scrollBy(0.0, targetY - canvas->offset.y());
        syncingScroll_ = false;
    });

    // Shortcuts
    auto bindKey = [this](const QString& seq, auto fn, bool pauseOnTextEdit = false) {
        auto* sc = new QShortcut(QKeySequence(seq), this);
        connect(sc, &QShortcut::activated, this, fn);
        if (pauseOnTextEdit) canvasShortcuts_.append(sc);
        return sc;
    };
    bindKey("S", [this]() { selectTool("select", false); }, true);
    bindKey("V", [this]() { selectTool("select", false); }, true);
    bindKey("M", [this]() { selectTool("pan", false); }, true);
    bindKey("P", [this]() { selectTool("pen", false); }, true);
    bindKey("H", [this]() { selectTool("highlighter", false); }, true);
    bindKey("K", [this]() { selectTool("laser", false); }, true);
    bindKey("E", [this]() { selectTool("eraser", false); }, true);
    bindKey("R", [this]() { selectTool("shape", false); }, true);
    bindKey("O", [this]() { canvas->shapeType = "ellipse"; selectTool("shape", false); }, true);
    bindKey("D", [this]() { canvas->shapeType = "diamond"; selectTool("shape", false); }, true);
    bindKey("L", [this]() { canvas->shapeType = "line"; selectTool("shape", false); }, true);
    bindKey("A", [this]() { canvas->shapeType = "arrow"; selectTool("shape", false); }, true);
    bindKey("N", [this]() { selectTool("note", false); }, true);
    bindKey("T", [this]() { selectTool("text", false); }, true);
    bindKey("I", [this]() { actionInsertImage(); }, true);
    for (int i = 0; i < 8; ++i) {
        bindKey(QString::number(i + 1), [this, i]() { selectPaletteColorIndex(i); }, true);
    }
    bindKey("Ctrl+A", [this]() {
        canvas->selectAll();
        syncToolButtons();
    }, true);
    bindKey("Escape", [this]() {
        if (drawerOpen_) closeDrawer();
        if (bgPopoverOpen_) toggleBgPopover();
        canvas->cancelActiveOrSelection();
    }, true);
    bindKey("Delete", [this]() { canvas->deleteSelected(); }, true);
    bindKey("Backspace", [this]() { canvas->deleteSelected(); }, true);
    bindKey("Ctrl+Z", [this]() { canvas->undo(); }, true);
    bindKey("Ctrl+Shift+Z", [this]() { canvas->redo(); }, true);
    bindKey("Ctrl+Y", [this]() { canvas->redo(); }, true);
    bindKey("Ctrl+S", [this]() { actionSaveBoard(false); });
    bindKey("Ctrl+Shift+S", [this]() { actionSaveBoard(true); });
    bindKey("Ctrl+O", [this]() { actionOpenBoard(); });
    bindKey("Ctrl+E", [this]() { actionExportPdf(); });
    bindKey("Ctrl+C", [this]() { canvas->copySelected(); }, true);
    bindKey("Ctrl+X", [this]() {
        canvas->copySelected();
        canvas->deleteSelected();
    }, true);
    bindKey("Ctrl+D", [this]() { canvas->duplicateSelected(); }, true);
    bindKey("Ctrl+V", [this]() {
        if (canvas->hasInternalClipboard()) {
            canvas->pasteClipboard();
            syncToolButtons();
            return;
        }
        const auto* md = QApplication::clipboard()->mimeData();
        if (md && md->hasImage()) {
            const QImage img = qvariant_cast<QImage>(md->imageData());
            if (!img.isNull()) {
                QByteArray bytes;
                QBuffer buf(&bytes);
                buf.open(QIODevice::WriteOnly);
                img.save(&buf, "PNG");
                canvas->insertImageBytes(bytes);
            }
        }
    });
    bindKey("Alt+Z", [this]() { setZenMode(!zenMode_); });
    bindKey("F11", [this]() { isFullScreen() ? showNormal() : showFullScreen(); });

    applyTheme(false);
    canvas->resetView();
    canvas->updateToolCursor();
    relayout();
}

void SlateMainWindow::loadPrefs() {
    QSettings qs("Slate", "SlateWhiteboard");
    prefs["theme"] = qs.value("theme", "dark");
    prefs["accent_color"] = qs.value("accent_color", "#3B82F6");
    prefs["toolbar_pos"] = qs.value("toolbar_pos", "top");
    prefs["cursor_style"] = qs.value("cursor_style", "crosshair");
    prefs["show_zoom"] = qs.value("show_zoom", true);
    prefs["show_scrollbar"] = qs.value("show_scrollbar", true);
    prefs["prompt_save_on_close"] = qs.value("prompt_save_on_close", true);
    prefs["default_pen_width"] = qs.value("default_pen_width", 4);
    prefs["default_highlighter_width"] = qs.value("default_highlighter_width", 36);
    prefs["default_eraser_radius"] = qs.value("default_eraser_radius", 24);
    prefs["eraser_mode"] = qs.value("eraser_mode", "whole");
    prefs["laser_fade_ms"] = qs.value("laser_fade_ms", 650);
    prefs["pressure_sensitivity"] = qs.value("pressure_sensitivity", true);
    prefs["smooth_ink"] = qs.value("smooth_ink", true);
    prefs["shape_snap"] = qs.value("shape_snap", true);
    prefs["eraser_fade_preview"] = qs.value("eraser_fade_preview", true);
    prefs["auto_select_image"] = qs.value("auto_select_image", true);
    prefs["tablet_override_enabled"] = qs.value("tablet_override_enabled", true);
    prefs["pen_btn_actions"] = qs.value("pen_btn_actions", defaultPenButtonActions());
    prefs["pen_btn_modes"] = qs.value("pen_btn_modes", QStringList{"hold", "hold", "hold"});
    prefs["pen_btn_activations"] = qs.value("pen_btn_activations", QStringList{"nib", "hover", "nib"});
    prefs["tablet_btn_actions"] = qs.value("tablet_btn_actions", defaultTabletButtonActions());
    prefs["tablet_btn_modes"] = qs.value("tablet_btn_modes", QStringList{});
    prefs["tablet_btn_key_sigs"] = qs.value("tablet_btn_key_sigs", QStringList{});
    prefs["default_mode"] = qs.value("default_mode", "board");
    prefs["default_layout"] = qs.value("default_layout", "infinite");
    prefs["default_page_size"] = qs.value("default_page_size", "A4");
    prefs["default_orientation"] = qs.value("default_orientation", "portrait");
    prefs["default_pattern"] = qs.value("default_pattern", "dots");
    prefs["default_grid_spacing"] = qs.value("default_grid_spacing", 32);
    prefs["default_grid_opacity"] = qs.value("default_grid_opacity", 0.22);
    const QString legacyBg = qs.contains("default_bg_color") ? qs.value("default_bg_color").toString() : QString();
    const bool legacyIsDarkBg = !legacyBg.isEmpty() && QColor(legacyBg).isValid() && QColor(legacyBg).lightness() < 128;
    const QString defDarkBg = darkTheme().defaultCanvasBg.name();
    const QString defLightBg = lightTheme().defaultCanvasBg.name();
    prefs["default_bg_color_dark"] = qs.contains("default_bg_color_dark")
        ? qs.value("default_bg_color_dark").toString()
        : (legacyIsDarkBg ? legacyBg : defDarkBg);
    prefs["default_bg_color_light"] = qs.contains("default_bg_color_light")
        ? qs.value("default_bg_color_light").toString()
        : (!legacyBg.isEmpty() && QColor(legacyBg).isValid() && !legacyIsDarkBg ? legacyBg : defLightBg);
    prefs["show_page_borders"] = qs.value("show_page_borders", true);
    if (qs.contains("default_pen_color")) prefs["default_pen_color"] = qs.value("default_pen_color");
    prefs["default_highlighter_color"] = qs.value("default_highlighter_color", "#FDE047");
    auto toStringList = [](const QVector<QString>& vec) {
        QStringList l;
        for (const auto& s : vec) l << s;
        return l;
    };
    const bool savedIsLight = (prefs["theme"].toString() == "light");
    const QStringList legacyPenPal = qs.contains("pen_palette") ? qs.value("pen_palette").toStringList() : QStringList{};
    prefs["pen_palette_dark"] = qs.contains("pen_palette_dark")
        ? qs.value("pen_palette_dark").toStringList()
        : (!savedIsLight && legacyPenPal.size() == 8 ? legacyPenPal : toStringList(penSwatchesDark()));
    prefs["pen_palette_light"] = qs.contains("pen_palette_light")
        ? qs.value("pen_palette_light").toStringList()
        : (savedIsLight && legacyPenPal.size() == 8 ? legacyPenPal : toStringList(penSwatchesLight()));
    if (qs.contains("highlighter_palette")) prefs["highlighter_palette"] = qs.value("highlighter_palette");
}

void SlateMainWindow::savePrefs() {
    QSettings qs("Slate", "SlateWhiteboard");
    for (auto it = prefs.cbegin(); it != prefs.cend(); ++it) {
        qs.setValue(it.key(), it.value());
    }
}

void SlateMainWindow::applyDocDefaultsToCanvas() {
    canvas->mode = prefs.value("default_mode", "board").toString();
    canvas->layoutMode = prefs.value("default_layout", "infinite").toString();
    canvas->pageSize = prefs.value("default_page_size", "A4").toString();
    canvas->pageOrientation = prefs.value("default_orientation", "portrait").toString();
    canvas->bgPattern = prefs.value("default_pattern", "dots").toString();
    canvas->gridSpacing = prefs.value("default_grid_spacing", 32).toInt();
    canvas->gridOpacity = prefs.value("default_grid_opacity", 0.22).toDouble();
    const QString bgKey = theme.isDark ? "default_bg_color_dark" : "default_bg_color_light";
    if (prefs.contains(bgKey)) {
        const QColor c(prefs.value(bgKey).toString());
        canvas->bgColor = c.isValid() ? c : theme.defaultCanvasBg;
    } else {
        canvas->bgColor = theme.defaultCanvasBg;
    }
    canvas->showPageBorders = prefs.value("show_page_borders", true).toBool();
    canvas->highlighterColor = prefs.value("default_highlighter_color", "#FDE047").toString();
    canvas->strokeColor = prefs.contains("default_pen_color")
        ? prefs.value("default_pen_color").toString()
        : (theme.isDark ? QStringLiteral("#F8FAFC") : QStringLiteral("#0F172A"));
    canvas->strokeWidth = prefs.value("default_pen_width", 4).toDouble();
    canvas->highlighterWidth = prefs.value("default_highlighter_width", 36).toDouble();
    canvas->eraserRadius = prefs.value("default_eraser_radius", 24).toDouble();
    canvas->eraserMode = prefs.value("eraser_mode", "whole").toString();
    canvas->laserFadeMs = prefs.value("laser_fade_ms", 650).toInt();
    canvas->pressureSensitivity = prefs.value("pressure_sensitivity", true).toBool();
    canvas->smoothInk = prefs.value("smooth_ink", true).toBool();
    canvas->shapeSnap = prefs.value("shape_snap", true).toBool();
    canvas->eraserFadePreview = prefs.value("eraser_fade_preview", true).toBool();
    canvas->autoSelectImage = prefs.value("auto_select_image", true).toBool();
    canvas->tabletOverrideEnabled = prefs.value("tablet_override_enabled", true).toBool();
    canvas->penBtnActions = prefs.value("pen_btn_actions", defaultPenButtonActions()).toStringList();
    canvas->penBtnModes = prefs.value("pen_btn_modes", QStringList{"hold", "hold", "hold"}).toStringList();
    canvas->penBtnActivations = prefs.value("pen_btn_activations", QStringList{"nib", "hover", "nib"}).toStringList();
    canvas->cursorStyle = prefs.value("cursor_style", "crosshair").toString();
    canvas->updateToolCursor();
    updatePageHud(canvas->currentPageIdx,
                  canvas->hasPdf() ? static_cast<int>(canvas->pageOffsets.size()) : (canvas->isPagedMode() ? canvas->pageCount : 0));
}

void SlateMainWindow::applyTheme(bool updateCanvasBg) {
    theme = prefs.value("theme", "dark").toString() == "light" ? lightTheme() : darkTheme();
    theme = withAccent(theme, prefs.value("accent_color", "#3B82F6").toString());

    for (auto* card : {leftPill_, toolDock_, rightPill_, drawer_, bgPopover_, imageBar_, zoomPill_, progressPill_}) {
        if (card) card->setTheme(theme);
    }
    canvas->setTheme(theme, updateCanvasBg);
    canvas->cursorStyle = prefs.value("cursor_style", "crosshair").toString();
    canvas->eraserMode = prefs.value("eraser_mode", "whole").toString();
    canvas->laserFadeMs = prefs.value("laser_fade_ms", 650).toInt();
    canvas->pressureSensitivity = prefs.value("pressure_sensitivity", true).toBool();
    canvas->smoothInk = prefs.value("smooth_ink", true).toBool();
    canvas->shapeSnap = prefs.value("shape_snap", true).toBool();
    canvas->eraserFadePreview = prefs.value("eraser_fade_preview", true).toBool();
    canvas->autoSelectImage = prefs.value("auto_select_image", true).toBool();
    canvas->tabletOverrideEnabled = prefs.value("tablet_override_enabled", true).toBool();
    canvas->penBtnActions = prefs.value("pen_btn_actions", defaultPenButtonActions()).toStringList();
    canvas->penBtnModes = prefs.value("pen_btn_modes", QStringList{"hold", "hold", "hold"}).toStringList();
    canvas->penBtnActivations = prefs.value("pen_btn_activations", QStringList{"nib", "hover", "nib"}).toStringList();
    canvas->updateToolCursor();
    syncTabletWatcher();

    const QString fg = theme.text.name();
    const QString hov = theme.hoverBg.name(QColor::HexArgb);
    const QString acc = theme.accent.name();
    const QString trackBg = theme.isDark ? "rgba(255,255,255,44)" : "rgba(15,23,42,38)";
    const QString qss = QString(
        "QLabel { color: %1; background: transparent; }"
        "QToolButton { background: transparent; border: none; border-radius: 9px; padding: 5px; color: %1; }"
        "QToolButton:hover { background: %2; }"
        "QSlider::groove:horizontal { height: 5px; background: %3; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; background: %4; }"
        "QSlider::sub-page:horizontal { background: %4; border-radius: 2px; }"
    ).arg(fg, hov, trackBg, acc);
    for (auto* card : {leftPill_, rightPill_, zoomPill_, drawer_, imageBar_, progressPill_}) {
        if (card && card->styleSheet() != qss) card->setStyleSheet(qss);
    }
    if (bgPopover_) {
        const QString popBg = theme.isDark ? "#222530" : "#F8FAFC";
        const QString popBorder = theme.isDark ? "rgba(255,255,255,34)" : "rgba(15,23,42,32)";
        const QString popQss = QString(
            "QLabel { color: %1; background: transparent; }"
            "QCheckBox { color: %1; background: transparent; spacing: 7px; }"
            "QComboBox { background: %2; color: %1; border: 1px solid %3; border-radius: 7px; padding: 5px 10px; }"
            "QComboBox::drop-down { border: none; width: 20px; }"
            "QComboBox QAbstractItemView { background: %2; color: %1; border: 1px solid %3; selection-background-color: %4; selection-color: #FFFFFF; }"
            "QSlider::groove:horizontal { height: 5px; background: %5; border-radius: 2px; }"
            "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -5px 0; border-radius: 7px; background: %4; }"
            "QSlider::sub-page:horizontal { background: %4; border-radius: 2px; }"
        ).arg(fg, popBg, popBorder, acc, trackBg);
        if (bgPopover_->styleSheet() != popQss) bgPopover_->setStyleSheet(popQss);
    }

    if (themeBtn_) themeBtn_->setIcon(makeIcon(theme.isDark ? "sun" : "moon", theme.text, 19));
    if (bgBtn_) bgBtn_->setIcon(makeIcon("grid", theme.text, 19));
    if (auto* menuBtn = leftPill_->findChild<QToolButton*>()) {
        menuBtn->setIcon(makeIcon("menu", theme.text, 19));
    }
    const auto rBtns = rightPill_->findChildren<QToolButton*>();
    if (rBtns.size() >= 4) {
        rBtns[2]->setIcon(makeIcon("zen", theme.text, 19));
        rBtns[3]->setIcon(makeIcon("fullscreen", theme.text, 19));
    }
    const auto zBtns = zoomPill_->findChildren<QToolButton*>();
    if (zBtns.size() >= 2) {
        zBtns[0]->setIcon(makeIcon("minus", theme.text, 16));
        zBtns[1]->setIcon(makeIcon("plus", theme.text, 16));
    }
    if (pagePrevBtn_) pagePrevBtn_->setIcon(makeIcon("chevron_left", theme.text, 15));
    if (pageNextBtn_) pageNextBtn_->setIcon(makeIcon("chevron_right", theme.text, 15));
    if (pageSep_) pageSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    if (imageBar_ && imageBar_->isVisible()) rebuildImageBar();

    syncToolButtons();
    if (drawerOpen_) populateDrawer();
    if (bgPopoverOpen_) rebuildBgPopoverContent();
    relayout();
}

void SlateMainWindow::buildTopBars() {
    // Left pill: Menu | Slate
    leftPill_ = new FloatingCard(theme, 15.0, this);
    auto* ll = new QHBoxLayout(leftPill_);
    ll->setContentsMargins(10, 8, 14, 8);
    ll->setSpacing(6);
    auto* menuBtn = new QToolButton(leftPill_);
    menuBtn->setIcon(makeIcon("menu", theme.text, 19));
    menuBtn->setFixedSize(32, 32);
    menuBtn->setToolTip("Menu");
    connect(menuBtn, &QToolButton::clicked, this, &SlateMainWindow::showMenu);
    auto* brand = new QLabel("Slate", leftPill_);
    brand->setStyleSheet("font-size: 14px; font-weight: 700; padding-left: 2px;");
    ll->addWidget(menuBtn);
    ll->addWidget(brand);
    leftPill_->adjustSize();

    // Right pill: Background | Theme | Zen | Fullscreen
    rightPill_ = new FloatingCard(theme, 15.0, this);
    auto* rl = new QHBoxLayout(rightPill_);
    rl->setContentsMargins(10, 8, 10, 8);
    rl->setSpacing(4);

    bgBtn_ = new QToolButton(rightPill_);
    bgBtn_->setIcon(makeIcon("grid", theme.text, 19));
    bgBtn_->setFixedSize(32, 32);
    bgBtn_->setToolTip("Document & Background");
    connect(bgBtn_, &QToolButton::clicked, this, &SlateMainWindow::toggleBgPopover);

    themeBtn_ = new QToolButton(rightPill_);
    themeBtn_->setIcon(makeIcon(theme.isDark ? "sun" : "moon", theme.text, 19));
    themeBtn_->setFixedSize(32, 32);
    themeBtn_->setToolTip("Toggle Light/Dark Theme");
    connect(themeBtn_, &QToolButton::clicked, this, &SlateMainWindow::toggleTheme);

    auto* zenBtn = new QToolButton(rightPill_);
    zenBtn->setIcon(makeIcon("zen", theme.text, 19));
    zenBtn->setFixedSize(32, 32);
    zenBtn->setToolTip("Zen Mode (Alt+Z)");
    connect(zenBtn, &QToolButton::clicked, this, [this]() { setZenMode(!zenMode_); });

    auto* fsBtn = new QToolButton(rightPill_);
    fsBtn->setIcon(makeIcon("fullscreen", theme.text, 19));
    fsBtn->setFixedSize(32, 32);
    fsBtn->setToolTip("Fullscreen (F11)");
    connect(fsBtn, &QToolButton::clicked, this, [this]() { isFullScreen() ? showNormal() : showFullScreen(); });

    rl->addWidget(bgBtn_);
    rl->addWidget(themeBtn_);
    rl->addWidget(zenBtn);
    rl->addWidget(fsBtn);
    rightPill_->adjustSize();
}

void SlateMainWindow::buildToolBar() {
    toolDock_ = new FloatingCard(theme, 16.0, this);
    auto* lay = new QHBoxLayout(toolDock_);
    lay->setContentsMargins(12, 8, 12, 8);
    lay->setSpacing(4);

    const QVector<std::pair<QString, QString>> tools = {
        {"select", "Select (S)"}, {"pan", "Pan (M)"},
        {"|", ""},
        {"pen", "Pen (P)"}, {"highlighter", "Highlighter (H)"}, {"laser", "Laser Pointer (K)"},
        {"shape", "Shapes (R)"}, {"eraser", "Eraser (E)"},
        {"|", ""},
        {"note", "Sticky Note (N)"}, {"text", "Text (T)"}, {"image", "Insert Image (I)"},
        {"|", ""},
        {"undo", "Undo (Ctrl+Z)"}, {"redo", "Redo (Ctrl+Shift+Z)"},
    };

    for (const auto& pair : tools) {
        if (pair.first == "|") {
            auto* sep = new QWidget(toolDock_);
            sep->setFixedSize(1, 24);
            sep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
            lay->addWidget(sep);
            continue;
        }
        auto* btn = new QToolButton(toolDock_);
        btn->setFixedSize(40, 40);
        btn->setIconSize(QSize(22, 22));
        btn->setToolTip(pair.second);
        btn->setCursor(Qt::PointingHandCursor);
        const QString key = pair.first;
        if (key == "image") {
            connect(btn, &QToolButton::clicked, this, &SlateMainWindow::actionInsertImage);
        } else if (key == "undo") {
            connect(btn, &QToolButton::clicked, canvas, &SlateCanvas::undo);
        } else if (key == "redo") {
            connect(btn, &QToolButton::clicked, canvas, &SlateCanvas::redo);
        } else {
            connect(btn, &QToolButton::clicked, this, [this, key]() { selectTool(key, true); });
        }
        lay->addWidget(btn);
        toolButtons_[key] = btn;
    }
    toolDock_->adjustSize();
}

void SlateMainWindow::syncToolButtons() {
    const QString active = !tempToolHighlight_.isEmpty() ? tempToolHighlight_ : canvas->tool;
    const QString acc = theme.accent.name();
    const QString hov = theme.hoverBg.name(QColor::HexArgb);
    for (auto it = toolButtons_.cbegin(); it != toolButtons_.cend(); ++it) {
        const bool isAct = (it.key() == active);
        const QString iconKey = (it.key() == "shape") ? canvas->shapeType : it.key();
        it.value()->setIcon(makeIcon(iconKey, isAct ? Qt::white : theme.text, 22));
        it.value()->setStyleSheet(QString(
            "QToolButton { background: %1; border: none; border-radius: 10px; padding: 6px; }"
            "QToolButton:hover { background: %2; }"
        ).arg(isAct ? acc : "transparent", isAct ? acc : hov));
    }
}

void SlateMainWindow::buildDrawer() {
    drawer_ = new FloatingCard(theme, 15.0, this);
    drawer_->hide();
    drawerAnim_ = new QPropertyAnimation(drawer_, "geometry", this);
    drawerAnim_->setDuration(150);
    drawerAnim_->setEasingCurve(QEasingCurve::OutQuad);
    connect(drawerAnim_, &QPropertyAnimation::finished, this, [this]() {
        if (!drawerOpen_) drawer_->hide();
    });
}

void SlateMainWindow::populateDrawer() {
    const QString t = canvas->tool;
    if (t == "pan" || t == "laser") {
        if (drawerOpen_) closeDrawer();
        return;
    }
    if (drawer_->layout()) {
        clearLayoutRecursive(drawer_->layout());
        delete drawer_->layout();
    }

    auto* lay = new QHBoxLayout(drawer_);
    lay->setContentsMargins(14, 9, 14, 9);
    lay->setSpacing(8);

    auto positionOpenDrawer = [this]() {
        if (!drawerOpen_) return;
        const QPoint dockCenter = toolDock_->geometry().center();
        const int x = std::clamp(dockCenter.x() - drawer_->width() / 2, 12, std::max(12, width() - drawer_->width() - 12));
        const int y = prefs.value("toolbar_pos", "top").toString() == "bottom"
                          ? toolDock_->geometry().top() - drawer_->height() - 6
                          : toolDock_->geometry().bottom() + 6;
        drawer_->move(x, y);
        drawer_->raise();
        drawer_->update();
        canvas->update();
    };

    if (t == "select") {
        auto addSelChip = [&](const QString& mode, const QString& label) {
            auto* b = new QToolButton(drawer_);
            b->setText(label);
            const bool sel = (canvas->selectMode == mode);
            b->setStyleSheet(QString("padding: 5px 12px; border-radius: 8px; font-weight: 600; background: %1; color: %2;")
                                 .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, mode]() {
                canvas->selectMode = mode;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        };
        addSelChip("rect", "Marquee");
        addSelChip("lasso", "Lasso");
        lay->invalidate();
        lay->activate();
        drawer_->adjustSize();
        positionOpenDrawer();
        return;
    }

    if (t == "note") {
        const auto& pairs = stickyColors();
        const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
        for (int i = 0; i < pairs.size(); ++i) {
            auto* b = new QToolButton(drawer_);
            b->setFixedSize(24, 24);
            const bool sel = (canvas->noteColorIdx % pairs.size()) == i;
            b->setStyleSheet(QString("QToolButton { background: %1; border-radius: 12px; border: %2px solid %3; padding: 0; }")
                                 .arg(pairs[i].first, sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
            connect(b, &QToolButton::clicked, this, [this, i]() {
                canvas->noteColorIdx = i;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }
        for (const auto& sp : QVector<std::pair<int, QString>>{{13, "S"}, {15, "M"}, {20, "L"}}) {
            auto* b = new QToolButton(drawer_);
            b->setText(sp.second);
            const bool sel = canvas->noteFontSize == sp.first;
            b->setStyleSheet(QString("padding: 4px 9px; border-radius: 7px; font-weight: 600; background: %1; color: %2;")
                                 .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz = sp.first]() {
                canvas->noteFontSize = sz;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }
        lay->invalidate();
        lay->activate();
        drawer_->adjustSize();
        positionOpenDrawer();
        return;
    }

    const bool isHl = (t == "highlighter");
    const bool isShape = (t == "shape");
    const QString effShape = isShape ? canvas->shapeType : t;
    const bool isClosedShape = (effShape == "rect" || effShape == "ellipse" || effShape == "diamond" || effShape == "triangle");
    const bool isPenLike = (t == "pen" || t == "highlighter" || t == "rainbow" || t == "text" ||
                            isShape || isClosedShape || t == "line" || t == "arrow");

    if (isShape) {
        const QVector<std::pair<QString, QString>> shapeDefs = {
            {"rect", "Rectangle / Square"},
            {"ellipse", "Circle / Ellipse"},
            {"triangle", "Triangle"},
            {"diamond", "Diamond"},
            {"line", "Line"},
            {"arrow", "Arrow"},
            {"coord2d", "2D Axes"},
            {"coord3d", "3D Axes"},
        };
        for (const auto& sd : shapeDefs) {
            auto* sb = new QToolButton(drawer_);
            sb->setObjectName(QString("shapePick_%1").arg(sd.first));
            sb->setFixedSize(30, 28);
            sb->setIconSize(QSize(18, 18));
            sb->setToolTip(sd.second);
            const bool sel = (canvas->shapeType == sd.first);
            sb->setIcon(makeIcon(sd.first, sel ? Qt::white : theme.text, 18));
            sb->setStyleSheet(QString("QToolButton { border-radius: 7px; background: %1; padding: 3px; }")
                                  .arg(sel ? theme.accent.name() : "transparent"));
            connect(sb, &QToolButton::clicked, this, [this, sk = sd.first]() {
                canvas->shapeType = sk;
                syncToolButtons();
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(sb);
            sb->show();
        }
        auto* sep = new QWidget(drawer_);
        sep->setFixedSize(1, 20);
        sep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
        lay->addWidget(sep);
        sep->show();
    }

    if (isPenLike) {
        QVector<QString> swatches;
        const QString palKey = isHl ? "highlighter_palette"
                                : (theme.isDark ? "pen_palette_dark" : "pen_palette_light");
        if (prefs.contains(palKey)) {
            for (const auto& s : prefs.value(palKey).toStringList()) swatches.append(s);
        }
        if (swatches.isEmpty()) {
            swatches = isHl ? highlighterSwatches()
                            : (theme.isDark ? penSwatchesDark() : penSwatchesLight());
        }
        const QString current = isHl ? canvas->highlighterColor : canvas->strokeColor;
        const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
        for (const auto& hex : swatches) {
            auto* b = new QToolButton(drawer_);
            b->setFixedSize(24, 24);
            const bool sel = current.compare(hex, Qt::CaseInsensitive) == 0;
            b->setStyleSheet(QString("QToolButton { background: %1; border-radius: 12px; border: %2px solid %3; padding: 0; }")
                                 .arg(hex, sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
            connect(b, &QToolButton::clicked, this, [this, isHl, hex]() {
                if (isHl) canvas->highlighterColor = hex;
                else canvas->strokeColor = hex;
                canvas->updateToolCursor();
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }
        if (t == "pen") {
            auto* rb = new QToolButton(drawer_);
            rb->setObjectName("penColor_rainbow");
            rb->setFixedSize(24, 24);
            rb->setToolTip("Rainbow Ink");
            const bool sel = current.compare("rainbow", Qt::CaseInsensitive) == 0;
            rb->setStyleSheet(QString(
                "QToolButton { background: qlineargradient(x1:0,y1:0,x2:1,y2:1,"
                "stop:0 #F43F5E, stop:0.25 #F59E0B, stop:0.5 #10B981, stop:0.75 #3B82F6, stop:1 #A855F7);"
                "border-radius: 12px; border: %1px solid %2; padding: 0; }"
            ).arg(sel ? "2" : "1", sel ? "#FFFFFF" : ringOff));
            connect(rb, &QToolButton::clicked, this, [this]() {
                canvas->strokeColor = "rainbow";
                canvas->updateToolCursor();
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(rb);
            rb->show();
        }
        auto* custom = new QToolButton(drawer_);
        custom->setText("+");
        custom->setFixedSize(24, 24);
        custom->setStyleSheet(QString("color: %1; font-weight: 700; border-radius: 12px; border: 1px dashed %2;")
                                  .arg(theme.text.name(), theme.textMuted.name()));
        connect(custom, &QToolButton::clicked, this, [this, isHl]() {
            const QString initCol = (isHl ? canvas->highlighterColor
                                          : (canvas->strokeColor == "rainbow" ? "#38BDF8" : canvas->strokeColor));
            const QColor c = QColorDialog::getColor(QColor(initCol), this);
            if (c.isValid()) {
                if (isHl) canvas->highlighterColor = c.name();
                else canvas->strokeColor = c.name();
                populateDrawer();
            }
        });
        lay->addWidget(custom);
        custom->show();
    }

    if (t == "text") {
        auto resolveFont = [](const QStringList& candidates, const QString& fallback) {
            const QStringList avail = QFontDatabase::families();
            for (const QString& c : candidates) {
                for (const QString& a : avail) {
                    if (a.compare(c, Qt::CaseInsensitive) == 0) return a;
                }
            }
            return fallback;
        };
        const QVector<std::pair<QString, QString>> fontPresets = {
            {"Sans", QStringLiteral("Sans Serif")},
            {"Serif", QStringLiteral("Serif")},
            {"Mono", QStringLiteral("Monospace")},
            {"Comic", resolveFont({"Virgil", "Caveat", "Comic Sans MS", "Comic Neue", "Chilanka", "Purisa", "Architects Daughter", "cursive"}, QStringLiteral("cursive"))},
        };
        for (const auto& fp : fontPresets) {
            auto* fb = new QToolButton(drawer_);
            fb->setObjectName(QString("textFont_%1").arg(fp.first.toLower()));
            fb->setText(fp.first);
            const bool sel = (canvas->textFont.isEmpty() && fp.first == "Sans") ||
                             (canvas->textFont.compare(fp.second, Qt::CaseInsensitive) == 0);
            fb->setStyleSheet(QString("padding: 4px 8px; border-radius: 7px; font-weight: 600; background: %1; color: %2;")
                                  .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(fb, &QToolButton::clicked, this, [this, fam = fp.second]() {
                canvas->textFont = fam;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(fb);
            fb->show();
        }
        auto* fsep = new QWidget(drawer_);
        fsep->setFixedSize(1, 20);
        fsep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
        lay->addWidget(fsep);
        fsep->show();

        for (int sz : {16, 22, 30, 40}) {
            auto* b = new QToolButton(drawer_);
            b->setText(QString::number(sz));
            const bool sel = canvas->textSize == sz;
            b->setStyleSheet(QString("padding: 4px 8px; border-radius: 7px; font-weight: 600; background: %1; color: %2;")
                                 .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz]() {
                canvas->textSize = sz;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }
        auto* boldBtn = new QToolButton(drawer_);
        boldBtn->setText("B");
        boldBtn->setToolTip("Bold text");
        boldBtn->setStyleSheet(QString("padding: 4px 10px; border-radius: 7px; font-weight: 800; background: %1; color: %2;")
                                   .arg(canvas->textBold ? theme.accent.name() : "transparent",
                                        canvas->textBold ? "#FFFFFF" : theme.text.name()));
        connect(boldBtn, &QToolButton::clicked, this, [this]() {
            canvas->textBold = !canvas->textBold;
            QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
        });
        lay->addWidget(boldBtn);
        boldBtn->show();
        lay->invalidate();
        lay->activate();
        drawer_->adjustSize();
        positionOpenDrawer();
        return;
    }

    if (isHl) {
        const QVector<int> sizes = {20, 32, 46, 64};
        for (int sz : sizes) {
            auto* b = new QToolButton(drawer_);
            b->setText(QString::number(sz));
            const bool sel = qRound(canvas->highlighterWidth) == sz;
            b->setStyleSheet(QString("padding: 4px 8px; border-radius: 7px; font-weight: 600; background: %1; color: %2;")
                                 .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz]() {
                canvas->highlighterWidth = sz;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }
    } else if (isPenLike) {
        const QVector<double> sizes = {2.0, 4.0, 7.0, 12.0};
        for (double sz : sizes) {
            auto* b = new QToolButton(drawer_);
            b->setFixedSize(26, 26);
            const bool sel = std::abs(canvas->strokeWidth - sz) < 0.8;
            b->setStyleSheet(QString("border-radius: 7px; background: %1; color: %2; font-size: %3px;")
                                 .arg(sel ? theme.accent.name() : "transparent",
                                      sel ? "#FFFFFF" : theme.text.name(),
                                      QString::number(std::clamp(static_cast<int>(sz * 1.4 + 6), 8, 18))));
            b->setText("●");
            connect(b, &QToolButton::clicked, this, [this, sz]() {
                canvas->strokeWidth = sz;
                canvas->updateToolCursor();
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }

        const QVector<std::pair<QString, QString>> styles = {{"solid", "—"}, {"dashed", "--"}, {"dotted", "···"}};
        for (const auto& sp : styles) {
            auto* b = new QToolButton(drawer_);
            b->setText(sp.second);
            const bool sel = canvas->strokeStyle == sp.first;
            b->setStyleSheet(QString("padding: 3px 7px; border-radius: 7px; background: %1; color: %2; font-weight: 700;")
                                 .arg(sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, st = sp.first]() {
                canvas->strokeStyle = st;
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(b);
            b->show();
        }

        auto* opSlider = new QSlider(Qt::Horizontal, drawer_);
        opSlider->setRange(15, 100);
        opSlider->setValue(qRound(canvas->strokeOpacity * 100.0));
        opSlider->setFixedWidth(72);
        connect(opSlider, &QSlider::valueChanged, this, [this](int v) {
            canvas->strokeOpacity = v / 100.0;
        });
        lay->addWidget(opSlider);
        opSlider->show();

        if (isClosedShape) {
            auto* sep = new QWidget(drawer_);
            sep->setFixedSize(1, 20);
            sep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
            lay->addWidget(sep);
            sep->show();

            auto* fillLbl = new QLabel("Fill", drawer_);
            fillLbl->setStyleSheet("font-size: 11px; font-weight: 600;");
            lay->addWidget(fillLbl);
            fillLbl->show();

            const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
            auto* noneFill = new QToolButton(drawer_);
            noneFill->setText("∅");
            noneFill->setFixedSize(22, 22);
            noneFill->setToolTip("No Fill");
            const bool isNone = canvas->fillColor.isEmpty();
            noneFill->setStyleSheet(QString("QToolButton { border-radius: 11px; border: %1px solid %2; font-weight: 700; color: %3; padding: 0; }")
                                        .arg(isNone ? "2" : "1", isNone ? theme.accent.name() : ringOff, theme.text.name()));
            connect(noneFill, &QToolButton::clicked, this, [this]() {
                canvas->fillColor.clear();
                QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
            });
            lay->addWidget(noneFill);
            noneFill->show();

            for (const QString& hex : QStringList{"#3B82F6", "#10B981", "#F59E0B", "#F43F5E"}) {
                auto* fb = new QToolButton(drawer_);
                fb->setFixedSize(20, 20);
                const bool sel = canvas->fillColor.compare(hex, Qt::CaseInsensitive) == 0;
                fb->setStyleSheet(QString("QToolButton { background: %1; border-radius: 10px; border: %2px solid %3; padding: 0; }")
                                      .arg(hex, sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
                connect(fb, &QToolButton::clicked, this, [this, hex]() {
                    canvas->fillColor = hex;
                    QTimer::singleShot(0, this, [this]() { if (drawerOpen_) populateDrawer(); });
                });
                lay->addWidget(fb);
                fb->show();
            }
            auto* custFill = new QToolButton(drawer_);
            custFill->setText("+");
            custFill->setFixedSize(20, 20);
            custFill->setToolTip("Custom Fill Color");
            custFill->setStyleSheet(QString("color: %1; font-weight: 700; border-radius: 10px; border: 1px dashed %2; padding: 0;")
                                        .arg(theme.text.name(), theme.textMuted.name()));
            connect(custFill, &QToolButton::clicked, this, [this]() {
                const QColor c = QColorDialog::getColor(QColor(canvas->fillColor.isEmpty() ? canvas->strokeColor : canvas->fillColor),
                                                        this, "Pick Shape Fill Color", QColorDialog::ShowAlphaChannel);
                if (c.isValid()) {
                    canvas->fillColor = c.name(QColor::HexArgb);
                    populateDrawer();
                }
            });
            lay->addWidget(custFill);
            custFill->show();
        }
    } else if (t == "eraser") {
        auto* lbl = new QLabel(QString("Size: %1 px").arg(qRound(canvas->eraserRadius)), drawer_);
        lbl->setStyleSheet(QString("color: %1; font-weight: 600;").arg(theme.text.name()));
        auto* sl = new QSlider(Qt::Horizontal, drawer_);
        sl->setRange(10, 80);
        sl->setValue(qRound(canvas->eraserRadius));
        sl->setFixedWidth(120);
        connect(sl, &QSlider::valueChanged, this, [this, lbl](int v) {
            canvas->eraserRadius = v;
            lbl->setText(QString("Size: %1 px").arg(v));
        });
        lay->addWidget(lbl);
        lay->addWidget(sl);
        lbl->show();
        sl->show();
    }

    lay->invalidate();
    lay->activate();
    drawer_->adjustSize();
    positionOpenDrawer();
}

void SlateMainWindow::openDrawer() {
    const QString t = canvas->tool;
    if (t == "pan" || t == "laser") {
        closeDrawer();
        return;
    }
    drawerOpen_ = true;
    populateDrawer();
    const QPoint dockCenter = toolDock_->geometry().center();
    const int targetX = std::clamp(dockCenter.x() - drawer_->width() / 2, 12, std::max(12, width() - drawer_->width() - 12));
    const int targetY = prefs.value("toolbar_pos", "top").toString() == "bottom"
                            ? toolDock_->geometry().top() - drawer_->height() - 6
                            : toolDock_->geometry().bottom() + 6;
    const QRect endRect(targetX, targetY, drawer_->width(), drawer_->height());
    const QRect startRect(endRect.x(), targetY - 12, endRect.width(), endRect.height());
    drawer_->setGeometry(startRect);
    drawer_->show();
    drawer_->raise();
    drawerAnim_->stop();
    drawerAnim_->setDuration(150);
    drawerAnim_->setEasingCurve(QEasingCurve::OutQuad);
    drawerAnim_->setStartValue(startRect);
    drawerAnim_->setEndValue(endRect);
    drawerAnim_->start();
}

void SlateMainWindow::closeDrawer() {
    if (!drawerOpen_) return;
    drawerOpen_ = false;
    drawerAnim_->stop();
    drawerAnim_->setDuration(120);
    drawerAnim_->setEasingCurve(QEasingCurve::InCubic);
    const QRect cur = drawer_->geometry();
    const bool bottom = prefs.value("toolbar_pos", "top").toString() == "bottom";
    drawerAnim_->setStartValue(cur);
    drawerAnim_->setEndValue(QRect(cur.x(), bottom ? cur.y() + 12 : cur.y() - 12, cur.width(), cur.height()));
    drawerAnim_->start();
}

void SlateMainWindow::selectTool(const QString& key, bool openDrawerIfSame) {
    if (canvas->tool == key && openDrawerIfSame) {
        if (drawerOpen_) closeDrawer();
        else openDrawer();
        return;
    }
    const bool wasOpen = drawerOpen_;
    canvas->tool = key;
    tempToolHighlight_.clear();
    canvas->updateToolCursor();
    canvas->markCursorDirty();
    syncToolButtons();
    if (wasOpen) {
        if (key == "pan" || key == "laser") {
            closeDrawer();
        } else {
            populateDrawer();
        }
    }
    canvas->update();
}

void SlateMainWindow::buildBgPopover() {
    bgPopover_ = new FloatingCard(theme, 16.0, this);
    bgPopover_->setFixedWidth(348);
    bgPopover_->hide();
}

void SlateMainWindow::rebuildBgPopoverContent() {
    if (bgPopover_->layout()) {
        clearLayoutRecursive(bgPopover_->layout());
        delete bgPopover_->layout();
    }

    auto* lay = new QVBoxLayout(bgPopover_);
    lay->setContentsMargins(16, 14, 16, 14);
    lay->setSpacing(9);

    const QString fg = theme.text.name();
    const QString muted = theme.textMuted.name();
    const QString acc = theme.accent.name();
    const QString chipBg = theme.isDark ? "rgba(255,255,255,18)" : "rgba(15,23,42,14)";

    auto makeChip = [&](const QString& text, bool active) {
        auto* b = new QPushButton(text, bgPopover_);
        b->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 5px 8px; font-size: 12px; font-weight: %3; }")
                             .arg(active ? acc : chipBg, active ? "#FFFFFF" : fg, active ? "600" : "500"));
        return b;
    };

    auto* title = new QLabel("Document & Background", bgPopover_);
    title->setStyleSheet(QString("font-size: 14px; font-weight: 700; color: %1;").arg(fg));
    lay->addWidget(title);

    // PDF section (only shown when a PDF is loaded on the canvas)
    if (canvas->hasPdf()) {
        const int totalPdf = static_cast<int>(canvas->pageOffsets.size());
        const int curPdf = std::clamp(canvas->currentPageIdx, 0, std::max(0, totalPdf - 1));

        auto* pdfRow = new QHBoxLayout();
        auto* pdfLbl = new QLabel(QString("PDF: Page %1 / %2").arg(curPdf + 1).arg(std::max(1, totalPdf)), bgPopover_);
        pdfLbl->setStyleSheet(QString("font-size: 12px; color: %1; font-weight: 600;").arg(fg));
        auto* rmPdf = new QPushButton("Remove PDF", bgPopover_);
        rmPdf->setStyleSheet("QPushButton { background: rgba(244,63,94,38); color: #F43F5E; border: 1px solid rgba(244,63,94,90); border-radius: 7px; padding: 4px 10px; font-size: 12px; font-weight: 600; }");
        connect(rmPdf, &QPushButton::clicked, this, [this]() {
            actionRemovePdf();
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        pdfRow->addWidget(pdfLbl);
        pdfRow->addStretch();
        pdfRow->addWidget(rmPdf);
        lay->addLayout(pdfRow);

        auto* pmRow = new QHBoxLayout();
        pmRow->setSpacing(6);
        auto* addBlankBtn = makeChip("+ Blank", false);
        addBlankBtn->setToolTip("Insert blank page after current page");
        connect(addBlankBtn, &QPushButton::clicked, this, [this]() {
            canvas->insertBlankPdfPageAfter(canvas->currentPageIdx);
            canvas->jumpToPage(canvas->currentPageIdx);
        });

        auto* upBtn = makeChip("↑", false);
        upBtn->setToolTip("Move current page up");
        upBtn->setEnabled(curPdf > 0);
        connect(upBtn, &QPushButton::clicked, this, [this]() {
            if (canvas->movePdfPage(canvas->currentPageIdx, -1)) {
                canvas->jumpToPage(canvas->currentPageIdx);
            }
        });

        auto* dnBtn = makeChip("↓", false);
        dnBtn->setToolTip("Move current page down");
        dnBtn->setEnabled(curPdf + 1 < totalPdf);
        connect(dnBtn, &QPushButton::clicked, this, [this]() {
            if (canvas->movePdfPage(canvas->currentPageIdx, 1)) {
                canvas->jumpToPage(canvas->currentPageIdx);
            }
        });

        auto* delPageBtn = makeChip("Del Page", false);
        delPageBtn->setToolTip("Delete current page");
        delPageBtn->setEnabled(totalPdf > 1);
        connect(delPageBtn, &QPushButton::clicked, this, [this]() {
            if (canvas->deletePdfPage(canvas->currentPageIdx)) {
                canvas->jumpToPage(canvas->currentPageIdx);
            }
        });

        pmRow->addWidget(addBlankBtn);
        pmRow->addWidget(upBtn);
        pmRow->addWidget(dnBtn);
        pmRow->addWidget(delPageBtn);
        lay->addLayout(pmRow);
    }

    // Layout switcher
    auto* layLbl = new QLabel("Layout", bgPopover_);
    layLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
    lay->addWidget(layLbl);
    auto* layRow = new QHBoxLayout();
    if (canvas->hasPdf()) {
        const bool isInf = (canvas->layoutMode == "infinite");
        auto* infBtn = makeChip("Infinite", isInf);
        connect(infBtn, &QPushButton::clicked, this, [this]() {
            canvas->layoutMode = "infinite";
            canvas->update();
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        auto* pdfOnlyBtn = makeChip("PDF Only", !isInf);
        connect(pdfOnlyBtn, &QPushButton::clicked, this, [this]() {
            canvas->layoutMode = "pdf_only";
            canvas->jumpToPage(canvas->currentPageIdx);
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        layRow->addWidget(infBtn);
        layRow->addWidget(pdfOnlyBtn);
        lay->addLayout(layRow);
    } else {
        for (const auto& lp : QVector<std::pair<QString, QString>>{{"infinite", "Infinite"}, {"continuous", "Continuous"}, {"fixed", "Fixed"}}) {
            auto* b = makeChip(lp.second, canvas->layoutMode == lp.first);
            connect(b, &QPushButton::clicked, this, [this, k = lp.first]() {
                const bool wasInfinite = (canvas->layoutMode == "infinite");
                canvas->layoutMode = k;
                if (wasInfinite && k != "infinite") {
                    canvas->pageSize = prefs.value("default_page_size", "A4").toString();
                    canvas->pageOrientation = prefs.value("default_orientation", "portrait").toString();
                }
                canvas->resetView();
                updatePageHud(canvas->currentPageIdx,
                              canvas->isPagedMode() ? canvas->pageCount : 0);
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            layRow->addWidget(b);
        }
        lay->addLayout(layRow);
    }

    // Page Format (for non-PDF paged boards only)
    if (!canvas->hasPdf() && canvas->layoutMode != "infinite") {
        auto* psLbl = new QLabel("Page Size", bgPopover_);
        psLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
        lay->addWidget(psLbl);

        const auto& sizes = pageSizes();
        const bool isCustom = canvas->pageSize.startsWith("Custom:");
        auto* psGrid = new QGridLayout();
        psGrid->setSpacing(5);
        for (int i = 0; i < sizes.size(); ++i) {
            auto* b = makeChip(sizes[i].label, !isCustom && canvas->pageSize == sizes[i].key);
            b->setObjectName(QString("pageSize_%1").arg(sizes[i].key));
            connect(b, &QPushButton::clicked, this, [this, k = sizes[i].key]() {
                canvas->pageSize = k;
                canvas->resetView();
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            psGrid->addWidget(b, i / 3, i % 3);
        }
        auto* custSizeBtn = makeChip("Custom", isCustom);
        custSizeBtn->setObjectName("pageSize_Custom");
        connect(custSizeBtn, &QPushButton::clicked, this, [this]() {
            if (!canvas->pageSize.startsWith("Custom:")) {
                const QSizeF cur = pageDimensions(canvas->pageSize, canvas->pageOrientation);
                canvas->pageSize = QString("Custom:%1x%2").arg(qRound(cur.width())).arg(qRound(cur.height()));
                canvas->resetView();
            }
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        psGrid->addWidget(custSizeBtn, sizes.size() / 3, sizes.size() % 3);
        lay->addLayout(psGrid);

        if (isCustom) {
            const QSizeF curSz = pageDimensions(canvas->pageSize, canvas->pageOrientation);
            auto* custRow = new QHBoxLayout();
            custRow->setSpacing(6);
            const QString spinCss = QString(
                "QSpinBox { background: %1; color: %2; border: 1px solid %3; border-radius: 6px; padding: 3px 6px; font-size: 12px; }"
            ).arg(chipBg, fg, theme.cardBorder.name(QColor::HexArgb));
            auto* wSpin = new QSpinBox(bgPopover_);
            wSpin->setObjectName("customPageWidth");
            wSpin->setRange(200, 4000);
            wSpin->setSingleStep(20);
            wSpin->setSuffix(" px");
            wSpin->setValue(qRound(curSz.width()));
            wSpin->setStyleSheet(spinCss);

            auto* xLbl = new QLabel("×", bgPopover_);
            xLbl->setStyleSheet(QString("font-size: 12px; color: %1;").arg(muted));

            auto* hSpin = new QSpinBox(bgPopover_);
            hSpin->setObjectName("customPageHeight");
            hSpin->setRange(200, 4000);
            hSpin->setSingleStep(20);
            hSpin->setSuffix(" px");
            hSpin->setValue(qRound(curSz.height()));
            hSpin->setStyleSheet(spinCss);

            auto applyCustom = [this, wSpin, hSpin]() {
                canvas->pageSize = QString("Custom:%1x%2").arg(wSpin->value()).arg(hSpin->value());
                canvas->update();
            };
            connect(wSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyCustom](int) { applyCustom(); });
            connect(hSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyCustom](int) { applyCustom(); });
            custRow->addWidget(wSpin, 1);
            custRow->addWidget(xLbl);
            custRow->addWidget(hSpin, 1);
            lay->addLayout(custRow);
        }

        auto* pfRow = new QHBoxLayout();
        auto* portBtn = makeChip("Portrait", canvas->pageOrientation == "portrait");
        auto* landBtn = makeChip("Landscape", canvas->pageOrientation == "landscape");
        connect(portBtn, &QPushButton::clicked, this, [this]() {
            canvas->pageOrientation = "portrait";
            if (canvas->pageSize.startsWith("Custom:")) {
                const QSizeF cur = pageDimensions(canvas->pageSize, "portrait");
                canvas->pageSize = QString("Custom:%1x%2").arg(qRound(std::min(cur.width(), cur.height())))
                                                         .arg(qRound(std::max(cur.width(), cur.height())));
            }
            canvas->resetView();
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        connect(landBtn, &QPushButton::clicked, this, [this]() {
            canvas->pageOrientation = "landscape";
            if (canvas->pageSize.startsWith("Custom:")) {
                const QSizeF cur = pageDimensions(canvas->pageSize, "landscape");
                canvas->pageSize = QString("Custom:%1x%2").arg(qRound(std::max(cur.width(), cur.height())))
                                                         .arg(qRound(std::min(cur.width(), cur.height())));
            }
            canvas->resetView();
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        pfRow->addWidget(portBtn);
        pfRow->addWidget(landBtn);
        lay->addLayout(pfRow);

        auto* borderChk = new QCheckBox("Show page borders", bgPopover_);
        borderChk->setChecked(canvas->showPageBorders);
        connect(borderChk, &QCheckBox::toggled, this, [this](bool on) {
            canvas->showPageBorders = on;
            canvas->update();
        });
        lay->addWidget(borderChk);

        if (canvas->layoutMode == "fixed") {
            auto* pageBtnRow = new QHBoxLayout();
            auto* addP = makeChip("+ Page", false);
            auto* remP = makeChip("- Page", false);
            connect(addP, &QPushButton::clicked, canvas, &SlateCanvas::addPage);
            connect(remP, &QPushButton::clicked, canvas, &SlateCanvas::removeLastPage);
            pageBtnRow->addWidget(addP);
            pageBtnRow->addWidget(remP);
            lay->addLayout(pageBtnRow);
        }
    }

    const bool pdfOnlyMode = canvas->hasPdf() && (canvas->layoutMode != "infinite");
    if (!pdfOnlyMode) {
        // Colors
        auto* colLbl = new QLabel("Paper / Canvas Color", bgPopover_);
        colLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
        lay->addWidget(colLbl);
        auto* colRow = new QHBoxLayout();
        colRow->setSpacing(7);
        const auto& presets = theme.isDark ? bgPresetsDark() : bgPresetsLight();
        const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
        for (const auto& cp : presets) {
            auto* b = new QToolButton(bgPopover_);
            b->setFixedSize(24, 24);
            const bool sel = canvas->bgColor.name().compare(cp.second, Qt::CaseInsensitive) == 0;
            b->setStyleSheet(QString("QToolButton { background: %1; border-radius: 12px; border: %2px solid %3; padding: 0; }")
                                 .arg(cp.second, sel ? "2" : "1", sel ? acc : ringOff));
            connect(b, &QToolButton::clicked, this, [this, hex = cp.second]() {
                canvas->bgColor = QColor(hex);
                canvas->update();
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            colRow->addWidget(b);
        }
        auto* custCol = new QToolButton(bgPopover_);
        custCol->setText("+");
        custCol->setFixedSize(24, 24);
        custCol->setStyleSheet(QString("color: %1; font-weight: 700; border-radius: 12px; border: 1px dashed %2;").arg(fg, muted));
        connect(custCol, &QToolButton::clicked, this, [this]() {
            const QColor c = QColorDialog::getColor(canvas->bgColor, this);
            if (c.isValid()) {
                canvas->bgColor = c;
                rebuildBgPopoverContent();
                canvas->update();
            }
        });
        colRow->addWidget(custCol);
        colRow->addStretch();
        lay->addLayout(colRow);

        // Patterns (wrapped in 2 clean rows)
        auto* patLbl = new QLabel("Pattern", bgPopover_);
        patLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
        lay->addWidget(patLbl);
        auto* pRow1 = new QHBoxLayout();
        auto* pRow2 = new QHBoxLayout();
        const auto& pats = backgroundPatterns();
        for (int i = 0; i < pats.size(); ++i) {
            auto* b = makeChip(pats[i].second, canvas->bgPattern == pats[i].first);
            connect(b, &QPushButton::clicked, this, [this, k = pats[i].first]() {
                canvas->bgPattern = k;
                canvas->update();
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            (i < 4 ? pRow1 : pRow2)->addWidget(b);
        }
        pRow2->addStretch();
        lay->addLayout(pRow1);
        lay->addLayout(pRow2);

        if (canvas->bgPattern != "none") {
            // Spacing & Opacity sliders (only when a pattern is active)
            auto* spLbl = new QLabel(QString("Grid Spacing: %1 px").arg(canvas->gridSpacing), bgPopover_);
            spLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
            auto* spSl = new QSlider(Qt::Horizontal, bgPopover_);
            spSl->setRange(16, 64);
            spSl->setValue(canvas->gridSpacing);
            connect(spSl, &QSlider::valueChanged, this, [this, spLbl](int v) {
                canvas->gridSpacing = v;
                spLbl->setText(QString("Grid Spacing: %1 px").arg(v));
                canvas->update();
            });
            lay->addWidget(spLbl);
            lay->addWidget(spSl);

            auto* opLbl = new QLabel(QString("Grid Opacity: %1%").arg(qRound(canvas->gridOpacity * 100.0)), bgPopover_);
            opLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
            auto* opSl = new QSlider(Qt::Horizontal, bgPopover_);
            opSl->setRange(5, 80);
            opSl->setValue(qRound(canvas->gridOpacity * 100.0));
            connect(opSl, &QSlider::valueChanged, this, [this, opLbl](int v) {
                canvas->gridOpacity = v / 100.0;
                opLbl->setText(QString("Grid Opacity: %1%").arg(v));
                canvas->update();
            });
            lay->addWidget(opLbl);
            lay->addWidget(opSl);
        }
    }

    // Ensure every child is explicitly shown so no widget stays orphaned/collapsed
    for (auto* w : bgPopover_->findChildren<QWidget*>()) w->show();
    lay->invalidate();
    lay->activate();
    bgPopover_->adjustSize();
    bgPopover_->move(width() - bgPopover_->width() - 18, rightPill_->geometry().bottom() + 8);
    bgPopover_->raise();
    bgPopover_->update();
    canvas->update();
}

void SlateMainWindow::toggleBgPopover() {
    bgPopoverOpen_ = !bgPopoverOpen_;
    if (bgPopoverOpen_) {
        rebuildBgPopoverContent();
        bgPopover_->show();
        bgPopover_->raise();
    } else {
        bgPopover_->hide();
        canvas->update();
    }
}

void SlateMainWindow::buildImageBar() {
    imageBar_ = new FloatingCard(theme, 14.0, this);
    imageBar_->hide();
}

void SlateMainWindow::rebuildImageBar() {
    if (imageBar_->layout()) {
        clearLayoutRecursive(imageBar_->layout());
        delete imageBar_->layout();
    }
    auto* lay = new QHBoxLayout(imageBar_);
    lay->setContentsMargins(14, 7, 14, 7);
    lay->setSpacing(8);

    const auto img = canvas->singleSelectedImage();
    if (img) {
        auto* lbl = new QLabel("Opacity", imageBar_);
        lbl->setStyleSheet("font-size: 12px; font-weight: 600;");
        imgOpacitySlider_ = new QSlider(Qt::Horizontal, imageBar_);
        imgOpacitySlider_->setRange(10, 100);
        const int pct = qRound(img->opacity * 100.0);
        imgOpacitySlider_->setValue(pct);
        imgOpacitySlider_->setFixedWidth(100);
        imgOpacityLbl_ = new QLabel(QString("%1%").arg(pct), imageBar_);
        imgOpacityLbl_->setFixedWidth(36);
        connect(imgOpacitySlider_, &QSlider::valueChanged, this, [this](int v) {
            imgOpacityLbl_->setText(QString("%1%").arg(v));
            canvas->setSelectedImageOpacity(v / 100.0);
        });
        lay->addWidget(lbl);
        lay->addWidget(imgOpacitySlider_);
        lay->addWidget(imgOpacityLbl_);
    } else {
        // Quick recolor swatches for selected strokes / shapes / notes / text
        QVector<QString> swatches;
        const QString penPalKey = theme.isDark ? "pen_palette_dark" : "pen_palette_light";
        if (prefs.contains(penPalKey)) {
            for (const auto& s : prefs.value(penPalKey).toStringList()) swatches.append(s);
        }
        if (swatches.isEmpty()) swatches = theme.isDark ? penSwatchesDark() : penSwatchesLight();
        const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
        for (int i = 0; i < std::min(6, static_cast<int>(swatches.size())); ++i) {
            const QString hex = swatches[i];
            auto* sw = new QToolButton(imageBar_);
            sw->setFixedSize(22, 22);
            sw->setToolTip("Recolor selected");
            sw->setStyleSheet(QString("QToolButton { background: %1; border-radius: 11px; border: 1px solid %2; padding: 0; }")
                                  .arg(hex, ringOff));
            connect(sw, &QToolButton::clicked, this, [this, hex]() {
                canvas->recolorSelected(hex);
            });
            lay->addWidget(sw);
        }
        auto* custom = new QToolButton(imageBar_);
        custom->setText("+");
        custom->setFixedSize(22, 22);
        custom->setToolTip("Custom color");
        custom->setStyleSheet(QString("QToolButton { color: %1; font-weight: 700; border-radius: 11px; border: 1px dashed %2; padding: 0; }")
                                  .arg(theme.text.name(), theme.textMuted.name()));
        connect(custom, &QToolButton::clicked, this, [this]() {
            const QColor c = QColorDialog::getColor(QColor(canvas->strokeColor), this, "Recolor Selection");
            if (c.isValid()) canvas->recolorSelected(c.name());
        });
        lay->addWidget(custom);
    }

    auto* dupBtn = new QToolButton(imageBar_);
    dupBtn->setText("Dup");
    dupBtn->setToolTip("Duplicate (Ctrl+D)");
    dupBtn->setStyleSheet(QString("QToolButton { color: %1; font-size: 11px; font-weight: 600; padding: 4px 8px; border-radius: 7px; }").arg(theme.text.name()));
    connect(dupBtn, &QToolButton::clicked, canvas, &SlateCanvas::duplicateSelected);

    auto* frontBtn = new QToolButton(imageBar_);
    frontBtn->setIcon(makeIcon("front", theme.text, 18));
    frontBtn->setToolTip("Bring to Front");
    connect(frontBtn, &QToolButton::clicked, canvas, &SlateCanvas::bringSelectedToFront);

    auto* backBtn = new QToolButton(imageBar_);
    backBtn->setIcon(makeIcon("back", theme.text, 18));
    backBtn->setToolTip("Send to Back");
    connect(backBtn, &QToolButton::clicked, canvas, &SlateCanvas::sendSelectedToBack);

    auto* delBtn = new QToolButton(imageBar_);
    delBtn->setIcon(makeIcon("trash", QColor("#F43F5E"), 18));
    delBtn->setToolTip("Delete (Del)");
    connect(delBtn, &QToolButton::clicked, canvas, &SlateCanvas::deleteSelected);

    lay->addWidget(dupBtn);
    lay->addWidget(frontBtn);
    lay->addWidget(backBtn);
    lay->addWidget(delBtn);
    for (auto* w : imageBar_->findChildren<QWidget*>()) w->show();
    lay->invalidate();
    lay->activate();
    imageBar_->adjustSize();
    relayout();
}

void SlateMainWindow::buildZoomBar() {
    zoomPill_ = new FloatingCard(theme, 13.0, this);
    auto* lay = new QHBoxLayout(zoomPill_);
    lay->setContentsMargins(8, 5, 8, 5);
    lay->setSpacing(4);

    auto* minus = new QToolButton(zoomPill_);
    minus->setIcon(makeIcon("minus", theme.text, 16));
    minus->setFixedSize(26, 26);
    connect(minus, &QToolButton::clicked, this, [this]() { executeTabletAction("zoom_out", false); });

    zoomLbl_ = new QLabel("100%", zoomPill_);
    zoomLbl_->setFixedWidth(44);
    zoomLbl_->setAlignment(Qt::AlignCenter);
    zoomLbl_->setStyleSheet("font-size: 12px; font-weight: 600;");

    auto* plus = new QToolButton(zoomPill_);
    plus->setIcon(makeIcon("plus", theme.text, 16));
    plus->setFixedSize(26, 26);
    connect(plus, &QToolButton::clicked, this, [this]() { executeTabletAction("zoom_in", false); });

    lay->addWidget(minus);
    lay->addWidget(zoomLbl_);
    lay->addWidget(plus);

    pageSep_ = new QWidget(zoomPill_);
    pageSep_->setFixedSize(1, 18);
    pageSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    pagePrevBtn_ = new QToolButton(zoomPill_);
    pagePrevBtn_->setIcon(makeIcon("chevron_left", theme.text, 15));
    pagePrevBtn_->setFixedSize(24, 26);
    pagePrevBtn_->setToolTip("Previous Page");
    connect(pagePrevBtn_, &QToolButton::clicked, this, [this]() {
        canvas->jumpToPage(canvas->currentPageIdx - 1);
    });
    pageHudLbl_ = new QLabel("1 / 1", zoomPill_);
    pageHudLbl_->setAlignment(Qt::AlignCenter);
    pageHudLbl_->setStyleSheet("font-size: 12px; font-weight: 600; padding: 0 4px;");
    pageNextBtn_ = new QToolButton(zoomPill_);
    pageNextBtn_->setIcon(makeIcon("chevron_right", theme.text, 15));
    pageNextBtn_->setFixedSize(24, 26);
    pageNextBtn_->setToolTip("Next Page");
    connect(pageNextBtn_, &QToolButton::clicked, this, [this]() {
        canvas->jumpToPage(canvas->currentPageIdx + 1);
    });

    lay->addWidget(pageSep_);
    lay->addWidget(pagePrevBtn_);
    lay->addWidget(pageHudLbl_);
    lay->addWidget(pageNextBtn_);
    updatePageHud(0, 0);
    zoomPill_->adjustSize();
}

void SlateMainWindow::buildProgressPill() {
    progressPill_ = new FloatingCard(theme, 13.0, this);
    auto* lay = new QHBoxLayout(progressPill_);
    lay->setContentsMargins(12, 6, 10, 6);
    lay->setSpacing(8);
    progressLbl_ = new QLabel("Working...", progressPill_);
    progressLbl_->setStyleSheet("font-size: 12px; font-weight: 600;");
    auto* cancelBtn = new QToolButton(progressPill_);
    cancelBtn->setText("Cancel");
    cancelBtn->setStyleSheet("QToolButton { color: #F43F5E; font-size: 11px; font-weight: 700; padding: 3px 8px; border-radius: 6px; }");
    connect(cancelBtn, &QToolButton::clicked, canvas, &SlateCanvas::cancelAsyncTask);
    lay->addWidget(progressLbl_);
    lay->addWidget(cancelBtn);
    progressPill_->adjustSize();
    progressPill_->hide();
}

void SlateMainWindow::updatePageHud(int cur, int total) {
    if (!pageHudLbl_ || !pagePrevBtn_ || !pageNextBtn_ || !pageSep_) return;
    const bool showPages = total > 0;
    pageSep_->setVisible(showPages);
    pagePrevBtn_->setVisible(showPages);
    pageHudLbl_->setVisible(showPages);
    pageNextBtn_->setVisible(showPages);
    if (showPages) {
        pageHudLbl_->setText(QString("%1 / %2").arg(std::clamp(cur, 0, total - 1) + 1).arg(total));
    }
    zoomPill_->adjustSize();
}

void SlateMainWindow::selectPaletteColorIndex(int idx) {
    const QString t = canvas->tool;
    if (t == "note") {
        const auto& pairs = stickyColors();
        if (idx >= 0 && idx < pairs.size()) {
            canvas->noteColorIdx = idx;
            if (drawerOpen_) populateDrawer();
        }
        return;
    }
    const bool isHl = (t == "highlighter");
    QVector<QString> swatches;
    const QString palKey = isHl ? "highlighter_palette"
                                : (theme.isDark ? "pen_palette_dark" : "pen_palette_light");
    if (prefs.contains(palKey)) {
        for (const auto& s : prefs.value(palKey).toStringList()) swatches.append(s);
    }
    if (swatches.isEmpty()) {
        swatches = isHl ? highlighterSwatches() : (theme.isDark ? penSwatchesDark() : penSwatchesLight());
    }
    if (idx < 0 || idx >= swatches.size()) return;
    if (isHl) canvas->highlighterColor = swatches[idx];
    else canvas->strokeColor = swatches[idx];
    canvas->updateToolCursor();
    if (drawerOpen_) populateDrawer();
}

void SlateMainWindow::cycleToolColor() {
    const QString t = canvas->tool;
    if (t == "shape") {
        static const QStringList kShapes = {"rect", "ellipse", "triangle", "diamond", "line", "arrow", "coord2d", "coord3d"};
        const int curIdx = kShapes.indexOf(canvas->shapeType);
        canvas->shapeType = kShapes[(curIdx + 1) % kShapes.size()];
        syncToolButtons();
        if (drawerOpen_) populateDrawer();
        return;
    }
    if (t == "eraser" || t == "pan" || t == "select" || t == "laser" || t == "rainbow") return;
    if (t == "note") {
        const auto& pairs = stickyColors();
        if (!pairs.isEmpty()) {
            canvas->noteColorIdx = (canvas->noteColorIdx + 1) % pairs.size();
            if (drawerOpen_) populateDrawer();
        }
        return;
    }
    const bool isHl = (t == "highlighter");
    QVector<QString> swatches;
    const QString palKey = isHl ? "highlighter_palette"
                                : (theme.isDark ? "pen_palette_dark" : "pen_palette_light");
    if (prefs.contains(palKey)) {
        for (const auto& s : prefs.value(palKey).toStringList()) swatches.append(s);
    }
    if (swatches.isEmpty()) {
        swatches = isHl ? highlighterSwatches() : (theme.isDark ? penSwatchesDark() : penSwatchesLight());
    }
    if (swatches.isEmpty()) return;
    if (t == "pen") swatches.append("rainbow");
    const QString cur = isHl ? canvas->highlighterColor : canvas->strokeColor;
    int curIdx = -1;
    for (int i = 0; i < swatches.size(); ++i) {
        if (swatches[i].compare(cur, Qt::CaseInsensitive) == 0) {
            curIdx = i;
            break;
        }
    }
    const QString nextCol = swatches[(curIdx + 1) % swatches.size()];
    if (nextCol == "rainbow") {
        canvas->strokeColor = "rainbow";
        canvas->updateToolCursor();
        if (drawerOpen_) populateDrawer();
    } else {
        selectPaletteColorIndex((curIdx + 1) % swatches.size());
    }
}

void SlateMainWindow::syncTabletWatcher() {
    if (!padWatcher_) return;
    const TabletDeviceInfo info = detectGraphicsTablet();
    if (canvas) canvas->rubberIsPenBtn2 = info.connected && info.rubberIsPenBtn2;
    const bool enable = prefs.value("tablet_override_enabled", true).toBool();
    if (!enable) {
        padWatcher_->setEnabled(false, {});
        return;
    }
    padWatcher_->setPadKeySignatures(prefs.value("tablet_btn_key_sigs", QStringList{}).toStringList());
    padWatcher_->setWindowActive(isActiveWindow());
    padWatcher_->setEnabled(info.connected, info.eventNodes);
}

void SlateMainWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::ActivationChange && padWatcher_) {
        padWatcher_->setWindowActive(isActiveWindow());
    }
}

void SlateMainWindow::executeTabletAction(const QString& actionKey, bool isToolToggle) {
    if (actionKey.isEmpty() || actionKey == "none") return;
    if (actionKey == "undo") {
        canvas->undo();
    } else if (actionKey == "redo") {
        canvas->redo();
    } else if (actionKey == "zoom_in") {
        canvas->setZoom(std::floor(canvas->zoom * 20.0 + 1e-6 + 1.0) / 20.0);
    } else if (actionKey == "zoom_out") {
        canvas->setZoom(std::ceil(canvas->zoom * 20.0 - 1e-6 - 1.0) / 20.0);
    } else if (actionKey == "reset_view") {
        canvas->resetView();
    } else if (actionKey == "prev_page") {
        canvas->jumpToPage(canvas->currentPageIdx - 1);
    } else if (actionKey == "next_page") {
        canvas->jumpToPage(canvas->currentPageIdx + 1);
    } else if (actionKey == "cycle_color") {
        cycleToolColor();
    } else if (actionKey == "toggle_zen") {
        setZenMode(!zenMode_);
    } else if (actionKey == "pen" || actionKey == "highlighter" || actionKey == "laser" ||
               actionKey == "eraser" || actionKey == "select" || actionKey == "pan" || actionKey == "shape") {
        if (isToolToggle) {
            if (canvas->tool == actionKey) {
                const QString restore = (preToggleTool_.isEmpty() || preToggleTool_ == actionKey)
                                            ? QStringLiteral("pen")
                                            : preToggleTool_;
                selectTool(restore, false);
            } else {
                preToggleTool_ = canvas->tool;
                selectTool(actionKey, false);
            }
        } else {
            selectTool(actionKey, false);
        }
    }
}

void SlateMainWindow::toggleTheme() {
    const bool nextLight = theme.isDark;
    const ThemePalette nextTheme = nextLight ? lightTheme() : darkTheme();
    prefs["theme"] = nextLight ? "light" : "dark";
    savePrefs();
    const QString bgKey = nextLight ? "default_bg_color_light" : "default_bg_color_dark";
    const QColor bg(prefs.value(bgKey).toString());
    canvas->bgColor = bg.isValid() ? bg : nextTheme.defaultCanvasBg;
    const QString prevDefInk = nextLight ? "#F8FAFC" : "#0F172A";
    if (canvas->strokeColor.compare(prevDefInk, Qt::CaseInsensitive) == 0) {
        canvas->strokeColor = nextLight ? "#0F172A" : "#F8FAFC";
    }
    applyTheme(false);
    canvas->update();
}

void SlateMainWindow::setZenMode(bool enabled) {
    zenMode_ = enabled;
    leftPill_->setVisible(!enabled);
    toolDock_->setVisible(!enabled);
    rightPill_->setVisible(!enabled);
    zoomPill_->setVisible(!enabled && prefs.value("show_zoom", true).toBool());
    if (enabled) {
        closeDrawer();
        if (bgPopoverOpen_) toggleBgPopover();
    }
}

void SlateMainWindow::openSettings() {
    const bool wasLight = !theme.isDark;
    SlateSettingsDialog dlg(prefs, theme, this);
    if (dlg.exec() == QDialog::Accepted) {
        prefs = dlg.resultPrefs();
        savePrefs();
        const bool nowLight = (prefs.value("theme", "dark").toString() == "light");
        if (nowLight != wasLight) {
            const ThemePalette nextTheme = nowLight ? lightTheme() : darkTheme();
            const QString bgKey = nowLight ? "default_bg_color_light" : "default_bg_color_dark";
            const QColor bg(prefs.value(bgKey).toString());
            canvas->bgColor = bg.isValid() ? bg : nextTheme.defaultCanvasBg;
            const QString prevDefInk = nowLight ? "#F8FAFC" : "#0F172A";
            if (canvas->strokeColor.compare(prevDefInk, Qt::CaseInsensitive) == 0) {
                canvas->strokeColor = nowLight ? "#0F172A" : "#F8FAFC";
            }
        }
        applyTheme(false);
        canvas->update();
        relayout();
    }
    canvas->markCursorDirty();
    canvas->updateToolCursor(true);
}

void SlateMainWindow::showMenu() {
    QMenu menu(this);
    menu.setStyleSheet(QString(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 6px; }"
        "QMenu::item { padding: 7px 18px; border-radius: 6px; }"
        "QMenu::item:selected { background: %4; color: #FFFFFF; }"
    ).arg(theme.isDark ? "#1E2028" : "#FFFFFF",
          theme.text.name(),
          theme.isDark ? "rgba(255,255,255,30)" : "rgba(15,23,42,26)",
          theme.accent.name()));

    menu.addAction("New Board", QKeySequence("Ctrl+N"), this, &SlateMainWindow::actionNewBoard);
    menu.addAction("Open .slate...", QKeySequence("Ctrl+O"), this, &SlateMainWindow::actionOpenBoard);
    menu.addAction("Save", QKeySequence("Ctrl+S"), this, [this]() { actionSaveBoard(false); });
    menu.addAction("Save As...", QKeySequence("Ctrl+Shift+S"), this, [this]() { actionSaveBoard(true); });
    menu.addSeparator();
    menu.addAction("Import PDF...", this, &SlateMainWindow::actionImportPdf);
    if (canvas->hasPdf()) {
        menu.addAction("Remove PDF", this, &SlateMainWindow::actionRemovePdf);
    }
    menu.addAction("Insert Image...", QKeySequence("I"), this, &SlateMainWindow::actionInsertImage);
    menu.addSeparator();
    menu.addAction("Export PDF...", QKeySequence("Ctrl+E"), this, &SlateMainWindow::actionExportPdf);
    menu.addAction("Export PNG...", this, &SlateMainWindow::actionExportPng);
    menu.addAction("Export SVG...", this, &SlateMainWindow::actionExportSvg);
    menu.addSeparator();
    menu.addAction("Clear Canvas", this, [this]() { canvas->clearBoard(); });
    menu.addAction("Settings...", this, &SlateMainWindow::openSettings);
    menu.exec(leftPill_->mapToGlobal(QPoint(0, leftPill_->height() + 4)));
    canvas->markCursorDirty();
    canvas->updateToolCursor(true);
}

void SlateMainWindow::syncScrollBar() {
    const bool showPref = prefs.value("show_scrollbar", true).toBool();
    const bool paged = canvas->isPagedMode() || (canvas->hasPdf() && !canvas->pageOffsets.isEmpty());
    vScroll_->setVisible(showPref && paged && !zenMode_);
    if (!paged) return;
    double totalH = 1000.0;
    if (canvas->hasPdf() && !canvas->pageOffsets.isEmpty()) totalH = canvas->pageOffsets.last() + 600.0;
    else totalH = canvas->getPageRects().last().bottom() + 200.0;
    const double frac = std::clamp((86.0 - canvas->offset.y()) / std::max(1.0, totalH * canvas->zoom), 0.0, 1.0);
    syncingScroll_ = true;
    vScroll_->setValue(qRound(frac * 1000.0));
    syncingScroll_ = false;
}

void SlateMainWindow::relayout() {
    const int w = width();
    const int h = height();
    leftPill_->move(16, 14);
    rightPill_->move(w - rightPill_->width() - 16, 14);

    const bool bottom = prefs.value("toolbar_pos", "top").toString() == "bottom";
    const int dockY = bottom ? (h - toolDock_->height() - 16) : 14;
    toolDock_->move((w - toolDock_->width()) / 2, dockY);

    if (prefs.value("show_zoom", true).toBool() && !zenMode_) {
        zoomPill_->show();
        zoomPill_->move(16, h - zoomPill_->height() - 16);
    } else {
        zoomPill_->hide();
    }

    if (imageBar_->isVisible()) {
        imageBar_->move((w - imageBar_->width()) / 2, h - imageBar_->height() - (bottom ? 76 : 20));
    }

    if (bgPopoverOpen_) {
        bgPopover_->move(w - bgPopover_->width() - 18, rightPill_->geometry().bottom() + 8);
    }

    if (progressPill_ && progressPill_->isVisible()) {
        progressPill_->move(w - progressPill_->width() - 16, h - progressPill_->height() - 16);
    }

    vScroll_->setGeometry(w - 14, 72, 12, h - 92);
    syncScrollBar();
}

void SlateMainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    relayout();
}

bool SlateMainWindow::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::Leave || event->type() == QEvent::Hide) {
        if (obj == leftPill_ || obj == toolDock_ || obj == rightPill_ ||
            obj == drawer_ || obj == bgPopover_ || obj == imageBar_ || obj == zoomPill_) {
            QTimer::singleShot(0, canvas, [this]() {
                if (canvas && canvas->underMouse()) canvas->updateToolCursor(true);
            });
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

void SlateMainWindow::markDirty(bool dirty) {
    isDirty_ = dirty;
    const QString name = currentFilePath_.isEmpty() ? QStringLiteral("Slate")
                                                    : QStringLiteral("Slate — %1").arg(QFileInfo(currentFilePath_).fileName());
    setWindowTitle(isDirty_ ? (name + QStringLiteral(" •")) : name);
}

bool SlateMainWindow::maybeSaveChanges() {
    if (!isDirty_ || !prefs.value("prompt_save_on_close", true).toBool()) return true;
    const auto res = QMessageBox::question(
        this,
        "Unsaved Changes",
        "You have unsaved changes on this board.\nDo you want to save before continuing?",
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    if (res == QMessageBox::Cancel) return false;
    if (res == QMessageBox::Save) {
        actionSaveBoard(false);
        return !isDirty_;
    }
    return true;
}

void SlateMainWindow::closeEvent(QCloseEvent* event) {
    if (maybeSaveChanges()) event->accept();
    else event->ignore();
}

void SlateMainWindow::actionNewBoard() {
    if (!maybeSaveChanges()) return;
    currentFilePath_.clear();
    canvas->clearBoard();
    applyDocDefaultsToCanvas();
    canvas->resetView();
    markDirty(false);
}

void SlateMainWindow::openFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        canvas->importPdfAsync(path);
        return;
    }
    BoardState state;
    QString err;
    if (!loadSlateFile(path, state, &err)) {
        QMessageBox::warning(this, "Open Failed", err);
        return;
    }
    currentFilePath_ = path;
    canvas->restoreState(state);
    markDirty(false);
}

void SlateMainWindow::actionOpenBoard() {
    if (!maybeSaveChanges()) return;
    const QString path = QFileDialog::getOpenFileName(this, "Open Slate Board", "", "Slate Boards (*.slate);;All Files (*)");
    if (path.isEmpty()) return;
    openFile(path);
}

void SlateMainWindow::actionSaveBoard(bool saveAs) {
    QString path = currentFilePath_;
    if (path.isEmpty() || saveAs) {
        path = QFileDialog::getSaveFileName(this, "Save Slate Board", path.isEmpty() ? "untitled.slate" : path,
                                            "Slate Boards (*.slate)");
        if (path.isEmpty()) return;
        if (!path.endsWith(".slate", Qt::CaseInsensitive)) path += ".slate";
    }
    QString err;
    if (!saveSlateFile(path, canvas->snapshotState(), &err)) {
        QMessageBox::warning(this, "Save Failed", err);
        return;
    }
    currentFilePath_ = path;
    markDirty(false);
}

void SlateMainWindow::actionRemovePdf() {
    if (!canvas->hasPdf()) return;
    canvas->removePdf();
    syncScrollBar();
}

void SlateMainWindow::actionImportPdf() {
    const QString path = QFileDialog::getOpenFileName(this, "Import PDF", "", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    canvas->importPdfAsync(path);
}

void SlateMainWindow::actionInsertImage() {
    const QString path = QFileDialog::getOpenFileName(this, "Insert Image", "", "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
    if (!path.isEmpty()) canvas->insertImageFile(path);
    canvas->setFocus();
    canvas->updateToolCursor();
    canvas->markCursorDirty();
}

void SlateMainWindow::actionExportPdf() {
    const QString path = QFileDialog::getSaveFileName(this, "Export PDF", "slate-export.pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    QString err;
    if (!canvas->exportPdf(path, &err)) QMessageBox::warning(this, "Export PDF Failed", err);
}

void SlateMainWindow::actionExportPng() {
    const QString path = QFileDialog::getSaveFileName(this, "Export PNG", "slate-export.png", "PNG Images (*.png)");
    if (path.isEmpty()) return;
    QString err;
    if (!canvas->exportPng(path, &err)) QMessageBox::warning(this, "Export PNG Failed", err);
}

void SlateMainWindow::actionExportSvg() {
    const QString path = QFileDialog::getSaveFileName(this, "Export SVG", "slate-export.svg", "SVG Files (*.svg)");
    if (path.isEmpty()) return;
    QString err;
    if (!exportSvgFile(path, canvas->snapshotState(), &err)) QMessageBox::warning(this, "Export SVG Failed", err);
}

}  // namespace slate
