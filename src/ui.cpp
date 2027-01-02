#include "ui.h"
#include "color_picker.h"
#include "settings_dialog.h"

#include <QApplication>
#include <QBoxLayout>
#include <QBuffer>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPdfBookmarkModel>
#include <QPdfDocument>
#include <QPdfSearchModel>
#include <QPixmapCache>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSettings>
#include <QShortcut>
#include <QShowEvent>
#include <QWindow>
#include <functional>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#ifdef __GLIBC__
#include <malloc.h>
#endif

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
    if (!secondaryRibbon_) {
        drawFloatingCard(p, QRectF(rect()), theme_, radius_);
        return;
    }
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QColor fill = theme_.isDark ? QColor(22, 25, 34, 238) : QColor(248, 250, 252, 242);
    QColor edge = theme_.isDark ? QColor(255, 255, 255, 34) : QColor(15, 23, 42, 32);
    QColor accentEdge = theme_.accent;
    accentEdge.setAlpha(theme_.isDark ? 95 : 70);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, theme_.isDark ? 72 : 24));
    p.drawRoundedRect(r.translated(0, 2.0), radius_, radius_);
    p.setPen(QPen(edge, 1.0));
    p.setBrush(fill);
    p.drawRoundedRect(r, radius_, radius_);
    p.setPen(QPen(accentEdge, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), std::max(4.0, radius_ - 0.5), std::max(4.0, radius_ - 0.5));
}

SlateTitleBar::SlateTitleBar(const ThemePalette& theme, QWidget* parent)
    : QWidget(parent), theme_(theme) {
    setFixedHeight(36);
    setMouseTracking(true);
}

void SlateTitleBar::setTheme(const ThemePalette& theme) {
    theme_ = theme;
    update();
}

void SlateTitleBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QColor barBg = theme_.isDark ? QColor("#12151E") : QColor("#E4E8F0");
    const QColor sep = theme_.isDark ? QColor(255, 255, 255, 22) : QColor(15, 23, 42, 22);
    p.fillRect(rect(), barBg);
    p.fillRect(QRect(0, height() - 1, width(), 1), sep);
}

void SlateTitleBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (QWidget* w = window()) {
            const Qt::Edges edges = Qt::Edges();
            Q_UNUSED(edges);
            const QPoint gp = event->position().toPoint();
            const bool onChild = childAt(gp) != nullptr && childAt(gp)->objectName() != "docTabBar" &&
                                 childAt(gp)->objectName() != "titleCaptionLbl";
            if (!onChild) {
                pressPos_ = event->globalPosition();
                dragStarted_ = false;
                event->accept();
                return;
            }
        }
    }
    QWidget::mousePressEvent(event);
}

void SlateTitleBar::mouseMoveEvent(QMouseEvent* event) {
    if ((event->buttons() & Qt::LeftButton) && !dragStarted_) {
        if ((event->globalPosition() - pressPos_).manhattanLength() >= 4.0) {
            dragStarted_ = true;
            if (QWidget* w = window()) {
                if (QWindow* wh = w->windowHandle()) {
                    wh->startSystemMove();
                }
            }
            event->accept();
            return;
        }
    }
    QWidget::mouseMoveEvent(event);
}

void SlateTitleBar::mouseReleaseEvent(QMouseEvent* event) {
    dragStarted_ = false;
    QWidget::mouseReleaseEvent(event);
}

void SlateTitleBar::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QPoint lp = event->position().toPoint();
        QWidget* child = childAt(lp);
        if (!child || child->objectName() == "docTabBar" || child->objectName() == "titleCaptionLbl") {
            if (QWidget* w = window()) {
                if (w->isFullScreen()) {
                    if (auto* mw = qobject_cast<SlateMainWindow*>(w)) mw->toggleFullscreen();
                } else if (w->isMaximized()) {
                    w->showNormal();
                } else {
                    w->showMaximized();
                }
            }
            event->accept();
            return;
        }
    }
    QWidget::mouseDoubleClickEvent(event);
}

static QIcon makeTitleCtrlIcon(const QString& kind, const QColor& fg) {
    constexpr int sz = 14;
    constexpr int dpr = 2;
    QPixmap pm(sz * dpr, sz * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, kind == "close");
    p.setPen(QPen(fg, 1.35, Qt::SolidLine, Qt::RoundCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    if (kind == "min") {
        p.drawLine(QPointF(2.5, 7.5), QPointF(11.5, 7.5));
    } else if (kind == "max") {
        p.drawRect(QRectF(2.5, 2.5, 9.0, 9.0));
    } else if (kind == "restore") {
        p.drawRect(QRectF(2.0, 4.5, 7.5, 7.5));
        p.drawPolyline(QPolygonF({QPointF(4.5, 4.5), QPointF(4.5, 2.0), QPointF(12.0, 2.0), QPointF(12.0, 9.5), QPointF(9.5, 9.5)}));
    } else if (kind == "close") {
        p.drawLine(QPointF(3.0, 3.0), QPointF(11.0, 11.0));
        p.drawLine(QPointF(11.0, 3.0), QPointF(3.0, 11.0));
    }
    p.end();
    return QIcon(pm);
}

static QIcon makeStrokeDotIcon(double diameter, const QColor& col) {
    constexpr int sz = 24;
    constexpr int dpr = 2;
    QPixmap pm(sz * dpr, sz * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(col);
    const double r = std::clamp(diameter * 0.5, 1.8, 8.2);
    p.drawEllipse(QPointF(sz * 0.5, sz * 0.5), r, r);
    p.end();
    return QIcon(pm);
}

static QIcon makePlusCircleIcon(int boxPx, const QColor& strokeCol, const QColor& ringCol) {
    constexpr int dpr = 2;
    QPixmap pm(boxPx * dpr, boxPx * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF cr = QRectF(0, 0, boxPx, boxPx).adjusted(1.5, 1.5, -1.5, -1.5);
    QPen ringPen(ringCol, 1.25, Qt::DashLine);
    p.setPen(ringPen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(cr);
    const double cx = boxPx * 0.5;
    const double arm = boxPx * 0.21;
    p.setPen(QPen(strokeCol, 1.8, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(cx - arm, cx), QPointF(cx + arm, cx));
    p.drawLine(QPointF(cx, cx - arm), QPointF(cx, cx + arm));
    p.end();
    return QIcon(pm);
}

static QIcon makeNoFillCircleIcon(int boxPx, const QColor& glyphCol) {
    constexpr int dpr = 2;
    QPixmap pm(boxPx * dpr, boxPx * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double c = boxPx * 0.5;
    const double r = boxPx * 0.26;
    p.setPen(QPen(glyphCol, 1.6, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(c, c), r, r);
    const double d = r * 0.85;
    p.drawLine(QPointF(c - d, c + d), QPointF(c + d, c - d));
    p.end();
    return QIcon(pm);
}

SlateMainWindow::SlateMainWindow(QWidget* parent) : QMainWindow(parent) {
    initSlateResources();
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setWindowTitle("Slate");
    setWindowIcon(QIcon(":/icons/slate-whiteboard.svg"));
    resize(1320, 820);
    setMinimumSize(780, 520);

    loadPrefs();
    theme = prefs.value("theme", "dark").toString() == "light" ? lightTheme() : darkTheme();
    theme = withAccent(theme, prefs.value("accent_color", "#3B82F6").toString());

    auto* shell = new QWidget(this);
    shell->setObjectName("windowShell");
    auto* shellLay = new QVBoxLayout(shell);
    shellLay->setContentsMargins(0, 0, 0, 0);
    shellLay->setSpacing(0);

    buildTitleBar(shell);
    canvas = new SlateCanvas(theme, shell);
    shellLay->addWidget(titleBar_);
    shellLay->addWidget(canvas, 1);
    setCentralWidget(shell);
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
    buildFavoritesBar();
    buildDocTabBar();
    buildSnipBar();
    buildProgressPill();
    backToPdfPill_ = new FloatingCard(theme, 13.0, this);
    backToPdfPill_->setObjectName("backToPdfPill");
    {
        auto* bl = new QHBoxLayout(backToPdfPill_);
        bl->setContentsMargins(6, 4, 6, 4);
        bl->setSpacing(0);
        backToPdfBtn_ = new QPushButton("Back to PDF", backToPdfPill_);
        backToPdfBtn_->setObjectName("backToPdfBtn");
        backToPdfBtn_->setIcon(makeIcon("chevron_left", theme.accent, 15));
        backToPdfBtn_->setCursor(Qt::PointingHandCursor);
        connect(backToPdfBtn_, &QPushButton::clicked, this, [this]() {
            canvas->returnToPdfAtCurrentY(true);
        });
        bl->addWidget(backToPdfBtn_);
        backToPdfPill_->adjustSize();
        backToPdfPill_->hide();
    }
    buildPdfSidebar();
    for (QWidget* card : QVector<QWidget*>{leftPill_, toolDock_, rightPill_, drawer_, bgPopover_, imageBar_, zoomPill_, favoritesBar_, snipBar_, backToPdfPill_, pdfSidebar_}) {
        if (card) card->installEventFilter(this);
    }
    if (canvas) canvas->installEventFilter(this);
    if (titleBar_) titleBar_->installEventFilter(this);
    tabs_.resize(1);
    tabs_[0].title = QStringLiteral("Untitled 1");
    rebuildDocTabBar();
    syncTitleBarControls();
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
                             act == "eraser" || act == "select" || act == "pan" ||
                             act == "shape" || act == "spacer" || act == "snip");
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
    connect(canvas, &SlateCanvas::imageCropModeChanged, this, [this](bool) {
        if (imageBar_ && imageBar_->isVisible()) rebuildImageBar();
        relayout();
    });
    connect(canvas, &SlateCanvas::regionSnipped, this, [this](const QByteArray& png, const QSizeF& worldSize) {
        pendingSnipPng_ = png;
        pendingSnipWorldSize_ = worldSize;
        rebuildSnipBar();
        if (snipBar_) {
            snipBar_->show();
            snipBar_->raise();
        }
        relayout();
    });
    connect(canvas, &SlateCanvas::temporaryToolChanged, this, [this](const QString& key) {
        tempToolHighlight_ = key;
        syncToolButtons();
    });
    connect(canvas, &SlateCanvas::boardModified, this, [this]() {
        if (!restoringTab_) markDirty(true);
    });
    connect(canvas, &SlateCanvas::scrollChanged, this, &SlateMainWindow::syncScrollBar);
    connect(canvas, &SlateCanvas::pdfDocumentAboutToClear, this, [this]() { syncPdfModels(false); });
    connect(canvas, &SlateCanvas::pdfDocumentChanged, this, [this]() {
        pdfThumbCache_.clear();
        syncPdfModels(true);
        syncPdfSidebarVisibility();
    });
    connect(canvas, &SlateCanvas::pdfPagesChanged, this, [this](int cur, int total) {
        updatePageHud(cur, total);
        syncPdfSidebarVisibility();
        if (pdfSidebarOpen_ && pdfThumbList_) {
            const auto pages = canvas->pdfPageItems();
            bool needRebuild = (pdfThumbList_->count() != pages.size());
            if (!needRebuild) {
                for (int i = 0; i < pages.size(); ++i) {
                    const int srcIdx = pages[i] ? pages[i]->pdfPageIndex : -1;
                    if (pdfThumbList_->item(i)->data(Qt::UserRole + 1).toInt() != srcIdx) {
                        needRebuild = true;
                        break;
                    }
                }
            }
            if (needRebuild) rebuildPdfThumbnails();
            else syncPdfThumbSelection(cur);
        }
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
        rebuildDocTabBar();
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
    bindKey("G", [this]() { selectTool("spacer", false); }, true);
    bindKey("X", [this]() { selectTool("snip", false); }, true);
    bindKey("Ctrl+T", [this]() { addNewTab(true); });
    bindKey("Ctrl+W", [this]() { closeTab(activeTabIdx_); });
    bindKey("Ctrl+Tab", [this]() {
        if (tabs_.size() > 1) switchToTab((activeTabIdx_ + 1) % tabs_.size());
    });
    bindKey("Ctrl+Shift+Tab", [this]() {
        if (tabs_.size() > 1) switchToTab((activeTabIdx_ - 1 + tabs_.size()) % tabs_.size());
    });
    for (int i = 0; i < 9; ++i) {
        bindKey(QString("Ctrl+%1").arg(i + 1), [this, i]() {
            if (i < tabs_.size()) switchToTab(i);
        });
    }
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
        if (snipBar_ && snipBar_->isVisible()) {
            snipBar_->hide();
            relayout();
        } else if (drawerOpen_) closeDrawer();
        else if (bgPopoverOpen_) toggleBgPopover();
        else if (pdfSidebarOpen_) togglePdfSidebar();
        else canvas->cancelActiveOrSelection();
    }, true);
    bindKey("Ctrl+F", [this]() {
        if (!canvas->hasPdf()) return;
        if (!pdfSidebarOpen_) togglePdfSidebar(2);
        else setPdfSidebarTab(2);
        if (pdfSearchEdit_) {
            pdfSearchEdit_->setFocus();
            pdfSearchEdit_->selectAll();
        }
    });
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
    bindKey("F11", [this]() { toggleFullscreen(); });

    applyTheme(false);
    canvas->resetView();
    canvas->updateToolCursor();
    relayout();

    autoSaveTimer_.setInterval(30000);
    connect(&autoSaveTimer_, &QTimer::timeout, this, &SlateMainWindow::runAutoSaveTick);
    autoSaveTimer_.start();

    if (!QStandardPaths::isTestModeEnabled()) {
        QTimer::singleShot(120, this, [this]() {
            const QString recPath = recoveryFilePath();
            if (!QFileInfo::exists(recPath)) return;
            QMessageBox box(QMessageBox::Question,
                            "Recover Unsaved Session",
                            "Slate found an auto-saved recovery board from an unexpected shutdown.\nDo you want to restore it?",
                            QMessageBox::NoButton,
                            this);
            auto* restoreBtn = box.addButton("Restore", QMessageBox::AcceptRole);
            restoreBtn->setObjectName("recoveryRestoreBtn");
            auto* discardBtn = box.addButton("Discard", QMessageBox::RejectRole);
            discardBtn->setObjectName("recoveryDiscardBtn");
            box.setDefaultButton(restoreBtn);
            box.exec();
            if (box.clickedButton() == restoreBtn) {
                BoardState st;
                QString err;
                if (loadSlateFile(recPath, st, &err)) {
                    canvas->restoreState(st);
                    markDirty(true);
                } else {
                    QMessageBox::warning(this, "Recovery Failed", err);
                }
            } else {
                Q_UNUSED(discardBtn);
            }
            clearRecoveryFile();
        });
    }
}

SlateMainWindow::~SlateMainWindow() {
    autoSaveTimer_.stop();
    pdfThumbTimer_.stop();
    if (canvas) canvas->blockSignals(true);
    syncPdfModels(false);
}

void SlateMainWindow::loadPrefs() {
    QSettings qs("Slate", "SlateWhiteboard");
    prefs["theme"] = qs.value("theme", "dark");
    prefs["accent_color"] = qs.value("accent_color", "#3B82F6");
    prefs["toolbar_pos"] = qs.value("toolbar_pos", "top");
    prefs["tool_props_mode"] = qs.value("tool_props_mode", "drawer");
    prefs["tool_props_pos"] = qs.value("tool_props_pos", "bottom");
    prefs["cursor_style"] = qs.value("cursor_style", "crosshair");
    prefs["show_zoom"] = qs.value("show_zoom", true);
    prefs["show_scrollbar"] = qs.value("show_scrollbar", true);
    prefs["prompt_save_on_close"] = qs.value("prompt_save_on_close", true);
    prefs["auto_save"] = qs.value("auto_save", true);
    prefs["allow_pdf_only_pan_x"] = qs.value("allow_pdf_only_pan_x", false);
    prefs["start_maximized"] = qs.value("start_maximized", true);
    prefs["show_favorites_bar"] = qs.value("show_favorites_bar", true);
    prefs["tab_bar_mode"] = qs.value("tab_bar_mode", "multi");
    prefs["switch_tab_on_send"] = qs.value("switch_tab_on_send", true);
    prefs["favorite_pen_slots"] = qs.value("favorite_pen_slots", QStringList{
        "pen|auto|4|solid",
        "pen|#F43F5E|4|solid",
        "pen|#38BDF8|4|solid",
        "highlighter|#FDE047|36|solid"
    });
    prefs["recent_files"] = qs.value("recent_files", QStringList{});
    prefs["default_pen_width"] = qs.value("default_pen_width", 4);
    prefs["default_highlighter_width"] = qs.value("default_highlighter_width", 36);
    prefs["default_eraser_radius"] = qs.value("default_eraser_radius", 24);
    prefs["eraser_mode"] = qs.value("eraser_mode", "whole");
    prefs["laser_fade_ms"] = qs.value("laser_fade_ms", 650);
    prefs["pressure_sensitivity"] = qs.value("pressure_sensitivity", true);
    prefs["tilt_sensitivity"] = qs.value("tilt_sensitivity", true);
    prefs["smooth_ink"] = qs.value("smooth_ink", true);
    prefs["stroke_stabilizer"] = qs.value("stroke_stabilizer", 0);
    prefs["pressure_curve"] = qs.value("pressure_curve", 1.0);
    prefs["ink_prediction"] = qs.value("ink_prediction", true);
    prefs["shape_snap"] = qs.value("shape_snap", true);
    prefs["highlighter_snap"] = qs.value("highlighter_snap", true);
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
    prefs["default_pattern_color"] = qs.value("default_pattern_color", "");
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
    const QString patColHex = prefs.value("default_pattern_color", "").toString();
    canvas->patternColor = patColHex.isEmpty() ? QColor() : QColor(patColHex);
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
    canvas->allowPdfOnlyPanX = prefs.value("allow_pdf_only_pan_x", false).toBool();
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
    canvas->tiltSensitivity = prefs.value("tilt_sensitivity", true).toBool();
    canvas->smoothInk = prefs.value("smooth_ink", true).toBool();
    canvas->strokeStabilizer = std::clamp(prefs.value("stroke_stabilizer", 0).toInt(), 0, 100) / 100.0;
    canvas->pressureGamma = std::clamp(prefs.value("pressure_curve", 1.0).toDouble(), 0.5, 2.0);
    canvas->inkPrediction = prefs.value("ink_prediction", true).toBool();
    canvas->shapeSnap = prefs.value("shape_snap", true).toBool();
    canvas->highlighterSnap = prefs.value("highlighter_snap", true).toBool();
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

    for (auto* card : {leftPill_, toolDock_, rightPill_, drawer_, bgPopover_, imageBar_, zoomPill_, favoritesBar_, snipBar_, progressPill_, backToPdfPill_, pdfSidebar_}) {
        if (card) card->setTheme(theme);
    }
    if (titleBar_) titleBar_->setTheme(theme);
    syncTitleBarControls();
    canvas->setTheme(theme, updateCanvasBg);
    canvas->allowPdfOnlyPanX = prefs.value("allow_pdf_only_pan_x", false).toBool();
    canvas->clampPdfOnlyPanOffset();
    canvas->cursorStyle = prefs.value("cursor_style", "crosshair").toString();
    canvas->eraserMode = prefs.value("eraser_mode", "whole").toString();
    canvas->laserFadeMs = prefs.value("laser_fade_ms", 650).toInt();
    canvas->pressureSensitivity = prefs.value("pressure_sensitivity", true).toBool();
    canvas->tiltSensitivity = prefs.value("tilt_sensitivity", true).toBool();
    canvas->smoothInk = prefs.value("smooth_ink", true).toBool();
    canvas->strokeStabilizer = std::clamp(prefs.value("stroke_stabilizer", 0).toInt(), 0, 100) / 100.0;
    canvas->pressureGamma = std::clamp(prefs.value("pressure_curve", 1.0).toDouble(), 0.5, 2.0);
    canvas->inkPrediction = prefs.value("ink_prediction", true).toBool();
    canvas->shapeSnap = prefs.value("shape_snap", true).toBool();
    canvas->highlighterSnap = prefs.value("highlighter_snap", true).toBool();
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
        "QSlider::groove:vertical { width: 5px; background: %3; border-radius: 2px; }"
        "QSlider::handle:vertical { width: 14px; height: 14px; margin: 0 -5px; border-radius: 7px; background: %4; }"
        "QSlider::sub-page:vertical { background: %4; border-radius: 2px; }"
    ).arg(fg, hov, trackBg, acc);
    for (auto* card : {leftPill_, rightPill_, zoomPill_, favoritesBar_, snipBar_, drawer_, imageBar_, progressPill_}) {
        if (card && card->styleSheet() != qss) card->setStyleSheet(qss);
    }
    rebuildDocTabBar();
    if (snipBar_ && snipBar_->isVisible()) rebuildSnipBar();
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
    if (pdfBtn_) pdfBtn_->setIcon(makeIcon("sidebar", pdfSidebarOpen_ ? theme.accent : theme.text, 18));
    if (leftPdfSep_) leftPdfSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    if (pdfSidebar_) {
        const QString itemBg = theme.isDark ? "#252936" : "#F1F5F9";
        const QString bd = theme.isDark ? "#353A4A" : "#CBD5E1";
        const QString inBg = theme.isDark ? "#1C1F2A" : "#F8FAFC";
        const QString sbTrack = theme.isDark ? "#1E222D" : "#E2E8F0";
        const QString sbHandle = theme.isDark ? "#525C72" : "#94A3B8";
        const QString sbHover = theme.isDark ? "#6B768F" : "#64748B";
        pdfSidebar_->setStyleSheet(QString(
            "QLabel { color: %1; background: transparent; }"
            "QToolButton { background: transparent; border: none; border-radius: 7px; padding: 4px 7px; color: %1; font-size: 12px; font-weight: 600; }"
            "QToolButton:hover { background: %2; }"
            "QLineEdit { background: %3; color: %1; border: 1px solid %4; border-radius: 7px; padding: 5px 8px; font-size: 12px; }"
            "QLineEdit:focus { border-color: %5; }"
            "QListWidget, QTreeView { background: transparent; color: %1; border: none; outline: none; font-size: 12px; }"
            "QAbstractScrollArea::corner { background: transparent; border: none; }"
            "QListWidget::item { border-radius: 8px; padding: 5px; background: %6; margin: 2px 0px; }"
            "QListWidget::item:selected { background: %5; color: #FFFFFF; }"
            "QTreeView::item { padding: 4px 6px; border-radius: 5px; }"
            "QTreeView::item:selected { background: %5; color: #FFFFFF; }"
            "QScrollBar:vertical { width: 8px; background: %7; border: none; border-radius: 4px; margin: 0px; }"
            "QScrollBar::handle:vertical { background: %8; border: none; border-radius: 4px; min-height: 30px; }"
            "QScrollBar::handle:vertical:hover { background: %9; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: transparent; subcontrol-origin: margin; }"
            "QScrollBar::up-arrow:vertical, QScrollBar::down-arrow:vertical { width: 0px; height: 0px; image: none; border: none; background: transparent; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; border: none; }"
            "QScrollBar:horizontal { height: 8px; background: %7; border: none; border-radius: 4px; margin: 0px; }"
            "QScrollBar::handle:horizontal { background: %8; border: none; border-radius: 4px; min-width: 30px; }"
            "QScrollBar::handle:horizontal:hover { background: %9; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0px; height: 0px; border: none; background: transparent; subcontrol-origin: margin; }"
            "QScrollBar::left-arrow:horizontal, QScrollBar::right-arrow:horizontal { width: 0px; height: 0px; image: none; border: none; background: transparent; }"
            "QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; border: none; }"
        ).arg(fg, hov, inBg, bd, acc, itemBg, sbTrack, sbHandle, sbHover));
        setPdfSidebarTab(pdfSidebarTab_);
        if (auto* prevB = pdfSidebar_->findChild<QToolButton*>("pdfSearchPrevBtn")) {
            prevB->setIcon(makeIcon("chevron_left", theme.text, 15));
        }
        if (auto* nextB = pdfSidebar_->findChild<QToolButton*>("pdfSearchNextBtn")) {
            nextB->setIcon(makeIcon("chevron_right", theme.text, 15));
        }
        if (thumbSendBtn_) {
            thumbSendBtn_->setStyleSheet(QString("QPushButton { background: %1; color: #FFFFFF; border: none; border-radius: 7px; padding: 6px 10px; font-size: 12px; font-weight: 600; }")
                                             .arg(acc));
        }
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
    if (backToPdfPill_ && backToPdfBtn_) {
        backToPdfBtn_->setIcon(makeIcon("chevron_left", theme.accent, 15));
        backToPdfBtn_->setStyleSheet(QString(
            "QPushButton { background: transparent; color: %1; border: none; border-radius: 9px; padding: 4px 10px 4px 6px; font-size: 12px; font-weight: 600; }"
            "QPushButton:hover { background: %2; }"
        ).arg(fg, hov));
        backToPdfPill_->adjustSize();
    }
    if (vScroll_) {
        const QString vTrack = theme.isDark ? "#1C202B" : "#CBD5E1";
        const QString vHandle = theme.isDark ? "#525C72" : "#64748B";
        const QString vHover = theme.isDark ? "#6B768F" : "#475569";
        vScroll_->setStyleSheet(QString(
            "QScrollBar:vertical { width: 10px; background: %1; border: none; border-radius: 5px; margin: 0px; padding: 0px; }"
            "QScrollBar::handle:vertical { background: %2; border: none; border-radius: 5px; min-height: 36px; }"
            "QScrollBar::handle:vertical:hover { background: %3; }"
            "QScrollBar::handle:vertical:pressed { background: %4; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { width: 0px; height: 0px; border: none; background: transparent; subcontrol-origin: margin; }"
            "QScrollBar::up-arrow:vertical, QScrollBar::down-arrow:vertical { width: 0px; height: 0px; image: none; border: none; background: transparent; }"
            "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; border: none; }"
        ).arg(vTrack, vHandle, vHover, acc));
    }
    if (imageBar_ && imageBar_->isVisible()) rebuildImageBar();

    syncToolBarOrientation();
    syncToolButtons();
    rebuildFavoritesBar();
    if (isToolPropsPinned()) {
        drawerOpen_ = false;
        populateDrawer();
        drawer_->setVisible(!zenMode_);
    } else if (drawerOpen_) {
        populateDrawer();
    } else if (drawer_) {
        drawer_->setSecondaryRibbon(false);
        drawer_->setRadius(15.0);
        drawer_->hide();
    }
    if (bgPopoverOpen_) rebuildBgPopoverContent();
    relayout();
}

void SlateMainWindow::buildTopBars() {
    // Left pill: Menu | Slate | [PDF Sidebar]
    leftPill_ = new FloatingCard(theme, 15.0, this);
    auto* ll = new QHBoxLayout(leftPill_);
    ll->setContentsMargins(10, 8, 12, 8);
    ll->setSpacing(6);
    auto* menuBtn = new QToolButton(leftPill_);
    menuBtn->setIcon(makeIcon("menu", theme.text, 19));
    menuBtn->setFixedSize(32, 32);
    menuBtn->setToolTip("Menu");
    connect(menuBtn, &QToolButton::clicked, this, &SlateMainWindow::showMenu);
    auto* brand = new QLabel("Slate", leftPill_);
    brand->setStyleSheet("font-size: 14px; font-weight: 700; padding-left: 2px;");

    leftPdfSep_ = new QWidget(leftPill_);
    leftPdfSep_->setFixedSize(1, 18);
    leftPdfSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    leftPdfSep_->hide();

    pdfBtn_ = new QToolButton(leftPill_);
    pdfBtn_->setObjectName("pdfSidebarToggleBtn");
    pdfBtn_->setIcon(makeIcon("sidebar", theme.text, 18));
    pdfBtn_->setFixedSize(30, 30);
    pdfBtn_->setToolTip("PDF Navigator: Pages, Outline & Search (Ctrl+F)");
    pdfBtn_->hide();
    connect(pdfBtn_, &QToolButton::clicked, this, [this]() { togglePdfSidebar(); });

    ll->addWidget(menuBtn);
    ll->addWidget(brand);
    ll->addWidget(leftPdfSep_);
    ll->addWidget(pdfBtn_);

    leftTabSep_ = new QWidget(leftPill_);
    leftTabSep_->setFixedSize(1, 18);
    leftTabSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    leftTabSep_->hide();

    tabsFsBtn_ = new QToolButton(leftPill_);
    tabsFsBtn_->setObjectName("tabsFullscreenBtn");
    tabsFsBtn_->setCursor(Qt::PointingHandCursor);
    tabsFsBtn_->setToolTip("Switch Tab in Fullscreen (Ctrl+Tab / Ctrl+1..9)");
    tabsFsBtn_->hide();
    connect(tabsFsBtn_, &QToolButton::clicked, this, [this]() { showTabsPopupMenu(tabsFsBtn_); });

    ll->addWidget(leftTabSep_);
    ll->addWidget(tabsFsBtn_);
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
    fsBtn->setObjectName("fullscreenBtn");
    fsBtn->setIcon(makeIcon("fullscreen", theme.text, 19));
    fsBtn->setFixedSize(32, 32);
    fsBtn->setToolTip("Fullscreen (F11)");
    connect(fsBtn, &QToolButton::clicked, this, &SlateMainWindow::toggleFullscreen);

    rl->addWidget(bgBtn_);
    rl->addWidget(themeBtn_);
    rl->addWidget(zenBtn);
    rl->addWidget(fsBtn);
    rightPill_->adjustSize();
}

bool SlateMainWindow::isToolPropsPinned() const {
    return prefs.value("tool_props_mode", "drawer").toString() == "pinned";
}

QString SlateMainWindow::resolvedMainToolbarPos() const {
    const QString p = prefs.value("toolbar_pos", "top").toString();
    if (p == "top" || p == "bottom" || p == "left" || p == "right") return p;
    return QStringLiteral("top");
}

QString SlateMainWindow::resolvedToolPropsPos() const {
    const QString m = resolvedMainToolbarPos();
    const QString p = prefs.value("tool_props_pos", "bottom").toString();
    if ((p == "top" || p == "bottom" || p == "left" || p == "right") && p != m) return p;
    if (m == "top") return QStringLiteral("bottom");
    if (m == "bottom") return QStringLiteral("top");
    if (m == "left") return QStringLiteral("right");
    return QStringLiteral("left");
}

void SlateMainWindow::buildToolBar() {
    toolDock_ = new FloatingCard(theme, 16.0, this);
    toolDockLay_ = new QBoxLayout(QBoxLayout::LeftToRight, toolDock_);
    toolDockSeps_.clear();

    const QVector<std::pair<QString, QString>> tools = {
        {"select", "Select (S)"}, {"pan", "Pan (M)"},
        {"|", ""},
        {"pen", "Pen (P)"}, {"laser", "Laser Pointer (K)"},
        {"shape", "Shapes (R)"}, {"eraser", "Eraser (E)"}, {"spacer", "Insert Space (G)"}, {"snip", "Snip Area to Tab (X)"},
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
            toolDockLay_->addWidget(sep);
            toolDockSeps_.append(sep);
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
        toolDockLay_->addWidget(btn);
        toolButtons_[key] = btn;
    }
    syncToolBarOrientation();
}

void SlateMainWindow::syncToolBarOrientation() {
    if (!toolDock_ || !toolDockLay_) return;
    const QString pos = resolvedMainToolbarPos();
    const bool vertical = (pos == "left" || pos == "right");
    toolDockLay_->setDirection(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    toolDockLay_->setContentsMargins(vertical ? 8 : 12, vertical ? 12 : 8, vertical ? 8 : 12, vertical ? 12 : 8);
    toolDockLay_->setSpacing(4);
    for (QWidget* sep : toolDockSeps_) {
        if (!sep) continue;
        sep->setFixedSize(vertical ? QSize(24, 1) : QSize(1, 24));
        sep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    }
    toolDockLay_->invalidate();
    toolDockLay_->activate();
    toolDock_->adjustSize();
}

static QIcon makeToolIconWithColorBar(const QString& iconKey, const QColor& fg,
                                         const QString& colorHex, bool isActive, bool isDark) {
    constexpr int sz = 28;
    constexpr int dpr = 2;
    QPixmap pm(sz * dpr, sz * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPixmap glyph = makeIcon(iconKey, fg, 20).pixmap(20, 20);
    p.drawPixmap(QRectF(4.0, 2.0, 20.0, 20.0), glyph, QRectF(glyph.rect()));

    const QRectF bar(7.0, 23.6, 14.0, 2.8);
    if (colorHex.compare("rainbow", Qt::CaseInsensitive) == 0) {
        QLinearGradient grad(bar.left(), bar.top(), bar.right(), bar.top());
        grad.setColorAt(0.0, QColor("#F43F5E"));
        grad.setColorAt(0.25, QColor("#F59E0B"));
        grad.setColorAt(0.5, QColor("#10B981"));
        grad.setColorAt(0.75, QColor("#3B82F6"));
        grad.setColorAt(1.0, QColor("#A855F7"));
        p.setBrush(grad);
    } else {
        QColor c(colorHex);
        if (!c.isValid()) c = fg;
        c.setAlpha(255);
        p.setBrush(c);
    }
    const QColor border = isActive
                              ? (isDark ? QColor(255, 255, 255, 130) : QColor(15, 23, 42, 120))
                              : (isDark ? QColor(255, 255, 255, 85) : QColor(15, 23, 42, 80));
    p.setPen(QPen(border, 0.8));
    p.drawRoundedRect(bar, 1.5, 1.5);
    p.end();
    return QIcon(pm);
}

void SlateMainWindow::syncToolButtons() {
    const QString activeRaw = !tempToolHighlight_.isEmpty() ? tempToolHighlight_ : canvas->tool;
    const QString active = (activeRaw == "highlighter") ? QStringLiteral("pen") : activeRaw;
    const QString acc = theme.accent.name();
    QColor actFillCol = theme.accent;
    actFillCol.setAlpha(theme.isDark ? 56 : 36);
    const QString actFill = actFillCol.name(QColor::HexArgb);
    QColor actHoverCol = theme.accent;
    actHoverCol.setAlpha(theme.isDark ? 78 : 52);
    const QString actHover = actHoverCol.name(QColor::HexArgb);
    const QString hov = theme.hoverBg.name(QColor::HexArgb);
    const auto& notes = stickyColors();
    for (auto it = toolButtons_.cbegin(); it != toolButtons_.cend(); ++it) {
        const QString key = it.key();
        const bool isAct = (key == active);
        const QString iconKey = (key == "shape") ? canvas->shapeType
                                : (key == "pen") ? canvas->penKind
                                : key;
        const QColor fg = theme.text;
        if (key == "pen") {
            const QString col = (canvas->penKind == "highlighter") ? canvas->highlighterColor : canvas->strokeColor;
            it.value()->setIconSize(QSize(28, 28));
            it.value()->setIcon(makeToolIconWithColorBar(iconKey, fg, col, isAct, theme.isDark));
        } else if (key == "shape" || key == "text") {
            const QString col = canvas->strokeColor.compare("rainbow", Qt::CaseInsensitive) == 0
                                    ? QStringLiteral("#38BDF8")
                                    : canvas->strokeColor;
            it.value()->setIconSize(QSize(28, 28));
            it.value()->setIcon(makeToolIconWithColorBar(iconKey, fg, col, isAct, theme.isDark));
        } else if (key == "note" && !notes.isEmpty()) {
            const QString col = notes[canvas->noteColorIdx % notes.size()].first;
            it.value()->setIconSize(QSize(28, 28));
            it.value()->setIcon(makeToolIconWithColorBar(iconKey, fg, col, isAct, theme.isDark));
        } else {
            it.value()->setIconSize(QSize(22, 22));
            it.value()->setIcon(makeIcon(iconKey, fg, 22));
        }
        it.value()->setStyleSheet(QString(
            "QToolButton { background: %1; border: %2; border-radius: 10px; padding: 3px; }"
            "QToolButton:hover { background: %3; }"
        ).arg(isAct ? actFill : QStringLiteral("transparent"),
              isAct ? QString("2px solid %1").arg(acc) : QStringLiteral("none"),
              isAct ? actHover : hov));
    }
}

void SlateMainWindow::buildDrawer() {
    drawer_ = new FloatingCard(theme, 15.0, this);
    drawer_->setObjectName("toolPropsBar");
    drawer_->hide();
    drawerAnim_ = new QPropertyAnimation(drawer_, "geometry", this);
    drawerAnim_->setDuration(150);
    drawerAnim_->setEasingCurve(QEasingCurve::OutQuad);
    connect(drawerAnim_, &QPropertyAnimation::finished, this, [this]() {
        if (!isToolPropsPinned() && !drawerOpen_) drawer_->hide();
    });
}

void SlateMainWindow::populateDrawer() {
    const bool pinned = isToolPropsPinned();
    const QString t = canvas->tool;
    if (!pinned && (t == "pan" || t == "laser" || t == "spacer" || t == "snip")) {
        if (drawerOpen_) closeDrawer();
        return;
    }
    if (drawer_->layout()) {
        clearLayoutRecursive(drawer_->layout());
        delete drawer_->layout();
    }

    const QString posEdge = pinned ? resolvedToolPropsPos() : resolvedMainToolbarPos();
    const bool vertical = (posEdge == "left" || posEdge == "right");

    drawer_->setSecondaryRibbon(pinned);
    drawer_->setRadius(pinned ? 14.0 : 15.0);

    auto* lay = new QBoxLayout(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, drawer_);
    if (pinned) {
        lay->setContentsMargins(vertical ? 8 : 14, vertical ? 12 : 7, vertical ? 8 : 14, vertical ? 12 : 7);
        lay->setSpacing(vertical ? 6 : 7);
    } else {
        lay->setContentsMargins(vertical ? 10 : 15, vertical ? 13 : 9, vertical ? 10 : 15, vertical ? 13 : 9);
        lay->setSpacing(vertical ? 7 : 8);
    }

    const int swSize = pinned ? 24 : 26;
    const int btnH = pinned ? 30 : 32;
    const QString chipFont = pinned ? QStringLiteral("12px") : QStringLiteral("12px");

    auto addSep = [&]() {
        auto* sep = new QWidget(drawer_);
        sep->setFixedSize(vertical ? QSize(pinned ? 22 : 24, 1) : QSize(1, pinned ? 20 : 22));
        sep->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
        lay->addWidget(sep, 0, Qt::AlignCenter);
        sep->show();
    };

    if (pinned) {
        QString badgeText = t.toUpper();
        if (t == "pen" && canvas->penKind == "highlighter") badgeText = QStringLiteral("HIGHLIGHT");
        else if (t == "shape") badgeText = QStringLiteral("SHAPE");
        else if (t == "note") badgeText = QStringLiteral("NOTE");
        else if (t == "snip") badgeText = QStringLiteral("SNIP");
        auto* tag = new QLabel(vertical ? badgeText.left(3) : badgeText, drawer_);
        tag->setObjectName("toolPropsBadge");
        tag->setAlignment(Qt::AlignCenter);
        QColor tagBg = theme.accent;
        tagBg.setAlpha(theme.isDark ? 46 : 30);
        tag->setStyleSheet(QString("background: %1; color: %2; border-radius: 7px; padding: 4px 9px; font-size: 11px; font-weight: 700; letter-spacing: 0.4px;")
                               .arg(tagBg.name(QColor::HexArgb), theme.accent.name()));
        lay->addWidget(tag, 0, Qt::AlignCenter);
        tag->show();
        addSep();
    }

    auto refreshDrawerSoon = [this]() {
        QTimer::singleShot(0, this, [this]() {
            if (isToolPropsPinned() || drawerOpen_) populateDrawer();
        });
    };

    auto positionDrawerWidget = [this, pinned, posEdge]() {
        if (pinned) {
            if (!zenMode_) {
                drawer_->show();
                relayout();
            }
            return;
        }
        if (!drawerOpen_) return;
        const QRect dockR = toolDock_->geometry();
        const int dw = drawer_->width();
        const int dh = drawer_->height();
        int x = 12, y = 12;
        if (posEdge == "bottom") {
            x = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, width() - dw - 12));
            y = dockR.top() - dh - 6;
        } else if (posEdge == "left") {
            x = dockR.right() + 8;
            y = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, height() - dh - 12));
        } else if (posEdge == "right") {
            x = dockR.left() - dw - 8;
            y = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, height() - dh - 12));
        } else {
            x = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, width() - dw - 12));
            y = dockR.bottom() + 6;
        }
        drawer_->move(x, y);
        drawer_->raise();
        drawer_->update();
        canvas->update();
    };

    auto finishBar = [&]() {
        lay->invalidate();
        lay->activate();
        drawer_->adjustSize();
        positionDrawerWidget();
    };

    if (t == "pan" || t == "laser" || t == "spacer" || t == "snip") {
        QString msg = "Drag canvas to pan";
        if (t == "laser") msg = QString("Fade %1 ms").arg(canvas->laserFadeMs);
        else if (t == "spacer") msg = "Drag vertically to shift content";
        else if (t == "snip") msg = "Drag rectangle to copy or send to tab";
        auto* info = new QLabel(vertical ? (t == "snip" ? QStringLiteral("Snip") : QStringLiteral("Move")) : msg, drawer_);
        info->setStyleSheet(QString("font-size: 11px; color: %1; padding: 2px 4px;").arg(theme.textMuted.name()));
        lay->addWidget(info, 0, Qt::AlignCenter);
        info->show();
        finishBar();
        return;
    }

    if (t == "select") {
        auto addSelChip = [&](const QString& mode, const QString& label) {
            auto* b = new QToolButton(drawer_);
            b->setText(label);
            const bool sel = (canvas->selectMode == mode);
            b->setStyleSheet(QString("padding: 4px 10px; border-radius: 7px; font-size: %1; font-weight: 600; background: %2; color: %3;")
                                 .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, mode, refreshDrawerSoon]() {
                canvas->selectMode = mode;
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        };
        addSelChip("rect", "Marquee");
        addSelChip("lasso", "Lasso");
        finishBar();
        return;
    }

    if (t == "note") {
        const auto& pairs = stickyColors();
        const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
        for (int i = 0; i < pairs.size(); ++i) {
            auto* b = new QToolButton(drawer_);
            b->setFixedSize(swSize, swSize);
            const bool sel = (canvas->noteColorIdx % pairs.size()) == i;
            b->setStyleSheet(QString("QToolButton { background: %1; border-radius: %2px; border: %3px solid %4; padding: 0; }")
                                 .arg(pairs[i].first, QString::number(swSize / 2), sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
            connect(b, &QToolButton::clicked, this, [this, i, refreshDrawerSoon]() {
                canvas->noteColorIdx = i;
                syncToolButtons();
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }
        addSep();
        for (const auto& sp : QVector<std::pair<int, QString>>{{13, "S"}, {15, "M"}, {20, "L"}}) {
            auto* b = new QToolButton(drawer_);
            b->setText(sp.second);
            const bool sel = canvas->noteFontSize == sp.first;
            b->setStyleSheet(QString("padding: 3px 8px; border-radius: 6px; font-size: %1; font-weight: 600; background: %2; color: %3;")
                                 .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz = sp.first, refreshDrawerSoon]() {
                canvas->noteFontSize = sz;
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }
        finishBar();
        return;
    }

    const bool isPenTool = (t == "pen" || t == "highlighter");
    const bool isHl = (t == "highlighter") || (t == "pen" && canvas->penKind == "highlighter");
    const bool isShape = (t == "shape");
    const QString effShape = isShape ? canvas->shapeType : t;
    const bool isClosedShape = (effShape == "rect" || effShape == "ellipse" || effShape == "diamond" || effShape == "triangle");
    const bool isPenLike = (isPenTool || t == "rainbow" || t == "text" ||
                            isShape || isClosedShape || t == "line" || t == "arrow");

    if (isPenTool) {
        const QVector<std::pair<QString, QString>> penDefs = {
            {"pen", "Pen (P)"},
            {"highlighter", "Highlighter (H)"},
        };
        for (const auto& pd : penDefs) {
            auto* pb = new QToolButton(drawer_);
            pb->setObjectName(QString("penPick_%1").arg(pd.first));
            pb->setFixedSize(pinned ? 30 : 32, btnH);
            pb->setIconSize(QSize(pinned ? 17 : 18, pinned ? 17 : 18));
            pb->setToolTip(pd.second);
            const bool sel = (canvas->penKind == pd.first);
            pb->setIcon(makeIcon(pd.first, sel ? Qt::white : theme.text, pinned ? 17 : 18));
            pb->setStyleSheet(QString("QToolButton { border-radius: 8px; background: %1; padding: 0; }")
                                  .arg(sel ? theme.accent.name() : "transparent"));
            connect(pb, &QToolButton::clicked, this, [this, pk = pd.first, refreshDrawerSoon]() {
                canvas->tool = "pen";
                canvas->penKind = pk;
                if (pk != "highlighter") canvas->lastInkPenKind = pk;
                canvas->markCursorDirty();
                syncToolButtons();
                refreshDrawerSoon();
            });
            lay->addWidget(pb, 0, Qt::AlignCenter);
            pb->show();
        }
        addSep();
    }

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
            sb->setFixedSize(pinned ? 30 : 32, btnH);
            sb->setIconSize(QSize(pinned ? 17 : 18, pinned ? 17 : 18));
            sb->setToolTip(sd.second);
            const bool sel = (canvas->shapeType == sd.first);
            sb->setIcon(makeIcon(sd.first, sel ? Qt::white : theme.text, pinned ? 17 : 18));
            sb->setStyleSheet(QString("QToolButton { border-radius: 8px; background: %1; padding: 0; }")
                                  .arg(sel ? theme.accent.name() : "transparent"));
            connect(sb, &QToolButton::clicked, this, [this, sk = sd.first, refreshDrawerSoon]() {
                canvas->shapeType = sk;
                syncToolButtons();
                refreshDrawerSoon();
            });
            lay->addWidget(sb, 0, Qt::AlignCenter);
            sb->show();
        }
        addSep();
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
            b->setFixedSize(swSize, swSize);
            const bool sel = current.compare(hex, Qt::CaseInsensitive) == 0;
            b->setStyleSheet(QString("QToolButton { background: %1; border-radius: %2px; border: %3px solid %4; padding: 0; }")
                                 .arg(hex, QString::number(swSize / 2), sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
            connect(b, &QToolButton::clicked, this, [this, isHl, hex, refreshDrawerSoon]() {
                if (isHl) canvas->highlighterColor = hex;
                else canvas->strokeColor = hex;
                canvas->markCursorDirty();
                syncToolButtons();
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }
        if (t == "pen" && !isHl) {
            auto* rb = new QToolButton(drawer_);
            rb->setObjectName("penColor_rainbow");
            rb->setFixedSize(swSize, swSize);
            rb->setToolTip("Rainbow Ink");
            const bool sel = current.compare("rainbow", Qt::CaseInsensitive) == 0;
            rb->setStyleSheet(QString(
                "QToolButton { background: qlineargradient(x1:0,y1:0,x2:1,y2:1,"
                "stop:0 #F43F5E, stop:0.25 #F59E0B, stop:0.5 #10B981, stop:0.75 #3B82F6, stop:1 #A855F7);"
                "border-radius: %1px; border: %2px solid %3; padding: 0; }"
            ).arg(QString::number(swSize / 2), sel ? "2" : "1", sel ? "#FFFFFF" : ringOff));
            connect(rb, &QToolButton::clicked, this, [this, refreshDrawerSoon]() {
                canvas->strokeColor = "rainbow";
                canvas->markCursorDirty();
                syncToolButtons();
                refreshDrawerSoon();
            });
            lay->addWidget(rb, 0, Qt::AlignCenter);
            rb->show();
        }
        auto* custom = new QToolButton(drawer_);
        custom->setFixedSize(swSize, swSize);
        custom->setIconSize(QSize(swSize, swSize));
        custom->setIcon(makePlusCircleIcon(swSize, theme.text, theme.textMuted));
        custom->setToolTip("Custom Color");
        custom->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: %1px; padding: 0; } QToolButton:hover { background: %2; }")
                                  .arg(swSize / 2).arg(theme.hoverBg.name(QColor::HexArgb)));
        connect(custom, &QToolButton::clicked, this, [this, isHl]() {
            const QString initCol = (isHl ? canvas->highlighterColor
                                          : (canvas->strokeColor == "rainbow" ? "#38BDF8" : canvas->strokeColor));
            const QColor c = SlateColorPickerDialog::getColor(QColor(initCol), theme, this, "Pick Ink Color");
            if (c.isValid()) {
                if (isHl) canvas->highlighterColor = c.name();
                else canvas->strokeColor = c.name();
                canvas->markCursorDirty();
                syncToolButtons();
                populateDrawer();
            }
        });
        lay->addWidget(custom, 0, Qt::AlignCenter);
        custom->show();
    }

    if (t == "text") {
        addSep();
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
            fb->setStyleSheet(QString("padding: 3px 7px; border-radius: 6px; font-size: %1; font-weight: 600; background: %2; color: %3;")
                                  .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(fb, &QToolButton::clicked, this, [this, fam = fp.second, refreshDrawerSoon]() {
                canvas->textFont = fam;
                refreshDrawerSoon();
            });
            lay->addWidget(fb, 0, Qt::AlignCenter);
            fb->show();
        }
        addSep();

        for (int sz : {16, 22, 30, 40}) {
            auto* b = new QToolButton(drawer_);
            b->setText(QString::number(sz));
            const bool sel = canvas->textSize == sz;
            b->setStyleSheet(QString("padding: 3px 7px; border-radius: 6px; font-size: %1; font-weight: 600; background: %2; color: %3;")
                                 .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz, refreshDrawerSoon]() {
                canvas->textSize = sz;
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }
        auto* boldBtn = new QToolButton(drawer_);
        boldBtn->setText("B");
        boldBtn->setToolTip("Bold text");
        boldBtn->setStyleSheet(QString("padding: 3px 9px; border-radius: 6px; font-size: %1; font-weight: 800; background: %2; color: %3;")
                                   .arg(chipFont, canvas->textBold ? theme.accent.name() : "transparent",
                                        canvas->textBold ? "#FFFFFF" : theme.text.name()));
        connect(boldBtn, &QToolButton::clicked, this, [this, refreshDrawerSoon]() {
            canvas->textBold = !canvas->textBold;
            refreshDrawerSoon();
        });
        lay->addWidget(boldBtn, 0, Qt::AlignCenter);
        boldBtn->show();
        finishBar();
        return;
    }

    if (isHl) {
        addSep();
        const QVector<int> sizes = {20, 32, 46, 64};
        for (int sz : sizes) {
            auto* b = new QToolButton(drawer_);
            b->setText(QString::number(sz));
            const bool sel = qRound(canvas->highlighterWidth) == sz;
            b->setStyleSheet(QString("padding: 3px 7px; border-radius: 6px; font-size: %1; font-weight: 600; background: %2; color: %3;")
                                 .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, sz, refreshDrawerSoon]() {
                canvas->highlighterWidth = sz;
                canvas->markCursorDirty();
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }
        auto* hlOpSlider = new QSlider(vertical ? Qt::Vertical : Qt::Horizontal, drawer_);
        hlOpSlider->setRange(15, 75);
        hlOpSlider->setValue(qRound(canvas->highlighterOpacity * 100.0));
        if (vertical) hlOpSlider->setFixedHeight(60);
        else hlOpSlider->setFixedWidth(pinned ? 62 : 72);
        hlOpSlider->setToolTip("Highlighter Opacity");
        connect(hlOpSlider, &QSlider::valueChanged, this, [this](int v) {
            canvas->highlighterOpacity = v / 100.0;
        });
        lay->addWidget(hlOpSlider, 0, Qt::AlignCenter);
        hlOpSlider->show();
    } else if (isPenLike) {
        addSep();
        const QVector<double> sizes = {2.0, 4.0, 7.0, 12.0};
        const QVector<double> dotDiams = {5.0, 7.5, 10.5, 14.5};
        for (int i = 0; i < sizes.size(); ++i) {
            const double sz = sizes[i];
            auto* b = new QToolButton(drawer_);
            const int bSz = pinned ? 28 : 30;
            b->setFixedSize(bSz, bSz);
            b->setIconSize(QSize(24, 24));
            const bool sel = std::abs(canvas->strokeWidth - sz) < 0.8;
            b->setIcon(makeStrokeDotIcon(dotDiams[i], sel ? Qt::white : theme.text));
            b->setStyleSheet(QString("QToolButton { border-radius: 8px; background: %1; padding: 0; }")
                                 .arg(sel ? theme.accent.name() : "transparent"));
            b->setToolTip(QString("Stroke Width: %1 px").arg(qRound(sz)));
            connect(b, &QToolButton::clicked, this, [this, sz, refreshDrawerSoon]() {
                canvas->strokeWidth = sz;
                canvas->updateToolCursor();
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }

        const QVector<std::pair<QString, QString>> styles = {{"solid", "—"}, {"dashed", "--"}, {"dotted", "···"}};
        for (const auto& sp : styles) {
            auto* b = new QToolButton(drawer_);
            b->setText(sp.second);
            b->setFixedHeight(btnH);
            const bool sel = canvas->strokeStyle == sp.first;
            b->setStyleSheet(QString("QToolButton { padding: 0 9px; border-radius: 8px; font-size: %1; background: %2; color: %3; font-weight: 700; }")
                                 .arg(chipFont, sel ? theme.accent.name() : "transparent", sel ? "#FFFFFF" : theme.text.name()));
            connect(b, &QToolButton::clicked, this, [this, st = sp.first, refreshDrawerSoon]() {
                canvas->strokeStyle = st;
                refreshDrawerSoon();
            });
            lay->addWidget(b, 0, Qt::AlignCenter);
            b->show();
        }

        auto* opSlider = new QSlider(vertical ? Qt::Vertical : Qt::Horizontal, drawer_);
        opSlider->setRange(15, 100);
        opSlider->setValue(qRound(canvas->strokeOpacity * 100.0));
        if (vertical) opSlider->setFixedHeight(74);
        else opSlider->setFixedWidth(pinned ? 82 : 88);
        opSlider->setToolTip("Opacity");
        connect(opSlider, &QSlider::valueChanged, this, [this](int v) {
            canvas->strokeOpacity = v / 100.0;
        });
        lay->addWidget(opSlider, 0, Qt::AlignCenter);
        opSlider->show();

        if (isClosedShape) {
            addSep();

            auto* fillLbl = new QLabel("Fill", drawer_);
            fillLbl->setStyleSheet("font-size: 12px; font-weight: 600;");
            lay->addWidget(fillLbl, 0, Qt::AlignCenter);
            fillLbl->show();

            const QString ringOff = theme.isDark ? "rgba(255,255,255,80)" : "rgba(15,23,42,75)";
            constexpr int fillSwSz = 24;
            auto* noneFill = new QToolButton(drawer_);
            noneFill->setFixedSize(fillSwSz, fillSwSz);
            noneFill->setIconSize(QSize(fillSwSz, fillSwSz));
            noneFill->setIcon(makeNoFillCircleIcon(fillSwSz, theme.text));
            noneFill->setToolTip("No Fill");
            const bool isNone = canvas->fillColor.isEmpty();
            noneFill->setStyleSheet(QString("QToolButton { border-radius: %1px; border: %2px solid %3; background: transparent; padding: 0; }")
                                        .arg(fillSwSz / 2).arg(isNone ? "2" : "1", isNone ? theme.accent.name() : ringOff));
            connect(noneFill, &QToolButton::clicked, this, [this, refreshDrawerSoon]() {
                canvas->fillColor.clear();
                refreshDrawerSoon();
            });
            lay->addWidget(noneFill, 0, Qt::AlignCenter);
            noneFill->show();

            for (const QString& hex : QStringList{"#3B82F6", "#10B981", "#F59E0B", "#F43F5E"}) {
                auto* fb = new QToolButton(drawer_);
                fb->setFixedSize(fillSwSz, fillSwSz);
                const bool sel = canvas->fillColor.compare(hex, Qt::CaseInsensitive) == 0;
                fb->setStyleSheet(QString("QToolButton { background: %1; border-radius: %2px; border: %3px solid %4; padding: 0; }")
                                      .arg(hex).arg(fillSwSz / 2).arg(sel ? "2" : "1", sel ? theme.accent.name() : ringOff));
                connect(fb, &QToolButton::clicked, this, [this, hex, refreshDrawerSoon]() {
                    canvas->fillColor = hex;
                    refreshDrawerSoon();
                });
                lay->addWidget(fb, 0, Qt::AlignCenter);
                fb->show();
            }
            auto* custFill = new QToolButton(drawer_);
            custFill->setFixedSize(fillSwSz, fillSwSz);
            custFill->setIconSize(QSize(fillSwSz, fillSwSz));
            custFill->setIcon(makePlusCircleIcon(fillSwSz, theme.text, theme.textMuted));
            custFill->setToolTip("Custom Fill Color");
            custFill->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: %1px; padding: 0; } QToolButton:hover { background: %2; }")
                                        .arg(fillSwSz / 2).arg(theme.hoverBg.name(QColor::HexArgb)));
            connect(custFill, &QToolButton::clicked, this, [this]() {
                const QColor c = SlateColorPickerDialog::getColor(
                    QColor(canvas->fillColor.isEmpty() ? canvas->strokeColor : canvas->fillColor),
                    theme, this, "Pick Shape Fill Color", true);
                if (c.isValid()) {
                    canvas->fillColor = c.name(QColor::HexArgb);
                    populateDrawer();
                }
            });
            lay->addWidget(custFill, 0, Qt::AlignCenter);
            custFill->show();
        }
    } else if (t == "eraser") {
        auto* lbl = new QLabel(vertical ? QString("%1px").arg(qRound(canvas->eraserRadius))
                                        : QString("Size: %1 px").arg(qRound(canvas->eraserRadius)), drawer_);
        lbl->setStyleSheet(QString("color: %1; font-size: %2; font-weight: 600;").arg(theme.text.name(), chipFont));
        auto* sl = new QSlider(vertical ? Qt::Vertical : Qt::Horizontal, drawer_);
        sl->setRange(10, 80);
        sl->setValue(qRound(canvas->eraserRadius));
        if (vertical) sl->setFixedHeight(90);
        else sl->setFixedWidth(pinned ? 105 : 120);
        connect(sl, &QSlider::valueChanged, this, [this, lbl, vertical](int v) {
            canvas->eraserRadius = v;
            lbl->setText(vertical ? QString("%1px").arg(v) : QString("Size: %1 px").arg(v));
        });
        lay->addWidget(lbl, 0, Qt::AlignCenter);
        lay->addWidget(sl, 0, Qt::AlignCenter);
        lbl->show();
        sl->show();
    }

    finishBar();
}

void SlateMainWindow::openDrawer() {
    if (isToolPropsPinned()) {
        drawerOpen_ = false;
        populateDrawer();
        drawer_->setVisible(!zenMode_);
        relayout();
        return;
    }
    const QString t = canvas->tool;
    if (t == "pan" || t == "laser" || t == "spacer" || t == "snip") {
        closeDrawer();
        return;
    }
    drawerOpen_ = true;
    populateDrawer();
    const QRect dockR = toolDock_->geometry();
    const QString mPos = resolvedMainToolbarPos();
    const int dw = drawer_->width();
    const int dh = drawer_->height();
    int targetX = 12, targetY = 12, dxAnim = 0, dyAnim = -12;
    if (mPos == "bottom") {
        targetX = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, width() - dw - 12));
        targetY = dockR.top() - dh - 6;
        dyAnim = 12;
    } else if (mPos == "left") {
        targetX = dockR.right() + 8;
        targetY = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, height() - dh - 12));
        dxAnim = -12;
        dyAnim = 0;
    } else if (mPos == "right") {
        targetX = dockR.left() - dw - 8;
        targetY = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, height() - dh - 12));
        dxAnim = 12;
        dyAnim = 0;
    } else {
        targetX = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, width() - dw - 12));
        targetY = dockR.bottom() + 6;
    }
    const QRect endRect(targetX, targetY, dw, dh);
    const QRect startRect(targetX + dxAnim, targetY + dyAnim, dw, dh);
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
    if (isToolPropsPinned()) {
        drawerOpen_ = false;
        return;
    }
    if (!drawerOpen_) return;
    drawerOpen_ = false;
    canvas->markCursorDirty();
    drawerAnim_->stop();
    drawerAnim_->setDuration(120);
    drawerAnim_->setEasingCurve(QEasingCurve::InCubic);
    const QRect cur = drawer_->geometry();
    const QString mPos = resolvedMainToolbarPos();
    int dxAnim = 0, dyAnim = -12;
    if (mPos == "bottom") dyAnim = 12;
    else if (mPos == "left") { dxAnim = -12; dyAnim = 0; }
    else if (mPos == "right") { dxAnim = 12; dyAnim = 0; }
    drawerAnim_->setStartValue(cur);
    drawerAnim_->setEndValue(QRect(cur.x() + dxAnim, cur.y() + dyAnim, cur.width(), cur.height()));
    drawerAnim_->start();
}

void SlateMainWindow::selectTool(const QString& key, bool openDrawerIfSame) {
    if (canvas && canvas->isImageCropActive() && key != "select") {
        canvas->cancelImageCrop();
    }
    const bool pinned = isToolPropsPinned();
    if (key == "highlighter") {
        const bool alreadyHl = (canvas->tool == "pen" && canvas->penKind == "highlighter");
        if (alreadyHl && openDrawerIfSame) {
            if (!pinned) {
                if (drawerOpen_) closeDrawer();
                else openDrawer();
            } else {
                populateDrawer();
            }
            return;
        }
        const bool wasOpen = drawerOpen_;
        canvas->tool = "pen";
        canvas->penKind = "highlighter";
        tempToolHighlight_.clear();
        canvas->updateToolCursor();
        canvas->markCursorDirty();
        syncToolButtons();
        if (pinned || wasOpen) populateDrawer();
        canvas->update();
        return;
    }
    if (canvas->tool == key && openDrawerIfSame) {
        if (!pinned) {
            if (drawerOpen_) closeDrawer();
            else openDrawer();
        } else {
            populateDrawer();
        }
        return;
    }
    const bool wasOpen = drawerOpen_;
    canvas->tool = key;
    if (key == "pen" && !openDrawerIfSame && canvas->penKind == "highlighter") {
        canvas->penKind = canvas->lastInkPenKind.isEmpty() ? QStringLiteral("pen") : canvas->lastInkPenKind;
    }
    tempToolHighlight_.clear();
    canvas->updateToolCursor();
    canvas->markCursorDirty();
    syncToolButtons();
    if (pinned) {
        populateDrawer();
    } else if (wasOpen) {
        if (key == "pan" || key == "laser" || key == "spacer" || key == "snip") {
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
    bgPopoverAnim_ = new QPropertyAnimation(bgPopover_, "geometry", this);
    bgPopoverAnim_->setDuration(150);
    bgPopoverAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(bgPopoverAnim_, &QPropertyAnimation::finished, this, [this]() {
        if (!bgPopoverOpen_) bgPopover_->hide();
    });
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

        auto* sendPageBtn = makeChip("Send Page to Tab...", false);
        sendPageBtn->setObjectName("bgSendPdfPageBtn");
        sendPageBtn->setToolTip("Copy current PDF page (with annotations) to another tab or new scratch tab");
        connect(sendPageBtn, &QPushButton::clicked, this, [this, curPdf]() {
            promptSendPdfPages({curPdf});
        });
        lay->addWidget(sendPageBtn);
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
            syncScrollBar();
            QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
        });
        auto* pdfOnlyBtn = makeChip("PDF Only", !isInf);
        connect(pdfOnlyBtn, &QPushButton::clicked, this, [this]() {
            canvas->layoutMode = "pdf_only";
            canvas->clampPdfOnlyPanOffset();
            canvas->jumpToPage(canvas->currentPageIdx);
            syncScrollBar();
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
        custCol->setFixedSize(24, 24);
        custCol->setIconSize(QSize(24, 24));
        custCol->setIcon(makePlusCircleIcon(24, theme.text, theme.textMuted));
        custCol->setToolTip("Custom Background Color");
        custCol->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 12px; padding: 0; } QToolButton:hover { background: %1; }").arg(theme.hoverBg.name(QColor::HexArgb)));
        connect(custCol, &QToolButton::clicked, this, [this]() {
            const QColor c = SlateColorPickerDialog::getColor(canvas->bgColor, theme, this, "Pick Background Color");
            if (c.isValid()) {
                canvas->bgColor = c;
                rebuildBgPopoverContent();
                canvas->update();
            }
        });
        colRow->addWidget(custCol);
        colRow->addStretch();
        lay->addLayout(colRow);

        // Patterns (3-column grid so 9 templates fit cleanly inside 348 px width)
        auto* patLbl = new QLabel("Pattern", bgPopover_);
        patLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
        lay->addWidget(patLbl);
        auto* pGrid = new QGridLayout();
        pGrid->setSpacing(6);
        const auto& pats = backgroundPatterns();
        for (int i = 0; i < pats.size(); ++i) {
            auto* b = makeChip(pats[i].second, canvas->bgPattern == pats[i].first);
            b->setObjectName(QString("bgPattern_%1").arg(pats[i].first));
            connect(b, &QPushButton::clicked, this, [this, k = pats[i].first]() {
                canvas->bgPattern = k;
                canvas->update();
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            pGrid->addWidget(b, i / 3, i % 3);
        }
        lay->addLayout(pGrid);

        if (canvas->bgPattern != "none") {
            // Pattern Color selector (Auto contrast + presets + custom picker)
            auto* pColLbl = new QLabel("Pattern Color", bgPopover_);
            pColLbl->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
            lay->addWidget(pColLbl);

            auto* pColRow = new QHBoxLayout();
            pColRow->setSpacing(6);
            const bool isAutoPat = !canvas->patternColor.isValid();
            auto* autoBtn = new QPushButton("Auto", bgPopover_);
            autoBtn->setObjectName("bgPatternColor_auto");
            autoBtn->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: 1px solid %3; border-radius: 7px; padding: 3px 9px; font-size: 11px; font-weight: 600; }")
                                       .arg(isAutoPat ? acc : chipBg,
                                            isAutoPat ? "#FFFFFF" : fg,
                                            isAutoPat ? acc : ringOff));
            connect(autoBtn, &QPushButton::clicked, this, [this]() {
                canvas->patternColor = QColor();
                canvas->update();
                QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
            });
            pColRow->addWidget(autoBtn);

            for (const auto& pp : patternColorPresets()) {
                auto* b = new QToolButton(bgPopover_);
                b->setObjectName("bgPatternColor_" + pp.second.mid(1).toLower());
                b->setFixedSize(22, 22);
                b->setToolTip(pp.first);
                const bool sel = !isAutoPat && canvas->patternColor.name().compare(pp.second, Qt::CaseInsensitive) == 0;
                b->setStyleSheet(QString("QToolButton { background: %1; border-radius: 11px; border: %2px solid %3; padding: 0; }")
                                     .arg(pp.second, sel ? "2" : "1", sel ? acc : ringOff));
                connect(b, &QToolButton::clicked, this, [this, hex = pp.second]() {
                    canvas->patternColor = QColor(hex);
                    canvas->update();
                    QTimer::singleShot(0, this, [this]() { if (bgPopoverOpen_) rebuildBgPopoverContent(); });
                });
                pColRow->addWidget(b);
            }
            auto* custPatCol = new QToolButton(bgPopover_);
            custPatCol->setObjectName("bgPatternColor_custom");
            custPatCol->setFixedSize(22, 22);
            custPatCol->setIconSize(QSize(22, 22));
            custPatCol->setIcon(makePlusCircleIcon(22, theme.text, theme.textMuted));
            custPatCol->setToolTip("Custom pattern color");
            custPatCol->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 11px; padding: 0; } QToolButton:hover { background: %1; }").arg(theme.hoverBg.name(QColor::HexArgb)));
            connect(custPatCol, &QToolButton::clicked, this, [this]() {
                const QColor init = canvas->patternColor.isValid() ? canvas->patternColor : QColor("#64748B");
                const QColor c = SlateColorPickerDialog::getColor(init, theme, this, "Pick Pattern Color");
                if (c.isValid()) {
                    canvas->patternColor = c;
                    rebuildBgPopoverContent();
                    canvas->update();
                }
            });
            pColRow->addWidget(custPatCol);
            pColRow->addStretch();
            lay->addLayout(pColRow);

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
        const QRect endRect(width() - bgPopover_->width() - 18, rightPill_->geometry().bottom() + 8,
                            bgPopover_->width(), bgPopover_->height());
        const QRect startRect(endRect.x(), endRect.y() - 10, endRect.width(), endRect.height());
        bgPopover_->setGeometry(startRect);
        bgPopover_->show();
        bgPopover_->raise();
        if (bgPopoverAnim_) {
            bgPopoverAnim_->stop();
            bgPopoverAnim_->setDuration(95);
            bgPopoverAnim_->setEasingCurve(QEasingCurve::OutCubic);
            bgPopoverAnim_->setStartValue(startRect);
            bgPopoverAnim_->setEndValue(endRect);
            bgPopoverAnim_->start();
        }
    } else {
        if (bgPopoverAnim_ && bgPopover_->isVisible()) {
            const QRect cur = bgPopover_->geometry();
            bgPopoverAnim_->stop();
            bgPopoverAnim_->setDuration(75);
            bgPopoverAnim_->setEasingCurve(QEasingCurve::InCubic);
            bgPopoverAnim_->setStartValue(cur);
            bgPopoverAnim_->setEndValue(QRect(cur.x(), cur.y() - 10, cur.width(), cur.height()));
            bgPopoverAnim_->start();
        } else {
            bgPopover_->hide();
        }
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

    if (canvas->isImageCropActive()) {
        auto* hint = new QLabel("Drag corners or edges to crop", imageBar_);
        hint->setStyleSheet("font-size: 12px; font-weight: 600;");
        auto* applyCropBtn = new QPushButton("Apply Crop", imageBar_);
        applyCropBtn->setObjectName("cropApplyBtn");
        applyCropBtn->setCursor(Qt::PointingHandCursor);
        applyCropBtn->setStyleSheet(QString("QPushButton { background: %1; color: #FFFFFF; border: none; border-radius: 7px; padding: 4px 12px; font-size: 12px; font-weight: 600; }")
                                        .arg(theme.accent.name()));
        connect(applyCropBtn, &QPushButton::clicked, canvas, &SlateCanvas::applyImageCrop);

        auto* cancelCropBtn = new QPushButton("Cancel", imageBar_);
        cancelCropBtn->setObjectName("cropCancelBtn");
        cancelCropBtn->setCursor(Qt::PointingHandCursor);
        cancelCropBtn->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 4px 10px; font-size: 12px; font-weight: 600; }")
                                         .arg(theme.hoverBg.name(QColor::HexArgb), theme.text.name()));
        connect(cancelCropBtn, &QPushButton::clicked, canvas, &SlateCanvas::cancelImageCrop);

        lay->addWidget(hint);
        lay->addWidget(applyCropBtn);
        lay->addWidget(cancelCropBtn);
        for (auto* w : imageBar_->findChildren<QWidget*>()) w->show();
        imageBar_->adjustSize();
        return;
    }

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

        auto* cropBtn = new QToolButton(imageBar_);
        cropBtn->setObjectName("imgCropBtn");
        cropBtn->setIcon(makeIcon("crop", theme.text, 17));
        cropBtn->setToolTip("Crop Image");
        connect(cropBtn, &QToolButton::clicked, canvas, &SlateCanvas::startImageCrop);
        lay->addWidget(cropBtn);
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
        custom->setFixedSize(22, 22);
        custom->setIconSize(QSize(22, 22));
        custom->setIcon(makePlusCircleIcon(22, theme.text, theme.textMuted));
        custom->setToolTip("Custom color");
        custom->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 11px; padding: 0; } QToolButton:hover { background: %1; }")
                                  .arg(theme.hoverBg.name(QColor::HexArgb)));
        connect(custom, &QToolButton::clicked, this, [this]() {
            const QColor c = SlateColorPickerDialog::getColor(QColor(canvas->strokeColor), theme, this, "Recolor Selection");
            if (c.isValid()) canvas->recolorSelected(c.name());
        });
        lay->addWidget(custom);
    }

    auto* rot90Btn = new QToolButton(imageBar_);
    rot90Btn->setObjectName("rotate90Btn");
    rot90Btn->setIcon(makeIcon("rotate_cw", theme.text, 17));
    rot90Btn->setToolTip("Rotate 90° Clockwise");
    connect(rot90Btn, &QToolButton::clicked, this, [this]() { canvas->rotateSelectedBy(90.0); });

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

    lay->addWidget(rot90Btn);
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
            syncToolButtons();
            if (drawerOpen_) populateDrawer();
        }
        return;
    }
    const bool isHl = (t == "highlighter") || (t == "pen" && canvas->penKind == "highlighter");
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
    canvas->markCursorDirty();
    if (canvas->underMouse()) canvas->updateToolCursor(true);
    syncToolButtons();
    rebuildFavoritesBar();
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
    if (t == "eraser" || t == "pan" || t == "select" || t == "laser" || t == "rainbow" || t == "spacer" || t == "snip") return;
    if (t == "note") {
        const auto& pairs = stickyColors();
        if (!pairs.isEmpty()) {
            canvas->noteColorIdx = (canvas->noteColorIdx + 1) % pairs.size();
            syncToolButtons();
            if (drawerOpen_) populateDrawer();
        }
        return;
    }
    const bool isHl = (t == "highlighter") || (t == "pen" && canvas->penKind == "highlighter");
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
    if (t == "pen" && !isHl) swatches.append("rainbow");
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
        canvas->markCursorDirty();
        if (canvas->underMouse()) canvas->updateToolCursor(true);
        syncToolButtons();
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
    } else if (event->type() == QEvent::WindowStateChange) {
        if (titleBar_) {
            titleBar_->setVisible(!zenMode_ && !isFullScreen());
        }
        syncTitleBarControls();
        if (pendingExitFullscreenRestore_ && !isFullScreen()) {
            finishExitFullscreenRestore();
        }
        relayout();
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
    } else if (actionKey == "cycle_favorites") {
        cycleFavorites();
    } else if (actionKey == "toggle_zen") {
        setZenMode(!zenMode_);
    } else if (actionKey == "pen" || actionKey == "highlighter" || actionKey == "laser" ||
               actionKey == "eraser" || actionKey == "select" || actionKey == "pan" ||
               actionKey == "shape" || actionKey == "spacer" || actionKey == "snip") {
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
    if (titleBar_) titleBar_->setVisible(!enabled && !isFullScreen());
    leftPill_->setVisible(!enabled);
    toolDock_->setVisible(!enabled);
    rightPill_->setVisible(!enabled);
    zoomPill_->setVisible(!enabled && prefs.value("show_zoom", true).toBool());
    if (favoritesBar_) {
        favoritesBar_->setVisible(!enabled && prefs.value("show_favorites_bar", true).toBool() && !imageBar_->isVisible());
    }
    if (enabled) {
        closeDrawer();
        if (drawer_ && isToolPropsPinned()) drawer_->hide();
        if (snipBar_) snipBar_->hide();
        if (bgPopoverOpen_) toggleBgPopover();
        if (pdfSidebarAnim_) pdfSidebarAnim_->stop();
        if (pdfSidebar_ && pdfSidebar_->isVisible()) pdfSidebar_->hide();
        if (backToPdfPill_) backToPdfPill_->hide();
        canvas->setContentLeftInset(0.0, false);
    } else {
        if (isToolPropsPinned() && drawer_) {
            populateDrawer();
            drawer_->show();
        }
        if (pdfSidebarOpen_ && canvas->hasPdf()) {
            pdfSidebar_->show();
            canvas->setContentLeftInset(274.0, true);
            relayout();
        } else {
            relayout();
        }
    }
}

void SlateMainWindow::openSettings() {
    const bool wasLight = !theme.isDark;
    const QString prevDefPatCol = prefs.value("default_pattern_color", "").toString();
    SlateSettingsDialog dlg(prefs, theme, this);
    if (dlg.exec() == QDialog::Accepted) {
        prefs = dlg.resultPrefs();
        savePrefs();
        const QString newDefPatCol = prefs.value("default_pattern_color", "").toString();
        if (newDefPatCol != prevDefPatCol) {
            canvas->patternColor = newDefPatCol.isEmpty() ? QColor() : QColor(newDefPatCol);
        }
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

    menu.addAction("New Tab", QKeySequence("Ctrl+T"), this, [this]() { addNewTab(true); });
    if (tabs_.size() > 1) {
        auto* tabsMenu = menu.addMenu("Switch Tab");
        for (int i = 0; i < tabs_.size(); ++i) {
            const QString tName = QString("%1. %2").arg(i + 1).arg(deriveTabTitle(tabs_[i], i));
            auto* act = tabsMenu->addAction(tName);
            act->setCheckable(true);
            act->setChecked(i == activeTabIdx_);
            connect(act, &QAction::triggered, this, [this, i]() { switchToTab(i); });
        }
        menu.addAction("Close Tab", QKeySequence("Ctrl+W"), this, [this]() { closeTab(activeTabIdx_); });
    }
    menu.addAction("New Board", QKeySequence("Ctrl+N"), this, &SlateMainWindow::actionNewBoard);
    menu.addAction("Open .slate...", QKeySequence("Ctrl+O"), this, &SlateMainWindow::actionOpenBoard);
    {
        auto* recentMenu = menu.addMenu("Recent Boards");
        const QStringList recents = prefs.value("recent_files").toStringList();
        int added = 0;
        for (const QString& rp : recents) {
            if (rp.isEmpty()) continue;
            auto* act = recentMenu->addAction(QFileInfo(rp).fileName());
            act->setToolTip(rp);
            connect(act, &QAction::triggered, this, [this, rp]() {
                if (!QFileInfo::exists(rp)) {
                    QMessageBox::warning(this, "File Missing", "This board file no longer exists on disk.");
                    return;
                }
                if (!maybeSaveChanges()) return;
                openFile(rp);
            });
            ++added;
        }
        if (added == 0) {
            auto* emptyAct = recentMenu->addAction("No Recent Boards");
            emptyAct->setEnabled(false);
        } else {
            recentMenu->addSeparator();
            recentMenu->addAction("Clear Recent", this, [this]() {
                prefs["recent_files"] = QStringList{};
                savePrefs();
            });
        }
    }
    menu.addAction("Save", QKeySequence("Ctrl+S"), this, [this]() { actionSaveBoard(false); });
    menu.addAction("Save As...", QKeySequence("Ctrl+Shift+S"), this, [this]() { actionSaveBoard(true); });
    menu.addSeparator();
    menu.addAction("Import PDF...", this, &SlateMainWindow::actionImportPdf);
    if (canvas->hasPdf()) {
        menu.addAction("PDF Navigator (Pages / Outline / Search)", QKeySequence("Ctrl+F"), this, [this]() {
            togglePdfSidebar(pdfSidebarOpen_ ? -1 : 0);
        });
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
    if (backToPdfPill_) {
        const bool showBack = canvas->isPdfOffCenter() && !zenMode_;
        if (showBack != backToPdfPill_->isVisible()) {
            backToPdfPill_->setVisible(showBack);
            if (showBack) {
                backToPdfPill_->adjustSize();
                const int bw = backToPdfPill_->width();
                const int bh = backToPdfPill_->height();
                const int by = (progressPill_ && progressPill_->isVisible())
                                   ? (progressPill_->geometry().top() - bh - 8)
                                   : (height() - bh - 16);
                backToPdfPill_->move(width() - bw - 22, by);
                backToPdfPill_->raise();
            }
        }
    }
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
    if (!leftPill_ || !rightPill_ || !toolDock_ || !vScroll_) return;
    const int topOff = titleBarTopOffset();
    leftPill_->move(16, topOff + 14);
    rightPill_->move(w - rightPill_->width() - 16, topOff + 14);

    syncToolBarOrientation();
    const QString mPos = resolvedMainToolbarPos();
    const bool pinned = isToolPropsPinned();
    const QString pPos = resolvedToolPropsPos();

    auto placeHorizontalEdge = [&](FloatingCard* bar, const QString& edge) {
        if (!bar) return;
        bar->adjustSize();
        const int bw = bar->width();
        const int bh = bar->height();
        if (edge == "top") {
            const int minX = leftPill_->geometry().right() + 10;
            const int maxX = rightPill_->geometry().left() - bw - 10;
            int x = (w - bw) / 2;
            int y = topOff + 14;
            if (maxX >= minX) x = std::clamp(x, minX, maxX);
            else {
                x = std::max(12, (w - bw) / 2);
                y = leftPill_->geometry().bottom() + 8;
            }
            bar->move(x, y);
        } else {
            const int x = std::max(12, (w - bw) / 2);
            bar->move(x, h - bh - 16);
        }
    };

    const bool pagedScroll = vScroll_ && vScroll_->isVisible();
    const bool zoomOn = prefs.value("show_zoom", true).toBool() && !zenMode_;

    FloatingCard* topEdgeCard = nullptr;
    FloatingCard* botEdgeCard = nullptr;
    FloatingCard* leftEdgeCard = nullptr;
    FloatingCard* rightEdgeCard = nullptr;

    if (mPos == "top") topEdgeCard = toolDock_;
    else if (mPos == "bottom") botEdgeCard = toolDock_;
    else if (mPos == "left") leftEdgeCard = toolDock_;
    else if (mPos == "right") rightEdgeCard = toolDock_;

    if (pinned && drawer_ && !zenMode_) {
        if (pPos == "top") topEdgeCard = drawer_;
        else if (pPos == "bottom") botEdgeCard = drawer_;
        else if (pPos == "left") leftEdgeCard = drawer_;
        else if (pPos == "right") rightEdgeCard = drawer_;
    }

    if (topEdgeCard) placeHorizontalEdge(topEdgeCard, "top");
    if (botEdgeCard) placeHorizontalEdge(botEdgeCard, "bottom");

    if (docTabBar_) {
        const QString tabMode = prefs.value("tab_bar_mode", "multi").toString();
        const bool showTabs = (tabMode == "always" || tabs_.size() > 1);
        docTabBar_->setVisible(showTabs);
        if (titleCaptionLbl_) titleCaptionLbl_->setVisible(!showTabs);
        if (titleNewTabBtn_) titleNewTabBtn_->setVisible(!showTabs);
    }

    if (zoomPill_) {
        if (zoomOn) {
            zoomPill_->show();
            const int zx = 16;
            zoomPill_->move(zx, h - zoomPill_->height() - 16);
        } else {
            zoomPill_->hide();
        }
    }

    if (leftEdgeCard) {
        leftEdgeCard->adjustSize();
        const int lh = leftEdgeCard->height();
        const int topBound = leftPill_->geometry().bottom() + 10;
        const int botBound = zoomOn ? (zoomPill_->geometry().top() - 10) : (h - 16);
        const int ly = std::clamp((topBound + botBound - lh) / 2, topBound, std::max(topBound, botBound - lh));
        leftEdgeCard->move(16, ly);
    }

    if (rightEdgeCard) {
        rightEdgeCard->adjustSize();
        const int rw = rightEdgeCard->width();
        const int rh = rightEdgeCard->height();
        const int topBound = rightPill_->geometry().bottom() + 10;
        const int botBound = h - 24;
        const int ry = std::clamp((topBound + botBound - rh) / 2, topBound, std::max(topBound, botBound - rh));
        const int rx = w - rw - (pagedScroll ? 24 : 16);
        rightEdgeCard->move(rx, ry);
    }

    if (pinned && drawer_) {
        drawer_->setVisible(!zenMode_);
        if (!zenMode_) drawer_->raise();
    } else if (drawerOpen_ && drawer_ && drawer_->isVisible()) {
        const QRect dockR = toolDock_->geometry();
        const int dw = drawer_->width();
        const int dh = drawer_->height();
        int dx = 12, dy = 12;
        if (mPos == "bottom") {
            dx = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, w - dw - 12));
            dy = dockR.top() - dh - 6;
        } else if (mPos == "left") {
            dx = dockR.right() + 8;
            dy = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, h - dh - 12));
        } else if (mPos == "right") {
            dx = dockR.left() - dw - 8;
            dy = std::clamp(dockR.center().y() - dh / 2, 12, std::max(12, h - dh - 12));
        } else {
            dx = std::clamp(dockR.center().x() - dw / 2, 12, std::max(12, w - dw - 12));
            dy = dockR.bottom() + 6;
        }
        drawer_->move(dx, dy);
        drawer_->raise();
    }

    int favY = h - 60;
    if (favoritesBar_) {
        const bool showFav = prefs.value("show_favorites_bar", true).toBool() && !zenMode_ &&
                             !(imageBar_ && imageBar_->isVisible()) &&
                             !(snipBar_ && snipBar_->isVisible());
        favoritesBar_->setVisible(showFav);
        if (showFav) {
            if (!botEdgeCard) {
                favY = h - favoritesBar_->height() - 16;
            } else if (!topEdgeCard) {
                favY = topOff + 14;
            } else {
                favY = botEdgeCard->geometry().top() - favoritesBar_->height() - 8;
            }
            favoritesBar_->move((w - favoritesBar_->width()) / 2, favY);
        }
    }

    if (imageBar_ && imageBar_->isVisible()) {
        const int botReserve = botEdgeCard ? (h - botEdgeCard->geometry().top() + 8) : 20;
        imageBar_->move((w - imageBar_->width()) / 2, h - imageBar_->height() - botReserve);
    }

    if (snipBar_ && snipBar_->isVisible()) {
        snipBar_->adjustSize();
        int anchorBottom = h - 16;
        if (botEdgeCard) anchorBottom = std::min(anchorBottom, botEdgeCard->geometry().top() - 8);
        if (imageBar_ && imageBar_->isVisible()) {
            anchorBottom = std::min(anchorBottom, imageBar_->geometry().top() - 8);
        }
        snipBar_->move((w - snipBar_->width()) / 2, anchorBottom - snipBar_->height());
        snipBar_->raise();
    }

    if (bgPopoverOpen_ && bgPopover_) {
        bgPopover_->move(w - bgPopover_->width() - 18, rightPill_->geometry().bottom() + 8);
    }

    if (progressPill_ && progressPill_->isVisible()) {
        const int py = (botEdgeCard && progressPill_->width() + botEdgeCard->width() + 48 > w)
                           ? (botEdgeCard->geometry().top() - progressPill_->height() - 8)
                           : (h - progressPill_->height() - 16);
        progressPill_->move(w - progressPill_->width() - 16, py);
    }

    if (backToPdfPill_) {
        const bool showBack = canvas->isPdfOffCenter() && !zenMode_;
        backToPdfPill_->setVisible(showBack);
        if (showBack) {
            backToPdfPill_->adjustSize();
            const int by = (progressPill_ && progressPill_->isVisible())
                               ? (progressPill_->geometry().top() - backToPdfPill_->height() - 8)
                               : (h - backToPdfPill_->height() - 16);
            backToPdfPill_->move(w - backToPdfPill_->width() - 22, by);
            backToPdfPill_->raise();
        }
    }

    if (pdfSidebar_ && pdfSidebar_->isVisible()) {
        const int sideX = leftEdgeCard ? (leftEdgeCard->geometry().right() + 10) : 16;
        const int topY = leftPill_->geometry().bottom() + 8;
        const int botY = zoomPill_->isVisible() ? (zoomPill_->geometry().top() - 8) : (h - 16);
        const int availH = std::max(240, botY - topY);
        if (!pdfSidebarAnim_ || pdfSidebarAnim_->state() != QAbstractAnimation::Running) {
            pdfSidebar_->setGeometry(sideX, topY, 258, availH);
        }
        updatePdfThumbGrid();
    }

    vScroll_->setGeometry(w - 14, topOff + 74, 10, std::max(80, h - topOff - 96));
    syncScrollBar();
}

void SlateMainWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (firstShowPending_) {
        firstShowPending_ = false;
        QTimer::singleShot(0, this, [this]() {
            if (!canvas) return;
            if (canvas->items.isEmpty() && !canvas->hasPdf() && currentFilePath_.isEmpty()) {
                canvas->resetView();
            } else {
                canvas->clampPdfOnlyPanOffset();
            }
            relayout();
        });
    }
}

void SlateMainWindow::finishExitFullscreenRestore() {
    if (!pendingExitFullscreenRestore_ || isFullScreen()) return;
    pendingExitFullscreenRestore_ = false;
    if (wasMaximizedBeforeFs_) {
        showMaximized();
    } else if (!isMaximized() && (width() < 1100 || height() < 680)) {
        resize(normalGeomBeforeFs_.isValid() && normalGeomBeforeFs_.width() >= 1100
                   ? normalGeomBeforeFs_.size()
                   : QSize(1320, 820));
    }
}

void SlateMainWindow::toggleFullscreen() {
    if (isFullScreen()) {
        pendingExitFullscreenRestore_ = true;
        if (titleBar_ && !zenMode_) titleBar_->show();
        showNormal();
        QTimer::singleShot(60, this, [this]() { finishExitFullscreenRestore(); });
    } else {
        pendingExitFullscreenRestore_ = false;
        wasMaximizedBeforeFs_ = isMaximized();
        if (!wasMaximizedBeforeFs_ && width() >= 900 && height() >= 560) {
            normalGeomBeforeFs_ = geometry();
        }
        if (titleBar_) titleBar_->hide();
        showFullScreen();
    }
    syncTitleBarControls();
    relayout();
}

void SlateMainWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    relayout();
}

int SlateMainWindow::titleBarTopOffset() const {
    return (titleBar_ && titleBar_->isVisible()) ? titleBar_->height() : 0;
}

Qt::Edges SlateMainWindow::resizeEdgesAt(const QPoint& winPos) const {
    if (isMaximized() || isFullScreen()) return {};
    constexpr int m = 6;
    Qt::Edges edges;
    if (winPos.x() <= m) edges |= Qt::LeftEdge;
    else if (winPos.x() >= width() - m) edges |= Qt::RightEdge;
    if (winPos.y() <= m) edges |= Qt::TopEdge;
    else if (winPos.y() >= height() - m) edges |= Qt::BottomEdge;
    return edges;
}

bool SlateMainWindow::eventFilter(QObject* obj, QEvent* event) {
    if ((obj == canvas || obj == titleBar_) && !isMaximized() && !isFullScreen()) {
        if (event->type() == QEvent::MouseMove) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->buttons() == Qt::NoButton && !(canvas && canvas->hasPendingEditActivity())) {
                const QPoint wp = mapFromGlobal(me->globalPosition().toPoint());
                const Qt::Edges edges = resizeEdgesAt(wp);
                if (edges != Qt::Edges()) {
                    Qt::CursorShape cs = Qt::ArrowCursor;
                    if ((edges == (Qt::TopEdge | Qt::LeftEdge)) || (edges == (Qt::BottomEdge | Qt::RightEdge))) {
                        cs = Qt::SizeFDiagCursor;
                    } else if ((edges == (Qt::TopEdge | Qt::RightEdge)) || (edges == (Qt::BottomEdge | Qt::LeftEdge))) {
                        cs = Qt::SizeBDiagCursor;
                    } else if (edges.testFlag(Qt::LeftEdge) || edges.testFlag(Qt::RightEdge)) {
                        cs = Qt::SizeHorCursor;
                    } else {
                        cs = Qt::SizeVerCursor;
                    }
                    resizeEdgeCursorActive_ = true;
                    setCursor(cs);
                    if (auto* wh = windowHandle()) wh->setCursor(cs);
                } else if (resizeEdgeCursorActive_) {
                    resizeEdgeCursorActive_ = false;
                    unsetCursor();
                    if (canvas && canvas->underMouse()) canvas->updateToolCursor(true);
                }
            }
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton && !(canvas && canvas->hasPendingEditActivity())) {
                const QPoint wp = mapFromGlobal(me->globalPosition().toPoint());
                const Qt::Edges edges = resizeEdgesAt(wp);
                if (edges != Qt::Edges()) {
                    if (auto* wh = windowHandle()) wh->startSystemResize(edges);
                    return true;
                }
            }
        }
    }
    if (event->type() == QEvent::Leave || event->type() == QEvent::Hide) {
        if (obj == leftPill_ || obj == toolDock_ || obj == rightPill_ ||
            obj == drawer_ || obj == bgPopover_ || obj == imageBar_ || obj == zoomPill_ ||
            obj == favoritesBar_ || obj == backToPdfPill_ || obj == pdfSidebar_) {
            QTimer::singleShot(0, canvas, [this]() {
                if (canvas && canvas->underMouse()) canvas->updateToolCursor(true);
            });
        }
    }
    return QMainWindow::eventFilter(obj, event);
}

void SlateMainWindow::markDirty(bool dirty) {
    bool uiChanged = (isDirty_ != dirty);
    isDirty_ = dirty;
    if (activeTabIdx_ >= 0 && activeTabIdx_ < tabs_.size()) {
        auto& tab = tabs_[activeTabIdx_];
        const QString nextTitle = deriveTabTitle(tab, activeTabIdx_);
        if (tab.dirty != dirty || tab.filePath != currentFilePath_ || tab.title != nextTitle) {
            uiChanged = true;
        }
        tab.dirty = dirty;
        tab.filePath = currentFilePath_;
        tab.title = nextTitle;
    }
    if (!uiChanged) return;
    const QString name = currentFilePath_.isEmpty() ? QStringLiteral("Slate")
                                                    : QStringLiteral("Slate — %1").arg(QFileInfo(currentFilePath_).fileName());
    const QString fullTitle = isDirty_ ? (name + QStringLiteral(" •")) : name;
    setWindowTitle(fullTitle);
    if (titleCaptionLbl_) titleCaptionLbl_->setText(fullTitle);
    rebuildDocTabBar();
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
    saveActiveTabSnapshot();
    for (int i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i].dirty) {
            if (i != activeTabIdx_) switchToTab(i);
            if (!maybeSaveChanges()) {
                event->ignore();
                return;
            }
        }
    }
    clearRecoveryFile();
    event->accept();
}

void SlateMainWindow::actionNewBoard() {
    if (!maybeSaveChanges()) return;
    currentFilePath_.clear();
    if (pdfThumbList_) pdfThumbList_->clear();
    pdfThumbCache_.clear();
    pendingThumbPages_.clear();
    QPixmapCache::clear();
    canvas->resetForNewBoard();
    applyDocDefaultsToCanvas();
    canvas->resetView();
    clearRecoveryFile();
    if (activeTabIdx_ >= 0 && activeTabIdx_ < tabs_.size()) {
        tabs_[activeTabIdx_].filePath.clear();
        tabs_[activeTabIdx_].state = canvas->snapshotState(false);
        tabs_[activeTabIdx_].history = {};
    }
    markDirty(false);
}

void SlateMainWindow::openFile(const QString& path) {
    if (path.isEmpty() || !QFileInfo::exists(path)) return;
    if (path.endsWith(".pdf", Qt::CaseInsensitive)) {
        canvas->importPdfAsync(path);
        rebuildDocTabBar();
        return;
    }
    BoardState state;
    QString err;
    if (!loadSlateFile(path, state, &err)) {
        QMessageBox::warning(this, "Open Failed", err);
        return;
    }
    currentFilePath_ = QFileInfo(path).absoluteFilePath();
    if (pdfThumbList_) pdfThumbList_->clear();
    pdfThumbCache_.clear();
    pendingThumbPages_.clear();
    canvas->resetForNewBoard();
    canvas->restoreState(state);
    addRecentFile(currentFilePath_);
    clearRecoveryFile();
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
    currentFilePath_ = QFileInfo(path).absoluteFilePath();
    addRecentFile(currentFilePath_);
    clearRecoveryFile();
    markDirty(false);
}

void SlateMainWindow::actionRemovePdf() {
    if (!canvas->hasPdf()) return;
    if (pdfThumbList_) pdfThumbList_->clear();
    pdfThumbCache_.clear();
    pendingThumbPages_.clear();
    QPixmapCache::clear();
    canvas->removePdf();
    canvas->releaseMemory();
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
    SlateExportOptions opts;
    if (!promptExportOptions(SlateExportOptions::Format::Pdf, opts)) return;
    const QString path = QFileDialog::getSaveFileName(this, "Export PDF", "slate-export.pdf", "PDF Files (*.pdf)");
    if (path.isEmpty()) return;
    QString err;
    if (!canvas->exportPdf(path, &err, opts)) QMessageBox::warning(this, "Export PDF Failed", err);
}

void SlateMainWindow::actionExportPng() {
    SlateExportOptions opts;
    if (!promptExportOptions(SlateExportOptions::Format::Png, opts)) return;
    const QString path = QFileDialog::getSaveFileName(this, "Export PNG", "slate-export.png", "PNG Images (*.png)");
    if (path.isEmpty()) return;
    QString err;
    if (!canvas->exportPng(path, &err, opts)) QMessageBox::warning(this, "Export PNG Failed", err);
}

void SlateMainWindow::actionExportSvg() {
    SlateExportOptions opts;
    if (!promptExportOptions(SlateExportOptions::Format::Svg, opts)) return;
    const QString path = QFileDialog::getSaveFileName(this, "Export SVG", "slate-export.svg", "SVG Files (*.svg)");
    if (path.isEmpty()) return;
    QString err;
    if (!exportSvgFile(path, canvas->snapshotState(false), &err, opts)) QMessageBox::warning(this, "Export SVG Failed", err);
}

struct FavSlotSpec {
    QString kind = "pen";
    QString color = "auto";
    double width = 4.0;
    QString style = "solid";
};

static FavSlotSpec parseFavSlot(const QString& raw, bool isDark) {
    const QStringList p = raw.split('|');
    FavSlotSpec s;
    if (p.size() >= 1 && !p[0].isEmpty()) s.kind = p[0];
    if (p.size() >= 2 && !p[1].isEmpty()) s.color = p[1];
    if (p.size() >= 3) s.width = std::clamp(p[2].toDouble(), 1.0, 80.0);
    if (p.size() >= 4 && !p[3].isEmpty()) s.style = p[3];
    if (s.color == "auto") s.color = isDark ? QStringLiteral("#F8FAFC") : QStringLiteral("#0F172A");
    return s;
}

void SlateMainWindow::buildFavoritesBar() {
    favoritesBar_ = new FloatingCard(theme, 13.0, this);
    favoritesBar_->setObjectName("favoritesBar");
    rebuildFavoritesBar();
}

void SlateMainWindow::rebuildFavoritesBar() {
    if (!favoritesBar_) return;
    if (favoritesBar_->layout()) {
        clearLayoutRecursive(favoritesBar_->layout());
        delete favoritesBar_->layout();
    }
    auto* lay = new QHBoxLayout(favoritesBar_);
    lay->setContentsMargins(8, 5, 8, 5);
    lay->setSpacing(5);

    const QStringList rawSlots = prefs.value("favorite_pen_slots").toStringList();
    const QString ringOff = theme.isDark ? "rgba(255,255,255,85)" : "rgba(15,23,42,75)";
    for (int i = 0; i < rawSlots.size(); ++i) {
        const FavSlotSpec spec = parseFavSlot(rawSlots[i], theme.isDark);
        const bool isAct = (i == activeFavIdx_);
        auto* btn = new QToolButton(favoritesBar_);
        btn->setObjectName(QString("favSlot_%1").arg(i));
        btn->setFixedSize(28, 28);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(QString("%1 · %2 px (%3)\nRight-click to remove")
                            .arg(spec.kind == "highlighter" ? "Highlighter" : "Pen")
                            .arg(qRound(spec.width))
                            .arg(spec.color));

        constexpr int sz = 24;
        constexpr int dpr = 2;
        QPixmap pm(sz * dpr, sz * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(sz * 0.5, sz * 0.5);
        if (spec.color.compare("rainbow", Qt::CaseInsensitive) == 0) {
            QConicalGradient cg(c, 0);
            cg.setColorAt(0.0, QColor("#F43F5E"));
            cg.setColorAt(0.25, QColor("#F59E0B"));
            cg.setColorAt(0.5, QColor("#10B981"));
            cg.setColorAt(0.75, QColor("#3B82F6"));
            cg.setColorAt(1.0, QColor("#A855F7"));
            p.setBrush(cg);
        } else {
            QColor col(spec.color);
            if (spec.kind == "highlighter") col.setAlpha(195);
            p.setBrush(col);
        }
        p.setPen(QPen(QColor(theme.isDark ? QColor(255, 255, 255, 110) : QColor(15, 23, 42, 95)), 1.2));
        if (spec.kind == "highlighter") {
            p.drawRoundedRect(QRectF(4.0, 5.5, 16.0, 13.0), 3.5, 3.5);
        } else {
            const double r = std::clamp(3.8 + spec.width * 0.45, 4.5, 9.2);
            p.drawEllipse(c, r, r);
        }
        p.end();

        btn->setIconSize(QSize(24, 24));
        btn->setIcon(QIcon(pm));
        btn->setStyleSheet(QString("QToolButton { background: %1; border-radius: 9px; border: %2px solid %3; padding: 0; }")
                               .arg(isAct ? theme.hoverBg.name(QColor::HexArgb) : QStringLiteral("transparent"),
                                    isAct ? "2" : "1",
                                    isAct ? theme.accent.name() : ringOff));
        btn->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(btn, &QToolButton::clicked, this, [this, i]() { activateFavoriteSlot(i); });
        connect(btn, &QToolButton::customContextMenuRequested, this, [this, i](const QPoint&) {
            QStringList list = prefs.value("favorite_pen_slots").toStringList();
            if (i < 0 || i >= list.size()) return;
            list.removeAt(i);
            prefs["favorite_pen_slots"] = list;
            if (activeFavIdx_ == i) activeFavIdx_ = -1;
            else if (activeFavIdx_ > i) activeFavIdx_ -= 1;
            savePrefs();
            QTimer::singleShot(0, this, [this]() { rebuildFavoritesBar(); });
        });
        lay->addWidget(btn);
        btn->show();
    }

    if (rawSlots.size() < 8) {
        auto* addBtn = new QToolButton(favoritesBar_);
        addBtn->setObjectName("favAddBtn");
        addBtn->setIcon(makeIcon("plus", theme.text, 15));
        addBtn->setFixedSize(26, 26);
        addBtn->setToolTip("Pin active Pen / Highlighter settings as Favorite");
        connect(addBtn, &QToolButton::clicked, this, &SlateMainWindow::pinCurrentToolAsFavorite);
        lay->addWidget(addBtn);
        addBtn->show();
    }

    favoritesBar_->adjustSize();
    relayout();
}

void SlateMainWindow::activateFavoriteSlot(int idx) {
    const QStringList rawSlots = prefs.value("favorite_pen_slots").toStringList();
    if (idx < 0 || idx >= rawSlots.size()) return;
    const FavSlotSpec spec = parseFavSlot(rawSlots[idx], theme.isDark);
    activeFavIdx_ = idx;
    canvas->tool = "pen";
    canvas->penKind = (spec.kind == "highlighter") ? QStringLiteral("highlighter") : QStringLiteral("pen");
    if (canvas->penKind == "highlighter") {
        canvas->highlighterColor = spec.color;
        canvas->highlighterWidth = spec.width;
    } else {
        canvas->lastInkPenKind = "pen";
        canvas->strokeColor = spec.color;
        canvas->strokeWidth = spec.width;
        canvas->strokeStyle = spec.style;
    }
    canvas->markCursorDirty();
    if (canvas->underMouse()) canvas->updateToolCursor(true);
    syncToolButtons();
    rebuildFavoritesBar();
    if (drawerOpen_) populateDrawer();
    canvas->update();
}

void SlateMainWindow::pinCurrentToolAsFavorite() {
    QStringList list = prefs.value("favorite_pen_slots").toStringList();
    const bool isHl = (canvas->tool == "highlighter") || (canvas->tool == "pen" && canvas->penKind == "highlighter");
    const QString specStr = isHl
                                ? QString("highlighter|%1|%2|solid").arg(canvas->highlighterColor).arg(canvas->highlighterWidth, 0, 'f', 1)
                                : QString("pen|%1|%2|%3").arg(canvas->strokeColor).arg(canvas->strokeWidth, 0, 'f', 1).arg(canvas->strokeStyle);
    const int existing = list.indexOf(specStr);
    if (existing >= 0) {
        activeFavIdx_ = existing;
    } else {
        if (list.size() >= 8) list.removeLast();
        list.append(specStr);
        prefs["favorite_pen_slots"] = list;
        savePrefs();
        activeFavIdx_ = static_cast<int>(list.size()) - 1;
    }
    QTimer::singleShot(0, this, [this]() { rebuildFavoritesBar(); });
}

void SlateMainWindow::cycleFavorites() {
    const QStringList list = prefs.value("favorite_pen_slots").toStringList();
    if (list.isEmpty()) return;
    const int next = (activeFavIdx_ < 0) ? 0 : ((activeFavIdx_ + 1) % static_cast<int>(list.size()));
    activateFavoriteSlot(next);
}

namespace {

class ExportOptionsDialog : public QDialog {
public:
    ExportOptionsDialog(QWidget* parent, const QSize& initSz)
        : QDialog(parent, Qt::Dialog | Qt::WindowTitleHint | Qt::WindowSystemMenuHint |
                          Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint),
          initSz_(initSz) {
        setWindowState(Qt::WindowNoState);
        setSizeGripEnabled(true);
    }

protected:
    void showEvent(QShowEvent* ev) override {
        if (!sizedOnce_) {
            sizedOnce_ = true;
            setWindowState(Qt::WindowNoState);
            resize(initSz_);
            if (parentWidget() && parentWidget()->isVisible()) {
                const QRect pg = parentWidget()->frameGeometry();
                move(pg.center() - QPoint(width() / 2, height() / 2));
            }
        }
        QDialog::showEvent(ev);
        if (postMapGuard_) {
            postMapGuard_ = false;
            QTimer::singleShot(0, this, [this]() {
                if (isFullScreen() || isMaximized()) {
                    setWindowState(Qt::WindowNoState);
                    resize(initSz_);
                }
            });
        }
    }

    void keyPressEvent(QKeyEvent* ev) override {
        if (ev->key() == Qt::Key_F11) {
            isFullScreen() ? showNormal() : showFullScreen();
            return;
        }
        QDialog::keyPressEvent(ev);
    }

private:
    QSize initSz_;
    bool sizedOnce_ = false;
    bool postMapGuard_ = true;
};

}  // namespace

QDialog* SlateMainWindow::createExportOptionsDialog(SlateExportOptions::Format fmt, SlateExportOptions* optsTarget) {
    const bool hasPdfDoc = canvas->hasPdf();
    const QSize initSize = hasPdfDoc ? QSize(680, 440) : QSize(780, 480);
    auto* dlg = new ExportOptionsDialog(this, initSize);
    dlg->setObjectName("exportOptionsDialog");

    const QString fmtName = (fmt == SlateExportOptions::Format::Pdf) ? "PDF"
                            : (fmt == SlateExportOptions::Format::Png) ? "PNG"
                                                                       : "SVG";
    dlg->setWindowTitle(QString("Export %1 Options").arg(fmtName));
    dlg->setMinimumSize(hasPdfDoc ? QSize(580, 380) : QSize(680, 420));
    dlg->resize(initSize);

    const QString bg = theme.isDark ? "#181A22" : "#FFFFFF";
    const QString fieldBg = theme.isDark ? "#222530" : "#F8FAFC";
    const QString previewBg = theme.isDark ? "#11131A" : "#EEF2F7";
    const QString border = theme.isDark ? "#323646" : "#CBD5E1";
    const QString fg = theme.text.name();
    const QString muted = theme.textMuted.name();
    const QString acc = theme.accent.name();

    dlg->setStyleSheet(QString(
        "QDialog { background: %1; color: %2; }"
        "QLabel { color: %2; font-size: 13px; background: transparent; }"
        "QComboBox { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 6px 10px; min-height: 22px; }"
        "QComboBox::drop-down { border: none; width: 22px; }"
        "QComboBox QAbstractItemView { background: %3; color: %2; border: 1px solid %4; selection-background-color: %5; selection-color: #FFFFFF; }"
        "QPushButton { background: %3; color: %2; border: 1px solid %4; border-radius: 7px; padding: 6px 12px; font-size: 13px; }"
        "QPushButton:hover { border-color: %5; }"
        "QCheckBox { color: %2; spacing: 8px; font-size: 13px; }"
        "QCheckBox::indicator { width: 17px; height: 17px; border-radius: 4px; border: 1px solid %4; background: %3; }"
        "QCheckBox::indicator:checked { background: %5; border-color: %5; }"
    ).arg(bg, fg, fieldBg, border, acc));

    auto* root = new QVBoxLayout(dlg);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    auto* hdr = new QLabel(QString("Export %1").arg(fmtName), dlg);
    hdr->setStyleSheet("font-size: 18px; font-weight: 700;");
    root->addWidget(hdr);

    auto* bodyRow = new QHBoxLayout();
    bodyRow->setSpacing(18);
    root->addLayout(bodyRow, 1);

    // Left column: options (no background/pattern/contrast options when exporting an imported PDF)
    auto* leftCol = new QWidget(dlg);
    leftCol->setMinimumWidth(hasPdfDoc ? 240 : 320);
    leftCol->setMaximumWidth(hasPdfDoc ? 290 : 380);
    auto* leftLay = new QVBoxLayout(leftCol);
    leftLay->setContentsMargins(0, 0, 0, 0);
    leftLay->setSpacing(10);

    QCheckBox* withBgCheck = nullptr;
    QCheckBox* withPatCheck = nullptr;
    QComboBox* bgCombo = nullptr;
    QPushButton* customBgBtn = nullptr;
    QComboBox* patCombo = nullptr;
    QCheckBox* adaptCheck = nullptr;
    QLabel* previewLbl = nullptr;
    auto customHex = std::make_shared<QString>(canvas->bgColor.name());

    if (hasPdfDoc) {
        auto* infoBox = new QFrame(leftCol);
        infoBox->setObjectName("exportPdfInfoBox");
        infoBox->setStyleSheet(QString("QFrame#exportPdfInfoBox { background: %1; border: 1px solid %2; border-radius: 10px; }")
                                   .arg(fieldBg, border));
        auto* infoLay = new QVBoxLayout(infoBox);
        infoLay->setContentsMargins(14, 14, 14, 14);
        infoLay->setSpacing(8);

        auto* titleLbl = new QLabel("Annotated PDF Document", infoBox);
        titleLbl->setStyleSheet("font-size: 14px; font-weight: 600;");
        infoLay->addWidget(titleLbl);

        const int pgTotal = std::max(1, static_cast<int>(canvas->pageOffsets.size()));
        auto* countLbl = new QLabel(QString("%1 page(s) ready to export.").arg(pgTotal), infoBox);
        countLbl->setStyleSheet(QString("font-size: 13px; color: %1;").arg(acc));
        infoLay->addWidget(countLbl);

        auto* descLbl = new QLabel(
            (fmt == SlateExportOptions::Format::Pdf)
                ? "Your strokes, highlights, shapes, and notes are overlaid directly onto the original PDF pages, preserving page order and added sheets."
                : "Original PDF pages and your annotations will be rendered together.",
            infoBox);
        descLbl->setWordWrap(true);
        descLbl->setStyleSheet(QString("font-size: 12px; color: %1;").arg(muted));
        infoLay->addWidget(descLbl);

        leftLay->addWidget(infoBox);
        leftLay->addStretch();
    } else {
        withBgCheck = new QCheckBox("With background color", leftCol);
        withBgCheck->setObjectName("exportWithBgCheck");
        withBgCheck->setChecked(true);
        withPatCheck = new QCheckBox("With paper pattern / template", leftCol);
        withPatCheck->setObjectName("exportWithPatCheck");
        withPatCheck->setChecked(true);

        auto* form = new QFormLayout();
        form->setHorizontalSpacing(14);
        form->setVerticalSpacing(10);

        bgCombo = new QComboBox(leftCol);
        bgCombo->setObjectName("exportBgCombo");
        bgCombo->addItem(QString("Current Canvas (%1)").arg(canvas->bgColor.name().toUpper()), QString());
        bgCombo->addItem("Print White (#FFFFFF)", "#FFFFFF");
        bgCombo->addItem("Paper (#F8F7F4)", "#F8F7F4");
        bgCombo->addItem("Cream (#FEFCE8)", "#FEFCE8");
        bgCombo->addItem("OLED Black (#000000)", "#000000");
        bgCombo->addItem("Dark Slate (#12141A)", "#12141A");
        bgCombo->addItem("Custom color...", "__custom__");

        customBgBtn = new QPushButton("Pick...", leftCol);
        customBgBtn->setVisible(false);
        auto* bgRow = new QHBoxLayout();
        bgRow->setSpacing(6);
        bgRow->addWidget(bgCombo, 1);
        bgRow->addWidget(customBgBtn);
        form->addRow("Background", bgRow);

        patCombo = new QComboBox(leftCol);
        patCombo->setObjectName("exportPatCombo");
        patCombo->addItem("Current Pattern", QString());
        for (const auto& pp : backgroundPatterns()) {
            patCombo->addItem(pp.second, pp.first);
        }
        form->addRow("Pattern", patCombo);

        adaptCheck = new QCheckBox("Adapt conflicting ink colors", leftCol);
        adaptCheck->setObjectName("exportAdaptCheck");
        adaptCheck->setChecked(true);

        previewLbl = new QLabel(leftCol);
        previewLbl->setObjectName("exportContrastPreview");
        previewLbl->setWordWrap(true);
        previewLbl->setStyleSheet(QString("font-size: 12px; color: %1; padding: 4px 0;").arg(muted));

        leftLay->addWidget(withBgCheck);
        leftLay->addWidget(withPatCheck);
        leftLay->addLayout(form);
        leftLay->addWidget(adaptCheck);
        leftLay->addWidget(previewLbl);
        leftLay->addStretch();
    }

    bodyRow->addWidget(leftCol);

    // Right column: live rendered Rnote-style preview
    auto* previewFrame = new QFrame(dlg);
    previewFrame->setObjectName("exportPreviewFrame");
    previewFrame->setStyleSheet(QString("QFrame#exportPreviewFrame { background: %1; border: 1px solid %2; border-radius: 10px; }")
                                    .arg(previewBg, border));
    auto* pvLay = new QVBoxLayout(previewFrame);
    pvLay->setContentsMargins(12, 10, 12, 12);
    pvLay->setSpacing(8);

    auto* pvTop = new QHBoxLayout();
    pvTop->setSpacing(6);
    auto* pvTitle = new QLabel("Preview", previewFrame);
    pvTitle->setStyleSheet("font-size: 12px; font-weight: 700;");
    auto* pvCaption = new QLabel(previewFrame);
    pvCaption->setObjectName("exportPreviewCaption");
    pvCaption->setStyleSheet(QString("font-size: 11px; color: %1;").arg(muted));
    auto* pvPrevBtn = new QPushButton("<", previewFrame);
    pvPrevBtn->setObjectName("exportPreviewPrev");
    pvPrevBtn->setFixedSize(24, 24);
    pvPrevBtn->setStyleSheet("padding: 0; font-weight: 700;");
    auto* pvNextBtn = new QPushButton(">", previewFrame);
    pvNextBtn->setObjectName("exportPreviewNext");
    pvNextBtn->setFixedSize(24, 24);
    pvNextBtn->setStyleSheet("padding: 0; font-weight: 700;");

    pvTop->addWidget(pvTitle);
    pvTop->addStretch();
    pvTop->addWidget(pvCaption);
    pvTop->addWidget(pvPrevBtn);
    pvTop->addWidget(pvNextBtn);
    pvLay->addLayout(pvTop);

    auto* pvImgLbl = new QLabel(previewFrame);
    pvImgLbl->setObjectName("exportPreviewImage");
    pvImgLbl->setAlignment(Qt::AlignCenter);
    pvImgLbl->setMinimumSize(280, 240);
    pvImgLbl->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    pvLay->addWidget(pvImgLbl, 1);

    bodyRow->addWidget(previewFrame, 1);

    const BoardState baseState = canvas->snapshotState(false);
    auto previewPageIdx = std::make_shared<int>(canvas->currentPageIdx);
    auto previewPageTotal = std::make_shared<int>(1);

    auto buildCurOpts = [hasPdfDoc, withBgCheck, withPatCheck, bgCombo, customHex, patCombo, adaptCheck]() {
        SlateExportOptions o;
        if (hasPdfDoc) {
            o.withBackground = false;
            o.withPattern = false;
            o.adaptInkContrast = false;
            return o;
        }
        o.withBackground = withBgCheck->isChecked();
        o.withPattern = withPatCheck->isChecked();
        const QString bgVal = bgCombo->currentData().toString();
        o.bgColorOverride = (bgVal == "__custom__") ? *customHex : bgVal;
        o.patternOverride = patCombo->currentData().toString();
        o.adaptInkContrast = adaptCheck->isChecked();
        return o;
    };

    auto updatePreview = [
        this, buildCurOpts, hasPdfDoc, patCombo, withPatCheck, bgCombo, withBgCheck,
        customBgBtn, baseState, previewLbl, pvImgLbl, previewPageIdx, previewPageTotal,
        pvCaption, pvPrevBtn, pvNextBtn
    ]() {
        const SlateExportOptions cur = buildCurOpts();
        if (!hasPdfDoc) {
            patCombo->setEnabled(withPatCheck->isChecked());
            bgCombo->setEnabled(withBgCheck->isChecked());
            const bool isCust = (bgCombo->currentData().toString() == "__custom__");
            customBgBtn->setVisible(isCust && withBgCheck->isChecked());

            QVector<ColorAdaptPair> pairs;
            prepareBoardForExport(baseState, cur, &pairs);
            const bool bgOverridden = !cur.bgColorOverride.isEmpty() && QColor(cur.bgColorOverride) != canvas->bgColor;
            const bool transparentDark = !cur.withBackground && canvas->bgColor.lightness() < 128;
            if (!bgOverridden && !transparentDark) {
                previewLbl->setText("Original canvas colors preserved.");
            } else if (!cur.adaptInkContrast) {
                previewLbl->setText("Color adaptation off — original ink colors kept.");
            } else if (pairs.isEmpty()) {
                previewLbl->setText("All ink colors already have clear contrast.");
            } else {
                QStringList items;
                for (const auto& pr : pairs) items << QString("%1 → %2").arg(pr.original, pr.adapted);
                previewLbl->setText(QString("Adapting %1 color(s): %2")
                                        .arg(pairs.size()).arg(items.join(", ")));
            }
        }

        const QSize curSz = (pvImgLbl->width() > 64 && pvImgLbl->height() > 64)
                                ? pvImgLbl->size()
                                : QSize(340, 300);
        const QSize targetBox(std::max(160, curSz.width() - 8), std::max(160, curSz.height() - 8));
        QString cap;
        int totalPages = 1;
        const QImage img = canvas->renderExportPreview(cur, targetBox, *previewPageIdx, &cap, &totalPages);
        *previewPageTotal = totalPages;
        *previewPageIdx = std::clamp(*previewPageIdx, 0, std::max(0, totalPages - 1));
        pvCaption->setText(cap);
        pvPrevBtn->setVisible(totalPages > 1);
        pvNextBtn->setVisible(totalPages > 1);
        pvPrevBtn->setEnabled(*previewPageIdx > 0);
        pvNextBtn->setEnabled(*previewPageIdx + 1 < totalPages);
        if (!img.isNull()) {
            pvImgLbl->setPixmap(QPixmap::fromImage(img));
        }
    };

    if (!hasPdfDoc) {
        connect(bgCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dlg,
                [this, bgCombo, customHex, customBgBtn, dlg, updatePreview](int) {
            if (bgCombo->currentData().toString() == "__custom__") {
                const QColor c = SlateColorPickerDialog::getColor(QColor(*customHex), theme, dlg, "Pick Export Background");
                if (c.isValid()) {
                    *customHex = c.name();
                    customBgBtn->setText(c.name().toUpper());
                }
            }
            updatePreview();
        });
        connect(customBgBtn, &QPushButton::clicked, dlg,
                [this, customHex, customBgBtn, dlg, updatePreview]() {
            const QColor c = SlateColorPickerDialog::getColor(QColor(*customHex), theme, dlg, "Pick Export Background");
            if (c.isValid()) {
                *customHex = c.name();
                customBgBtn->setText(c.name().toUpper());
                updatePreview();
            }
        });
        connect(withBgCheck, &QCheckBox::toggled, dlg, [updatePreview](bool) { updatePreview(); });
        connect(withPatCheck, &QCheckBox::toggled, dlg, [updatePreview](bool) { updatePreview(); });
        connect(patCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), dlg, [updatePreview](int) { updatePreview(); });
        connect(adaptCheck, &QCheckBox::toggled, dlg, [updatePreview](bool) { updatePreview(); });
    }

    connect(pvPrevBtn, &QPushButton::clicked, dlg, [previewPageIdx, updatePreview]() {
        if (*previewPageIdx > 0) {
            --(*previewPageIdx);
            updatePreview();
        }
    });
    connect(pvNextBtn, &QPushButton::clicked, dlg, [previewPageIdx, previewPageTotal, updatePreview]() {
        if (*previewPageIdx + 1 < *previewPageTotal) {
            ++(*previewPageIdx);
            updatePreview();
        }
    });

    // Refresh preview cleanly when dialog is shown or resized/maximized
    class PreviewResizeWatcher : public QObject {
    public:
        PreviewResizeWatcher(QObject* parent, std::function<void()> cb)
            : QObject(parent), cb_(std::move(cb)) {}
    protected:
        bool eventFilter(QObject* o, QEvent* e) override {
            if (e->type() == QEvent::Resize) cb_();
            return QObject::eventFilter(o, e);
        }
    private:
        std::function<void()> cb_;
    };
    pvImgLbl->installEventFilter(new PreviewResizeWatcher(dlg, updatePreview));

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch();
    auto* cancelBtn = new QPushButton("Cancel", dlg);
    auto* okBtn = new QPushButton(QString("Export %1...").arg(fmtName), dlg);
    okBtn->setObjectName("exportConfirmBtn");
    okBtn->setStyleSheet(QString("background: %1; color: #FFFFFF; border: none; font-weight: 600; padding: 8px 20px; border-radius: 8px;").arg(acc));
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    root->addLayout(btnRow);

    connect(cancelBtn, &QPushButton::clicked, dlg, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, dlg, [optsTarget, buildCurOpts, dlg]() {
        if (optsTarget) *optsTarget = buildCurOpts();
        dlg->accept();
    });

    updatePreview();
    return dlg;
}

bool SlateMainWindow::promptExportOptions(SlateExportOptions::Format fmt, SlateExportOptions& optsOut) {
    std::unique_ptr<QDialog> dlg(createExportOptionsDialog(fmt, &optsOut));
    return dlg->exec() == QDialog::Accepted;
}

void SlateMainWindow::buildPdfSidebar() {
    pdfSidebar_ = new FloatingCard(theme, 16.0, this);
    pdfSidebar_->setObjectName("pdfSidebar");
    pdfSidebar_->hide();

    pdfSidebarAnim_ = new QPropertyAnimation(pdfSidebar_, "geometry", this);
    pdfSidebarAnim_->setDuration(210);
    pdfSidebarAnim_->setEasingCurve(QEasingCurve::OutCubic);
    connect(pdfSidebarAnim_, &QPropertyAnimation::finished, this, [this]() {
        if (!pdfSidebarOpen_) pdfSidebar_->hide();
        else {
            updatePdfThumbGrid();
            queueVisibleThumbnails();
        }
    });

    auto* root = new QVBoxLayout(pdfSidebar_);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    // Top tab strip + close button
    auto* tabRow = new QHBoxLayout();
    tabRow->setSpacing(3);
    const char* tabLabels[3] = {"Pages", "Outline", "Search"};
    for (int i = 0; i < 3; ++i) {
        auto* tb = new QToolButton(pdfSidebar_);
        tb->setObjectName(QString("pdfTab_%1").arg(tabLabels[i]).toLower());
        tb->setText(tabLabels[i]);
        tb->setCursor(Qt::PointingHandCursor);
        connect(tb, &QToolButton::clicked, this, [this, i]() { setPdfSidebarTab(i); });
        tabRow->addWidget(tb);
        pdfTabBtns_[i] = tb;
    }
    tabRow->addStretch();
    auto* closeBtn = new QToolButton(pdfSidebar_);
    closeBtn->setText("×");
    closeBtn->setFixedSize(24, 24);
    closeBtn->setToolTip("Close PDF Sidebar");
    connect(closeBtn, &QToolButton::clicked, this, [this]() { togglePdfSidebar(); });
    tabRow->addWidget(closeBtn);
    root->addLayout(tabRow);

    pdfStack_ = new QStackedWidget(pdfSidebar_);

    // Tab 0: Thumbnail Overview Grid + Multi-Select Send-to-Tab bar
    auto* thumbPage = new QWidget(pdfStack_);
    auto* thumbLay = new QVBoxLayout(thumbPage);
    thumbLay->setContentsMargins(0, 0, 0, 0);
    thumbLay->setSpacing(6);

    pdfThumbList_ = new QListWidget(thumbPage);
    pdfThumbList_->setObjectName("pdfThumbList");
    pdfThumbList_->setViewMode(QListView::IconMode);
    pdfThumbList_->setResizeMode(QListView::Adjust);
    pdfThumbList_->setMovement(QListView::Static);
    pdfThumbList_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    pdfThumbList_->setWrapping(true);
    pdfThumbList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pdfThumbList_->setIconSize(QSize(184, 238));
    pdfThumbList_->setGridSize(QSize(228, 270));
    pdfThumbList_->setSpacing(2);
    pdfThumbList_->setUniformItemSizes(true);
    pdfThumbList_->setWordWrap(true);
    pdfThumbList_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pdfThumbList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item || syncingPdfSidebar_) return;
        if (QApplication::keyboardModifiers() == Qt::NoModifier) {
            canvas->jumpToPage(item->data(Qt::UserRole).toInt());
        }
    });
    connect(pdfThumbList_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this](int) {
        queueVisibleThumbnails();
    });
    thumbSendBtn_ = new QPushButton("Send Page to Tab...", thumbPage);
    thumbSendBtn_->setObjectName("thumbSendPagesBtn");
    thumbSendBtn_->setCursor(Qt::PointingHandCursor);
    thumbSendBtn_->setStyleSheet(QString("QPushButton { background: %1; color: #FFFFFF; border: none; border-radius: 7px; padding: 6px 10px; font-size: 12px; font-weight: 600; }")
                                     .arg(theme.accent.name()));
    connect(thumbSendBtn_, &QPushButton::clicked, this, [this]() {
        promptSendPdfPages(selectedPdfPageItemIndices());
    });
    connect(pdfThumbList_, &QListWidget::itemSelectionChanged, this, [this]() {
        if (!thumbSendBtn_) return;
        const auto idxs = selectedPdfPageItemIndices();
        if (idxs.size() > 1) thumbSendBtn_->setText(QString("Send %1 Pages to Tab...").arg(idxs.size()));
        else thumbSendBtn_->setText("Send Page to Tab...");
    });
    connect(pdfThumbList_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto idxs = selectedPdfPageItemIndices();
        if (auto* hit = pdfThumbList_->itemAt(pos)) {
            const int pg = hit->data(Qt::UserRole).toInt();
            if (!idxs.contains(pg)) {
                pdfThumbList_->clearSelection();
                hit->setSelected(true);
                idxs = {pg};
            }
        }
        if (!idxs.isEmpty()) promptSendPdfPages(idxs);
    });
    thumbLay->addWidget(pdfThumbList_, 1);
    thumbLay->addWidget(thumbSendBtn_);
    pdfStack_->addWidget(thumbPage);

    // Tab 1: Outline / Table of Contents (QPdfBookmarkModel)
    auto* outlinePage = new QWidget(pdfStack_);
    auto* outlineLay = new QVBoxLayout(outlinePage);
    outlineLay->setContentsMargins(0, 0, 0, 0);
    outlineLay->setSpacing(6);
    pdfBookmarkModel_ = nullptr;
    pdfOutlineTree_ = new QTreeView(outlinePage);
    pdfOutlineTree_->setObjectName("pdfOutlineTree");
    pdfOutlineTree_->setHeaderHidden(true);
    pdfOutlineTree_->setIndentation(14);
    pdfOutlineTree_->setAnimated(true);
    pdfOutlineEmptyLbl_ = new QLabel("No outline / bookmarks in this PDF.", outlinePage);
    pdfOutlineEmptyLbl_->setAlignment(Qt::AlignCenter);
    pdfOutlineEmptyLbl_->setWordWrap(true);
    outlineLay->addWidget(pdfOutlineTree_, 1);
    outlineLay->addWidget(pdfOutlineEmptyLbl_);
    connect(pdfOutlineTree_, &QTreeView::clicked, this, [this](const QModelIndex& idx) {
        if (!idx.isValid() || !pdfBookmarkModel_) return;
        const int page = pdfBookmarkModel_->data(idx, static_cast<int>(QPdfBookmarkModel::Role::Page)).toInt();
        const QPointF loc = pdfBookmarkModel_->data(idx, static_cast<int>(QPdfBookmarkModel::Role::Location)).toPointF();
        if (page >= 0) canvas->jumpToPdfLocation(page, loc);
    });
    pdfStack_->addWidget(outlinePage);

    // Tab 2: PDF Full-Text Search (QPdfSearchModel)
    auto* searchPage = new QWidget(pdfStack_);
    auto* searchLay = new QVBoxLayout(searchPage);
    searchLay->setContentsMargins(0, 0, 0, 0);
    searchLay->setSpacing(8);

    auto* searchBarRow = new QHBoxLayout();
    searchBarRow->setSpacing(4);
    pdfSearchEdit_ = new QLineEdit(searchPage);
    pdfSearchEdit_->setObjectName("pdfSearchInput");
    pdfSearchEdit_->setPlaceholderText("Search PDF...");
    pdfSearchEdit_->setClearButtonEnabled(true);
    auto* prevMatchBtn = new QToolButton(searchPage);
    prevMatchBtn->setObjectName("pdfSearchPrevBtn");
    prevMatchBtn->setIcon(makeIcon("chevron_left", theme.text, 15));
    prevMatchBtn->setFixedSize(26, 26);
    prevMatchBtn->setToolTip("Previous Match");
    auto* nextMatchBtn = new QToolButton(searchPage);
    nextMatchBtn->setObjectName("pdfSearchNextBtn");
    nextMatchBtn->setIcon(makeIcon("chevron_right", theme.text, 15));
    nextMatchBtn->setFixedSize(26, 26);
    nextMatchBtn->setToolTip("Next Match");
    searchBarRow->addWidget(pdfSearchEdit_, 1);
    searchBarRow->addWidget(prevMatchBtn);
    searchBarRow->addWidget(nextMatchBtn);
    searchLay->addLayout(searchBarRow);

    pdfSearchStatusLbl_ = new QLabel("Type to search PDF text.", searchPage);
    pdfSearchStatusLbl_->setObjectName("pdfSearchStatusLabel");
    pdfSearchStatusLbl_->setStyleSheet("font-size: 11px;");
    searchLay->addWidget(pdfSearchStatusLbl_);

    pdfSearchList_ = new QListWidget(searchPage);
    pdfSearchList_->setObjectName("pdfSearchList");
    pdfSearchList_->setWordWrap(true);
    pdfSearchList_->setTextElideMode(Qt::ElideRight);
    pdfSearchList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    searchLay->addWidget(pdfSearchList_, 1);
    pdfStack_->addWidget(searchPage);

    pdfSearchModel_ = nullptr;
    connect(pdfSearchEdit_, &QLineEdit::textChanged, this, [this](const QString& q) {
        activeSearchIdx_ = -1;
        const QString trimmed = q.trimmed();
        if (trimmed.isEmpty()) {
            pdfSearchList_->clear();
            pdfSearchStatusLbl_->setText("Type to search PDF text.");
            canvas->clearPdfSearchHighlights();
            if (pdfSearchModel_) {
                delete pdfSearchModel_;
                pdfSearchModel_ = nullptr;
#ifdef __GLIBC__
                malloc_trim(0);
#endif
            }
            return;
        }
        ensurePdfSearchModel();
        if (!pdfSearchModel_) return;
        pdfSearchModel_->setSearchString(trimmed);
        pdfSearchStatusLbl_->setText("Searching...");
    });
    connect(pdfSearchEdit_, &QLineEdit::returnPressed, this, [this]() { stepPdfSearchMatch(1); });
    connect(prevMatchBtn, &QToolButton::clicked, this, [this]() { stepPdfSearchMatch(-1); });
    connect(nextMatchBtn, &QToolButton::clicked, this, [this]() { stepPdfSearchMatch(1); });
    connect(pdfSearchList_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const int idx = item->data(Qt::UserRole).toInt();
        activeSearchIdx_ = idx;
        refreshPdfSearchResults(true);
    });

    root->addWidget(pdfStack_, 1);

    pdfThumbTimer_.setInterval(12);
    connect(&pdfThumbTimer_, &QTimer::timeout, this, &SlateMainWindow::processNextThumbnailBatch);
    setPdfSidebarTab(0);
}

void SlateMainWindow::updatePdfThumbGrid() {
    if (!pdfThumbList_) return;
    const int vpW = pdfThumbList_->viewport()->width();
    const int cellW = std::max(196, (vpW > 40 ? vpW : 230) - 4);
    const int iconW = std::clamp(cellW - 22, 148, 200);
    const int iconH = qRound(iconW * 1.30);
    if (pdfThumbList_->iconSize().width() != iconW) {
        pdfThumbList_->setIconSize(QSize(iconW, iconH));
    }
    if (pdfThumbList_->gridSize().width() != cellW || pdfThumbList_->gridSize().height() != (iconH + 34)) {
        pdfThumbList_->setGridSize(QSize(cellW, iconH + 34));
    }
}

void SlateMainWindow::setPdfSidebarTab(int tabIdx) {
    pdfSidebarTab_ = std::clamp(tabIdx, 0, 2);
    if (pdfStack_) pdfStack_->setCurrentIndex(pdfSidebarTab_);
    if (pdfSidebarTab_ == 0) updatePdfThumbGrid();
    else if (pdfSidebarTab_ == 1) ensurePdfOutlineModel();
    else if (pdfSidebarTab_ == 2) ensurePdfSearchModel();
    const QString acc = theme.accent.name();
    for (int i = 0; i < 3; ++i) {
        if (!pdfTabBtns_[i]) continue;
        const bool sel = (i == pdfSidebarTab_);
        pdfTabBtns_[i]->setStyleSheet(QString(
            "QToolButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 5px 8px; font-size: 12px; font-weight: 600; }"
        ).arg(sel ? acc : "transparent", sel ? "#FFFFFF" : theme.text.name()));
    }
}

bool SlateMainWindow::isPdfSidebarVisible() const {
    return pdfSidebarOpen_ && pdfSidebar_ && pdfSidebar_->isVisible();
}

void SlateMainWindow::togglePdfSidebar(int tabIdx) {
    if (!canvas->hasPdf() || !pdfSidebar_) {
        pdfSidebarOpen_ = false;
        if (pdfSidebarAnim_) pdfSidebarAnim_->stop();
        if (pdfSidebar_) pdfSidebar_->hide();
        canvas->setContentLeftInset(0.0, true);
        return;
    }
    if (tabIdx >= 0 && pdfSidebarOpen_ && pdfSidebarTab_ != tabIdx) {
        setPdfSidebarTab(tabIdx);
        return;
    }
    pdfSidebarOpen_ = !pdfSidebarOpen_;
    const QString mPos = resolvedMainToolbarPos();
    const bool pinned = isToolPropsPinned();
    const QString pPos = resolvedToolPropsPos();
    FloatingCard* leftCard = nullptr;
    if (mPos == "left") leftCard = toolDock_;
    else if (pinned && pPos == "left") leftCard = drawer_;
    const int sideX = (leftCard && leftCard->isVisible()) ? (leftCard->geometry().right() + 10) : 16;
    const int topY = leftPill_->geometry().bottom() + 8;
    const int botY = zoomPill_->isVisible() ? (zoomPill_->geometry().top() - 8) : (height() - 16);
    const int availH = std::max(240, botY - topY);
    const QRect openRect(sideX, topY, 258, availH);
    const QRect closedRect(-258, topY, 258, availH);

    if (pdfSidebarOpen_) {
        if (tabIdx >= 0) setPdfSidebarTab(tabIdx);
        rebuildPdfThumbnails();
        pdfSidebar_->setGeometry(isVisible() ? closedRect : openRect);
        pdfSidebar_->show();
        pdfSidebar_->raise();
        updatePdfThumbGrid();
        queueVisibleThumbnails();
        if (pdfSidebarAnim_ && isVisible()) {
            pdfSidebarAnim_->stop();
            pdfSidebarAnim_->setDuration(120);
            pdfSidebarAnim_->setEasingCurve(QEasingCurve::OutCubic);
            pdfSidebarAnim_->setStartValue(closedRect);
            pdfSidebarAnim_->setEndValue(openRect);
            pdfSidebarAnim_->start();
        }
        canvas->setContentLeftInset(sideX + 258.0, true);
    } else {
        pdfThumbTimer_.stop();
        if (pdfSidebarAnim_ && isVisible() && pdfSidebar_->isVisible()) {
            pdfSidebarAnim_->stop();
            pdfSidebarAnim_->setDuration(95);
            pdfSidebarAnim_->setEasingCurve(QEasingCurve::OutCubic);
            pdfSidebarAnim_->setStartValue(pdfSidebar_->geometry());
            pdfSidebarAnim_->setEndValue(closedRect);
            pdfSidebarAnim_->start();
        } else {
            pdfSidebar_->hide();
        }
        canvas->setContentLeftInset(0.0, true);
    }
    if (pdfBtn_) pdfBtn_->setIcon(makeIcon("sidebar", pdfSidebarOpen_ ? theme.accent : theme.text, 18));
    relayout();
}

void SlateMainWindow::syncPdfSidebarVisibility() {
    const bool hasPdf = canvas->hasPdf();
    if (leftPdfSep_) leftPdfSep_->setVisible(hasPdf);
    if (pdfBtn_) pdfBtn_->setVisible(hasPdf);
    if (leftPill_) leftPill_->adjustSize();
    if (!hasPdf && (pdfSidebarOpen_ || canvas->contentLeftInset > 0.5)) {
        pdfSidebarOpen_ = false;
        if (pdfSidebarAnim_) pdfSidebarAnim_->stop();
        if (pdfSidebar_) pdfSidebar_->hide();
        pdfThumbTimer_.stop();
        canvas->setContentLeftInset(0.0, false);
        if (pdfBtn_) pdfBtn_->setIcon(makeIcon("sidebar", theme.text, 18));
    }
}

const QIcon& SlateMainWindow::pdfPlaceholderIcon() {
    if (pdfPlaceholderIcon_.isNull()) {
        QPixmap placeholder(156, 202);
        placeholder.fill(Qt::white);
        QPainter pp(&placeholder);
        pp.setPen(QColor(148, 163, 184, 120));
        pp.drawRect(0, 0, placeholder.width() - 1, placeholder.height() - 1);
        pp.end();
        pdfPlaceholderIcon_ = QIcon(placeholder);
    }
    return pdfPlaceholderIcon_;
}

void SlateMainWindow::ensurePdfOutlineModel() {
    if (pdfBookmarkModel_ || !canvas || !canvas->hasLivePdfDoc()) return;
    QPdfDocument* doc = canvas->pdfDocument();
    if (!doc) return;
    pdfBookmarkModel_ = new QPdfBookmarkModel(this);
    pdfBookmarkModel_->setDocument(doc);
    const bool hasBookmarks = (pdfBookmarkModel_->rowCount() > 0);
    if (pdfOutlineTree_) {
        pdfOutlineTree_->setModel(pdfBookmarkModel_);
        pdfOutlineTree_->setVisible(hasBookmarks);
        if (hasBookmarks) pdfOutlineTree_->expandToDepth(0);
    }
    if (pdfOutlineEmptyLbl_) pdfOutlineEmptyLbl_->setVisible(!hasBookmarks);
}

void SlateMainWindow::ensurePdfSearchModel() {
    if (pdfSearchModel_ || !canvas || !canvas->hasLivePdfDoc()) return;
    QPdfDocument* doc = canvas->pdfDocument();
    if (!doc) return;
    pdfSearchModel_ = new QPdfSearchModel(this);
    auto scheduleSearchRefresh = [this]() {
        if (searchRefreshQueued_) return;
        searchRefreshQueued_ = true;
        QTimer::singleShot(30, this, [this]() {
            searchRefreshQueued_ = false;
            refreshPdfSearchResults(false);
        });
    };
    connect(pdfSearchModel_, &QAbstractItemModel::rowsInserted, this, scheduleSearchRefresh);
    connect(pdfSearchModel_, &QAbstractItemModel::modelReset, this, scheduleSearchRefresh);
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    connect(pdfSearchModel_, &QPdfSearchModel::statusChanged, this, [scheduleSearchRefresh](QPdfSearchModel::Status) {
        scheduleSearchRefresh();
    });
#endif
    pdfSearchModel_->setDocument(doc);
    if (pdfSearchEdit_ && !pdfSearchEdit_->text().trimmed().isEmpty()) {
        pdfSearchModel_->setSearchString(pdfSearchEdit_->text().trimmed());
    }
}

void SlateMainWindow::syncPdfModels(bool attach) {
    if (pdfOutlineTree_) pdfOutlineTree_->setModel(nullptr);
    if (pdfBookmarkModel_) {
        delete pdfBookmarkModel_;
        pdfBookmarkModel_ = nullptr;
    }
    if (pdfSearchModel_) {
        delete pdfSearchModel_;
        pdfSearchModel_ = nullptr;
    }

    QPdfDocument* doc = (attach && canvas && canvas->hasLivePdfDoc()) ? canvas->pdfDocument() : nullptr;
    if (!doc) {
        if (pdfOutlineTree_) pdfOutlineTree_->setVisible(false);
        if (pdfOutlineEmptyLbl_) pdfOutlineEmptyLbl_->setVisible(true);
        if (pdfSearchList_) pdfSearchList_->clear();
        if (pdfSearchStatusLbl_) pdfSearchStatusLbl_->setText("Type to search PDF text.");
        if (pdfThumbList_) pdfThumbList_->clear();
        pdfThumbCache_.clear();
        pendingThumbPages_.clear();
        activeSearchIdx_ = -1;
        QPixmapCache::clear();
#ifdef __GLIBC__
        malloc_trim(0);
#endif
        QTimer::singleShot(150, []() {
            QPixmapCache::clear();
#ifdef __GLIBC__
            malloc_trim(0);
#endif
        });
        return;
    }

    if (pdfSidebarOpen_ && pdfSidebarTab_ == 1) {
        ensurePdfOutlineModel();
    }
    if ((pdfSidebarOpen_ && pdfSidebarTab_ == 2) ||
        (pdfSearchEdit_ && !pdfSearchEdit_->text().trimmed().isEmpty())) {
        ensurePdfSearchModel();
    }
    if (pdfSidebarOpen_) rebuildPdfThumbnails();
}

void SlateMainWindow::rebuildPdfThumbnails() {
    if (!pdfThumbList_) return;
    pdfThumbTimer_.stop();
    pendingThumbPages_.clear();
    syncingPdfSidebar_ = true;
    pdfThumbList_->clear();
    const QIcon& placeholderIcon = pdfPlaceholderIcon();

    const auto pages = canvas->pdfPageItems();
    for (int i = 0; i < pages.size(); ++i) {
        const auto& pg = pages[i];
        const int srcIdx = pg ? pg->pdfPageIndex : -1;
        auto* item = new QListWidgetItem(QString(srcIdx >= 0 ? "Page %1" : "Blank %1").arg(i + 1), pdfThumbList_);
        item->setData(Qt::UserRole, i);
        item->setData(Qt::UserRole + 1, srcIdx);
        item->setTextAlignment(Qt::AlignCenter);
        if (srcIdx >= 0 && pdfThumbCache_.contains(srcIdx)) {
            item->setIcon(*pdfThumbCache_.object(srcIdx));
            item->setData(Qt::UserRole + 2, true);
        } else {
            item->setIcon(placeholderIcon);
            item->setData(Qt::UserRole + 2, false);
        }
    }
    syncingPdfSidebar_ = false;
    syncPdfThumbSelection(canvas->currentPageIdx);
    queueVisibleThumbnails();
}

std::pair<int, int> SlateMainWindow::visibleThumbRowRange(int total) const {
    if (total <= 0 || !pdfThumbList_) return {0, -1};
    int lo = -1;
    int hi = -1;
    if (pdfThumbList_->isVisible() && pdfThumbList_->viewport()->width() > 20 && pdfThumbList_->viewport()->height() > 20) {
        const int vw = pdfThumbList_->viewport()->width();
        const int vh = pdfThumbList_->viewport()->height();
        const int xs[] = {vw / 2, std::max(16, vw / 3), std::min(vw - 16, (vw * 2) / 3)};
        for (int x : xs) {
            for (int y = 14; y < vh; y += 36) {
                if (auto* it = pdfThumbList_->itemAt(QPoint(x, y))) {
                    const int r = pdfThumbList_->row(it);
                    if (r >= 0) {
                        lo = (lo < 0) ? r : std::min(lo, r);
                        hi = std::max(hi, r);
                    }
                }
            }
        }
        // Fallback inside visible viewport using scrollbar ratio when probes fall in spacing
        if (lo < 0) {
            if (auto* sb = pdfThumbList_->verticalScrollBar()) {
                if (sb->maximum() > 0) {
                    const double frac = static_cast<double>(sb->value()) / sb->maximum();
                    const int center = std::clamp(qRound(frac * (total - 1)), 0, total - 1);
                    lo = std::max(0, center - 4);
                    hi = std::min(total - 1, center + 6);
                }
            }
        }
    }
    if (lo < 0) {
        const int cur = std::clamp(canvas->currentPageIdx, 0, total - 1);
        lo = std::max(0, cur - 3);
        hi = std::min(total - 1, cur + 8);
    }
    return {std::max(0, lo - 4), std::min(total - 1, hi + 10)};
}

void SlateMainWindow::queueVisibleThumbnails() {
    if (!pdfThumbList_ || !canvas->hasLivePdfDoc() || !pdfSidebarOpen_) return;
    const int total = pdfThumbList_->count();
    if (total <= 0) return;

    const auto [firstRow, lastRow] = visibleThumbRowRange(total);
    const int keepLo = std::max(0, firstRow - 36);
    const int keepHi = std::min(total - 1, lastRow + 36);
    const QIcon& placeholder = pdfPlaceholderIcon();
    for (int i = 0; i < total; ++i) {
        if (i >= keepLo && i <= keepHi) continue;
        QListWidgetItem* item = pdfThumbList_->item(i);
        if (item && item->data(Qt::UserRole + 2).toBool()) {
            item->setIcon(placeholder);
            item->setData(Qt::UserRole + 2, false);
        }
    }

    const auto pages = canvas->pdfPageItems();
    pendingThumbPages_.clear();
    for (int i = firstRow; i <= lastRow && i < pages.size(); ++i) {
        const int srcIdx = pages[i] ? pages[i]->pdfPageIndex : -1;
        if (srcIdx < 0) continue;
        if (QIcon* cached = pdfThumbCache_.object(srcIdx)) {
            if (QListWidgetItem* item = pdfThumbList_->item(i)) {
                if (!item->data(Qt::UserRole + 2).toBool()) {
                    item->setIcon(*cached);
                    item->setData(Qt::UserRole + 2, true);
                }
            }
        } else if (!pendingThumbPages_.contains(srcIdx)) {
            pendingThumbPages_.append(srcIdx);
        }
    }
    if (!pendingThumbPages_.isEmpty() && !pdfThumbTimer_.isActive()) {
        pdfThumbTimer_.start();
    }
}

void SlateMainWindow::processNextThumbnailBatch() {
    if (!pdfSidebarOpen_ || pendingThumbPages_.isEmpty() || !canvas->hasLivePdfDoc() || !pdfThumbList_) {
        pdfThumbTimer_.stop();
        return;
    }
    QPdfDocument* doc = canvas->pdfDocument();
    if (!doc) { pdfThumbTimer_.stop(); return; }
    int rendered = 0;
    while (!pendingThumbPages_.isEmpty() && rendered < 4) {
        const int srcIdx = pendingThumbPages_.takeFirst();
        if (srcIdx < 0 || srcIdx >= doc->pageCount() || pdfThumbCache_.contains(srcIdx)) continue;
        const QSizeF pt = doc->pagePointSize(srcIdx);
        const QSize thumbSz = pt.isEmpty() ? QSize(156, 202) : pt.scaled(QSize(156, 202), Qt::KeepAspectRatio).toSize();
        const QImage img = doc->render(srcIdx, QSize(qRound(thumbSz.width() * 1.5), qRound(thumbSz.height() * 1.5)));
        if (!img.isNull()) {
            QPixmap pm(img.size());
            pm.fill(Qt::white);
            QPainter p(&pm);
            p.drawImage(0, 0, img);
            p.setPen(QPen(QColor(100, 116, 139, 95), 1.5));
            p.drawRect(0, 0, pm.width() - 1, pm.height() - 1);
            p.end();
            pm.setDevicePixelRatio(1.5);
            pdfThumbCache_.insert(srcIdx, new QIcon(pm), 1);
        }
        ++rendered;
    }
    const int total = pdfThumbList_->count();
    const auto [visStart, visEnd] = visibleThumbRowRange(total);
    const int visLo = std::max(0, visStart - 24);
    const int visHi = std::min(total - 1, visEnd + 32);
    const auto pages = canvas->pdfPageItems();
    for (int i = visLo; i <= visHi && i < pages.size(); ++i) {
        const int srcIdx = pages[i] ? pages[i]->pdfPageIndex : -1;
        if (srcIdx >= 0) {
            if (QIcon* ic = pdfThumbCache_.object(srcIdx)) {
                QListWidgetItem* item = pdfThumbList_->item(i);
                item->setIcon(*ic);
                item->setData(Qt::UserRole + 2, true);
            }
        }
    }
    if (pendingThumbPages_.isEmpty()) pdfThumbTimer_.stop();
}

void SlateMainWindow::syncPdfThumbSelection(int cur) {
    if (!pdfThumbList_ || cur < 0 || cur >= pdfThumbList_->count()) return;
    syncingPdfSidebar_ = true;
    pdfThumbList_->setCurrentRow(cur);
    pdfThumbList_->scrollToItem(pdfThumbList_->item(cur));
    syncingPdfSidebar_ = false;
    queueVisibleThumbnails();
}

void SlateMainWindow::refreshPdfSearchResults(bool jumpToActive) {
    if (!pdfSearchModel_ || !pdfSearchList_ || !pdfSearchStatusLbl_) return;
    const QString query = pdfSearchEdit_ ? pdfSearchEdit_->text().trimmed() : QString();
    if (query.isEmpty()) {
        pdfSearchList_->clear();
        pdfSearchStatusLbl_->setText("Type to search PDF text.");
        canvas->clearPdfSearchHighlights();
        return;
    }
    constexpr int kMaxListedMatches = 1500;
    const int total = pdfSearchModel_->rowCount(QModelIndex());
    const int listedCount = std::min(total, kMaxListedMatches);
    if (total > 0 && (activeSearchIdx_ < 0 || activeSearchIdx_ >= total)) activeSearchIdx_ = 0;

    if (pdfSearchList_->count() > listedCount) pdfSearchList_->clear();
    for (int i = pdfSearchList_->count(); i < listedCount; ++i) {
        const QPdfLink res = pdfSearchModel_->resultAtIndex(i);
        const QString snippet = (res.contextBefore() + " " + query + " " + res.contextAfter()).simplified();
        auto* item = new QListWidgetItem(QString("Page %1 — %2").arg(res.page() + 1).arg(snippet), pdfSearchList_);
        item->setData(Qt::UserRole, i);
    }
    if (activeSearchIdx_ >= 0 && activeSearchIdx_ < pdfSearchList_->count()) {
        pdfSearchList_->setCurrentRow(activeSearchIdx_);
    }

    QHash<int, QList<QRectF>> byPage;
    for (int i = 0; i < listedCount; ++i) {
        const QPdfLink res = pdfSearchModel_->resultAtIndex(i);
        byPage[res.page()].append(res.rectangles());
    }
    int activePage = -1;
    QRectF activeRect;
    if (activeSearchIdx_ >= 0 && activeSearchIdx_ < total) {
        const QPdfLink cur = pdfSearchModel_->resultAtIndex(activeSearchIdx_);
        activePage = cur.page();
        if (!cur.rectangles().isEmpty()) activeRect = cur.rectangles().first();
        if (jumpToActive) {
            canvas->jumpToPdfLocation(cur.page(), activeRect.isEmpty() ? cur.location() : activeRect.topLeft());
        }
    }
    canvas->setPdfSearchHighlights(activePage, activeRect, byPage);

#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    const bool searching = (pdfSearchModel_->status() == QPdfSearchModel::Status::Searching);
#else
    const bool searching = false;
#endif
    if (total == 0) {
        pdfSearchStatusLbl_->setText(searching ? "Searching..." : "No matches found.");
    } else {
        pdfSearchStatusLbl_->setText(QString("Match %1 of %2%3").arg(activeSearchIdx_ + 1).arg(total).arg(searching ? " (searching...)" : ""));
    }
}

void SlateMainWindow::stepPdfSearchMatch(int delta) {
    if (!pdfSearchModel_) return;
    const int total = pdfSearchModel_->rowCount(QModelIndex());
    if (total <= 0) return;
    if (activeSearchIdx_ < 0) activeSearchIdx_ = 0;
    else activeSearchIdx_ = (activeSearchIdx_ + delta + total) % total;
    refreshPdfSearchResults(true);
}

QString SlateMainWindow::recoveryFilePath() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + "/recovery.slate";
}

void SlateMainWindow::clearRecoveryFile() const {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString p = dir + "/recovery.slate";
    if (QFileInfo::exists(p)) QFile::remove(p);
}

void SlateMainWindow::addRecentFile(const QString& path) {
    if (path.isEmpty()) return;
    QStringList list = prefs.value("recent_files").toStringList();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > 8) list.removeLast();
    prefs["recent_files"] = list;
    savePrefs();
}

void SlateMainWindow::runAutoSaveTick() {
    if (!prefs.value("auto_save", true).toBool()) return;
    if (!isDirty_ || canvas->hasPendingEditActivity()) return;
    if (!currentFilePath_.isEmpty()) {
        if (saveSlateFile(currentFilePath_, canvas->snapshotState(), nullptr)) {
            markDirty(false);
            clearRecoveryFile();
        }
    } else {
        saveSlateFile(recoveryFilePath(), canvas->snapshotState(), nullptr);
    }
}

QString SlateMainWindow::deriveTabTitle(const SlateTabDoc& tab, int index) const {
    if (!tab.filePath.isEmpty()) {
        return QFileInfo(tab.filePath).fileName();
    }
    const QString& pdfPath = (index == activeTabIdx_ && canvas) ? canvas->sourcePdfPath : tab.state.sourcePdfPath;
    if (!pdfPath.isEmpty()) {
        return QFileInfo(pdfPath).fileName();
    }
    return QString("Board %1").arg(index + 1);
}

void SlateMainWindow::saveActiveTabSnapshot() {
    if (activeTabIdx_ < 0 || activeTabIdx_ >= tabs_.size() || !canvas) return;
    SlateTabDoc& tab = tabs_[activeTabIdx_];
    tab.state = canvas->snapshotState(false);
    tab.history = canvas->snapshotUndoRedo();
    tab.filePath = currentFilePath_;
    tab.dirty = isDirty_;
    tab.currentPageIdx = canvas->currentPageIdx;
    tab.title = deriveTabTitle(tab, activeTabIdx_);
}

void SlateMainWindow::loadTabIntoCanvas(int idx) {
    if (idx < 0 || idx >= tabs_.size() || !canvas) return;
    if (pdfThumbList_) pdfThumbList_->clear();
    pdfThumbCache_.clear();
    pendingThumbPages_.clear();
    canvas->cancelAsyncTask();
    restoringTab_ = true;
    canvas->resetForNewBoard();

    const SlateTabDoc& tab = tabs_[idx];
    currentFilePath_ = tab.filePath;
    isDirty_ = tab.dirty;
    if (tab.state.items.isEmpty() && tab.state.sourcePdfPath.isEmpty() &&
        tab.state.pdfBytes.isEmpty() && tab.filePath.isEmpty() &&
        tab.history.undoStack.isEmpty()) {
        applyDocDefaultsToCanvas();
        canvas->restoreTabState(tab.state, 0, tab.history);
        if (tab.state.items.isEmpty() && tab.state.camX == 0.0 && tab.state.camY == 0.0) {
            canvas->resetView();
        }
    } else {
        canvas->restoreTabState(tab.state, tab.currentPageIdx, tab.history);
    }
    restoringTab_ = false;
    isDirty_ = tab.dirty;
    // Synchronize dirty/title without clobbering active tab state via markDirty
    const QString name = currentFilePath_.isEmpty() ? QStringLiteral("Slate")
                                                    : QStringLiteral("Slate — %1").arg(QFileInfo(currentFilePath_).fileName());
    const QString fullTitle = isDirty_ ? (name + QStringLiteral(" •")) : name;
    setWindowTitle(fullTitle);
    if (titleCaptionLbl_) titleCaptionLbl_->setText(fullTitle);
    syncPdfSidebarVisibility();
    syncScrollBar();
    rebuildDocTabBar();
    relayout();
    canvas->setFocus();
}

void SlateMainWindow::buildTitleBar(QWidget* shellParent) {
    titleBar_ = new SlateTitleBar(theme, shellParent);
    titleBar_->setObjectName("customTitleBar");
    auto* lay = new QHBoxLayout(titleBar_);
    lay->setContentsMargins(12, 0, 0, 0);
    lay->setSpacing(6);

    titleIconLbl_ = new QLabel(titleBar_);
    titleIconLbl_->setPixmap(QIcon(":/icons/slate-whiteboard.svg").pixmap(18, 18));
    titleIconLbl_->setFixedSize(20, 20);
    lay->addWidget(titleIconLbl_);

    titleCaptionLbl_ = new QLabel("Slate", titleBar_);
    titleCaptionLbl_->setObjectName("titleCaptionLbl");
    lay->addWidget(titleCaptionLbl_);

    titleNewTabBtn_ = new QToolButton(titleBar_);
    titleNewTabBtn_->setObjectName("titleNewTabBtn");
    titleNewTabBtn_->setFixedSize(24, 24);
    titleNewTabBtn_->setCursor(Qt::PointingHandCursor);
    titleNewTabBtn_->setToolTip("New Tab (Ctrl+T)");
    connect(titleNewTabBtn_, &QToolButton::clicked, this, [this]() { addNewTab(true); });
    lay->addWidget(titleNewTabBtn_);

    docTabBar_ = new QWidget(titleBar_);
    docTabBar_->setObjectName("docTabBar");
    docTabBar_->hide();
    lay->addWidget(docTabBar_);

    lay->addStretch(1);

    titleMinBtn_ = new QToolButton(titleBar_);
    titleMinBtn_->setObjectName("titleMinBtn");
    titleMinBtn_->setFixedSize(42, 36);
    titleMinBtn_->setCursor(Qt::PointingHandCursor);
    titleMinBtn_->setToolTip("Minimize");
    connect(titleMinBtn_, &QToolButton::clicked, this, &QWidget::showMinimized);

    titleMaxBtn_ = new QToolButton(titleBar_);
    titleMaxBtn_->setObjectName("titleMaxBtn");
    titleMaxBtn_->setFixedSize(42, 36);
    titleMaxBtn_->setCursor(Qt::PointingHandCursor);
    connect(titleMaxBtn_, &QToolButton::clicked, this, [this]() {
        if (isFullScreen()) toggleFullscreen();
        else if (isMaximized()) showNormal();
        else showMaximized();
    });

    titleCloseBtn_ = new QToolButton(titleBar_);
    titleCloseBtn_->setObjectName("titleCloseBtn");
    titleCloseBtn_->setFixedSize(44, 36);
    titleCloseBtn_->setCursor(Qt::PointingHandCursor);
    titleCloseBtn_->setToolTip("Close");
    connect(titleCloseBtn_, &QToolButton::clicked, this, &QWidget::close);

    lay->addWidget(titleMinBtn_);
    lay->addWidget(titleMaxBtn_);
    lay->addWidget(titleCloseBtn_);
}

void SlateMainWindow::syncTitleBarControls() {
    if (!titleBar_) return;
    const QString fg = theme.text.name();
    const QString muted = theme.textMuted.name();
    const QString hov = theme.hoverBg.name(QColor::HexArgb);
    if (titleCaptionLbl_) {
        titleCaptionLbl_->setStyleSheet(QString("color: %1; font-size: 12px; font-weight: 600; background: transparent; padding: 0 4px;").arg(muted));
    }
    if (titleNewTabBtn_) {
        titleNewTabBtn_->setIcon(makeIcon("plus", theme.textMuted, 14));
        titleNewTabBtn_->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 6px; padding: 2px; }"
                                               "QToolButton:hover { background: %1; }").arg(hov));
    }
    const QString ctrlCss = QString(
        "QToolButton { background: transparent; border: none; border-radius: 0px; padding: 0px; }"
        "QToolButton:hover { background: %1; }"
    ).arg(hov);
    if (titleMinBtn_) {
        titleMinBtn_->setIconSize(QSize(14, 14));
        titleMinBtn_->setIcon(makeTitleCtrlIcon("min", theme.text));
        titleMinBtn_->setStyleSheet(ctrlCss);
    }
    if (titleMaxBtn_) {
        const bool isMax = isMaximized();
        titleMaxBtn_->setIconSize(QSize(14, 14));
        titleMaxBtn_->setIcon(makeTitleCtrlIcon(isMax ? "restore" : "max", theme.text));
        titleMaxBtn_->setToolTip(isMax ? "Restore Down" : "Maximize");
        titleMaxBtn_->setStyleSheet(ctrlCss);
    }
    if (titleCloseBtn_) {
        titleCloseBtn_->setIconSize(QSize(14, 14));
        titleCloseBtn_->setIcon(makeTitleCtrlIcon("close", theme.text));
        titleCloseBtn_->setStyleSheet(
            "QToolButton { background: transparent; border: none; border-radius: 0px; padding: 0px; }"
            "QToolButton:hover { background: #E11D48; }"
        );
    }
    if (leftTabSep_) leftTabSep_->setStyleSheet(QString("background: %1;").arg(theme.separator.name(QColor::HexArgb)));
    if (tabsFsBtn_) {
        const QString curTitle = (activeTabIdx_ >= 0 && activeTabIdx_ < tabs_.size())
                                     ? deriveTabTitle(tabs_[activeTabIdx_], activeTabIdx_)
                                     : QStringLiteral("Tabs");
        const QString shortT = (curTitle.length() > 14) ? (curTitle.left(11) + "...") : curTitle;
        tabsFsBtn_->setText(tabs_.size() > 1
                                ? QString("%1 (%2/%3) ▾").arg(shortT).arg(activeTabIdx_ + 1).arg(tabs_.size())
                                : QString("Tabs (1) ▾"));
        tabsFsBtn_->setStyleSheet(QString(
            "QToolButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 3px 9px; font-size: 12px; font-weight: 600; }"
            "QToolButton:hover { background: %3; }"
        ).arg(theme.isDark ? "rgba(255,255,255,16)" : "rgba(15,23,42,12)", fg, hov));
        const bool showFsTabs = isFullScreen() && !zenMode_;
        tabsFsBtn_->setVisible(showFsTabs);
        if (leftTabSep_) leftTabSep_->setVisible(showFsTabs);
        if (leftPill_) leftPill_->adjustSize();
    }
    Q_UNUSED(fg);
}

void SlateMainWindow::showTabsPopupMenu(QWidget* anchor) {
    QMenu menu(this);
    menu.setObjectName("tabsFullscreenMenu");
    menu.setStyleSheet(QString(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 6px; }"
        "QMenu::item { padding: 7px 16px; border-radius: 6px; }"
        "QMenu::item:selected { background: %4; color: #FFFFFF; }"
    ).arg(theme.isDark ? "#1E2028" : "#FFFFFF",
          theme.text.name(),
          theme.isDark ? "rgba(255,255,255,30)" : "rgba(15,23,42,26)",
          theme.accent.name()));

    for (int i = 0; i < tabs_.size(); ++i) {
        const QString title = deriveTabTitle(tabs_[i], i);
        const bool dirty = (i == activeTabIdx_ ? isDirty_ : tabs_[i].dirty);
        const QString label = QString("%1%2").arg(title, dirty ? " •" : "");
        QAction* act = menu.addAction(label, this, [this, i]() { switchToTab(i); });
        if (i < 9) act->setShortcut(QKeySequence(QString("Ctrl+%1").arg(i + 1)));
        act->setCheckable(true);
        act->setChecked(i == activeTabIdx_);
    }
    menu.addSeparator();
    menu.addAction("New Tab", QKeySequence("Ctrl+T"), this, [this]() { addNewTab(true); });
    if (tabs_.size() > 1) {
        menu.addAction("Close Active Tab", QKeySequence("Ctrl+W"), this, [this]() { closeTab(activeTabIdx_); });
    }
    if (anchor) {
        menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height() + 6)));
    } else {
        menu.exec(QCursor::pos());
    }
}

void SlateMainWindow::buildDocTabBar() {
    // Built inline inside custom Chrome/Helium title bar (buildTitleBar)
}

void SlateMainWindow::rebuildDocTabBar() {
    if (!docTabBar_) return;
    if (docTabBar_->layout()) {
        clearLayoutRecursive(docTabBar_->layout());
        delete docTabBar_->layout();
    }
    auto* lay = new QHBoxLayout(docTabBar_);
    lay->setContentsMargins(2, 4, 4, 0);
    lay->setSpacing(3);

    const QString fg = theme.text.name();
    const QString muted = theme.textMuted.name();
    const QString hov = theme.hoverBg.name(QColor::HexArgb);
    const QString acc = theme.accent.name();
    const QString actBg = theme.isDark ? "#1E2330" : "#FFFFFF";
    const QString actBd = theme.isDark ? "rgba(255,255,255,26)" : "rgba(15,23,42,22)";
    const QString inactBg = theme.isDark ? "rgba(255,255,255,8)" : "rgba(15,23,42,8)";

    for (int i = 0; i < tabs_.size(); ++i) {
        SlateTabDoc& tab = tabs_[i];
        tab.title = deriveTabTitle(tab, i);
        const bool isAct = (i == activeTabIdx_);
        const bool dirty = (isAct ? isDirty_ : tab.dirty);

        auto* pill = new QWidget(docTabBar_);
        pill->setObjectName(QString("docTabItem_%1").arg(i));
        pill->setFixedHeight(32);
        pill->setStyleSheet(QString(
            "QWidget#%1 { background: %2; border: 1px solid %3; border-bottom: none;"
            " border-top-left-radius: 9px; border-top-right-radius: 9px; border-bottom-left-radius: 0px; border-bottom-right-radius: 0px; }"
        ).arg(pill->objectName(),
              isAct ? actBg : inactBg,
              isAct ? actBd : QStringLiteral("transparent")));
        auto* pl = new QHBoxLayout(pill);
        pl->setContentsMargins(10, 0, tabs_.size() > 1 ? 5 : 10, 0);
        pl->setSpacing(5);

        if (isAct) {
            auto* dot = new QWidget(pill);
            dot->setFixedSize(6, 6);
            dot->setStyleSheet(QString("background: %1; border-radius: 3px;").arg(acc));
            pl->addWidget(dot);
        }

        QString label = tab.title;
        if (label.length() > 18) label = label.left(15) + "...";
        if (dirty) label += " •";

        auto* btn = new QPushButton(label, pill);
        btn->setObjectName(QString("docTabBtn_%1").arg(i));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(tab.filePath.isEmpty() ? tab.title : tab.filePath);
        btn->setStyleSheet(QString("QPushButton { background: transparent; border: none; color: %1; font-size: 12px; font-weight: %2; padding: 2px 2px; }"
                                   "QPushButton:hover { color: %3; }")
                               .arg(isAct ? fg : muted, isAct ? "600" : "500", fg));
        connect(btn, &QPushButton::clicked, this, [this, i]() { switchToTab(i); });
        pl->addWidget(btn);

        if (tabs_.size() > 1) {
            auto* closeB = new QToolButton(pill);
            closeB->setObjectName(QString("docTabClose_%1").arg(i));
            closeB->setText("×");
            closeB->setFixedSize(18, 18);
            closeB->setCursor(Qt::PointingHandCursor);
            closeB->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 9px; color: %1; font-size: 13px; padding: 0; }"
                                          "QToolButton:hover { background: %2; color: %3; }")
                                      .arg(muted, hov, fg));
            connect(closeB, &QToolButton::clicked, this, [this, i]() { closeTab(i); });
            pl->addWidget(closeB);
        }
        lay->addWidget(pill);
    }

    auto* addBtn = new QToolButton(docTabBar_);
    addBtn->setObjectName("docTabAddBtn");
    addBtn->setIcon(makeIcon("plus", theme.text, 14));
    addBtn->setFixedSize(26, 26);
    addBtn->setCursor(Qt::PointingHandCursor);
    addBtn->setToolTip("New Tab (Ctrl+T)");
    addBtn->setStyleSheet(QString("QToolButton { background: transparent; border: none; border-radius: 7px; padding: 0; margin-bottom: 3px; }"
                                  "QToolButton:hover { background: %1; }").arg(hov));
    connect(addBtn, &QToolButton::clicked, this, [this]() { addNewTab(true); });
    lay->addWidget(addBtn);

    for (auto* w : docTabBar_->findChildren<QWidget*>()) w->show();
    docTabBar_->adjustSize();
    syncTitleBarControls();
    relayout();
}

int SlateMainWindow::addNewTab(bool switchTo) {
    saveActiveTabSnapshot();

    SlateTabDoc fresh;
    fresh.state.bgPattern = prefs.value("default_pattern", "dots").toString();
    const QString patColHex = prefs.value("default_pattern_color", "").toString();
    fresh.state.patternColor = patColHex;
    fresh.state.gridSpacing = prefs.value("default_grid_spacing", 32).toInt();
    fresh.state.gridOpacity = prefs.value("default_grid_opacity", 0.22).toDouble();
    fresh.state.layoutMode = prefs.value("default_layout", "infinite").toString();
    fresh.state.pageSize = prefs.value("default_page_size", "A4").toString();
    fresh.state.pageOrientation = prefs.value("default_orientation", "portrait").toString();
    fresh.state.showPageBorders = prefs.value("show_page_borders", true).toBool();
    const QString bgKey = theme.isDark ? "default_bg_color_dark" : "default_bg_color_light";
    fresh.state.bgColor = prefs.value(bgKey, theme.defaultCanvasBg.name()).toString();
    fresh.title = QString("Board %1").arg(tabs_.size() + 1);
    tabs_.append(fresh);
    const int newIdx = static_cast<int>(tabs_.size()) - 1;

    if (switchTo) {
        activeTabIdx_ = newIdx;
        loadTabIntoCanvas(newIdx);
    } else {
        rebuildDocTabBar();
    }
    return newIdx;
}

bool SlateMainWindow::switchToTab(int idx) {
    if (idx < 0 || idx >= tabs_.size()) return false;
    if (idx == activeTabIdx_) return true;
    saveActiveTabSnapshot();
    activeTabIdx_ = idx;
    loadTabIntoCanvas(idx);
    return true;
}

bool SlateMainWindow::closeTab(int idx) {
    if (tabs_.size() <= 1 || idx < 0 || idx >= tabs_.size()) return false;
    if (idx == activeTabIdx_) {
        if (!maybeSaveChanges()) return false;
    } else if (tabs_[idx].dirty && prefs.value("prompt_save_on_close", true).toBool()) {
        switchToTab(idx);
        if (!maybeSaveChanges()) return false;
    }
    tabs_.removeAt(idx);
    if (activeTabIdx_ == idx) {
        activeTabIdx_ = std::min(idx, static_cast<int>(tabs_.size()) - 1);
        loadTabIntoCanvas(activeTabIdx_);
    } else {
        if (activeTabIdx_ > idx) --activeTabIdx_;
        rebuildDocTabBar();
    }
    return true;
}

void SlateMainWindow::buildSnipBar() {
    snipBar_ = new FloatingCard(theme, 14.0, this);
    snipBar_->setObjectName("snipBar");
    snipBar_->hide();
}

void SlateMainWindow::rebuildSnipBar() {
    if (!snipBar_) return;
    if (snipBar_->layout()) {
        clearLayoutRecursive(snipBar_->layout());
        delete snipBar_->layout();
    }
    auto* lay = new QHBoxLayout(snipBar_);
    lay->setContentsMargins(12, 6, 12, 6);
    lay->setSpacing(6);

    const QString fg = theme.text.name();
    const QString acc = theme.accent.name();
    const QString chipBg = theme.isDark ? "rgba(255,255,255,18)" : "rgba(15,23,42,14)";
    const QString hov = theme.hoverBg.name(QColor::HexArgb);

    auto* iconLbl = new QLabel(snipBar_);
    iconLbl->setPixmap(makeIcon("scissors", theme.accent, 16).pixmap(16, 16));
    iconLbl->setFixedSize(18, 18);
    lay->addWidget(iconLbl);

    auto* lbl = new QLabel("Snip copied", snipBar_);
    lbl->setStyleSheet("font-size: 12px; font-weight: 700;");
    lay->addWidget(lbl);

    for (int i = 0; i < tabs_.size(); ++i) {
        if (i == activeTabIdx_) continue;
        const QString title = deriveTabTitle(tabs_[i], i);
        auto* btn = new QPushButton(QString("Send to %1").arg(title), snipBar_);
        btn->setObjectName(QString("snipSendTab_%1").arg(i));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 4px 10px; font-size: 12px; font-weight: 600; }"
                                   "QPushButton:hover { background: %3; }")
                               .arg(chipBg, fg, hov));
        connect(btn, &QPushButton::clicked, this, [this, i]() {
            sendPngToTab(pendingSnipPng_, pendingSnipWorldSize_, i);
            snipBar_->hide();
        });
        lay->addWidget(btn);
    }

    auto* newTabBtn = new QPushButton("Send to New Tab", snipBar_);
    newTabBtn->setObjectName("snipSendNewTabBtn");
    newTabBtn->setCursor(Qt::PointingHandCursor);
    newTabBtn->setStyleSheet(QString("QPushButton { background: %1; color: #FFFFFF; border: none; border-radius: 7px; padding: 4px 11px; font-size: 12px; font-weight: 600; }")
                                 .arg(acc));
    connect(newTabBtn, &QPushButton::clicked, this, [this]() {
        sendPngToTab(pendingSnipPng_, pendingSnipWorldSize_, -1);
        snipBar_->hide();
    });
    lay->addWidget(newTabBtn);

    auto* copyHereBtn = new QPushButton("Insert Here", snipBar_);
    copyHereBtn->setObjectName("snipInsertHereBtn");
    copyHereBtn->setCursor(Qt::PointingHandCursor);
    copyHereBtn->setStyleSheet(QString("QPushButton { background: %1; color: %2; border: none; border-radius: 7px; padding: 4px 9px; font-size: 12px; }")
                                   .arg(chipBg, fg));
    connect(copyHereBtn, &QPushButton::clicked, this, [this]() {
        sendPngToTab(pendingSnipPng_, pendingSnipWorldSize_, activeTabIdx_);
        snipBar_->hide();
    });
    lay->addWidget(copyHereBtn);

    auto* closeB = new QToolButton(snipBar_);
    closeB->setText("×");
    closeB->setFixedSize(22, 22);
    connect(closeB, &QToolButton::clicked, this, [this]() {
        if (snipBar_) snipBar_->hide();
        relayout();
    });
    lay->addWidget(closeB);

    for (auto* w : snipBar_->findChildren<QWidget*>()) w->show();
    snipBar_->adjustSize();
}

QVector<int> SlateMainWindow::selectedPdfPageItemIndices() const {
    QVector<int> out;
    if (pdfThumbList_) {
        for (const QListWidgetItem* it : pdfThumbList_->selectedItems()) {
            if (it) out.append(it->data(Qt::UserRole).toInt());
        }
        std::sort(out.begin(), out.end());
    }
    if (out.isEmpty() && canvas && canvas->hasPdf()) {
        out.append(canvas->currentPageIdx);
    }
    return out;
}

void SlateMainWindow::promptSendPdfPages(const QVector<int>& pageIndices) {
    if (pageIndices.isEmpty()) return;
    QMenu menu(this);
    menu.setStyleSheet(QString(
        "QMenu { background: %1; color: %2; border: 1px solid %3; border-radius: 10px; padding: 6px; }"
        "QMenu::item { padding: 7px 16px; border-radius: 6px; }"
        "QMenu::item:selected { background: %4; color: #FFFFFF; }"
    ).arg(theme.isDark ? "#1E2028" : "#FFFFFF",
          theme.text.name(),
          theme.isDark ? "rgba(255,255,255,30)" : "rgba(15,23,42,26)",
          theme.accent.name()));

    menu.addAction(QString("Send %1 Page(s) to New Scratch Tab").arg(pageIndices.size()), this, [this, pageIndices]() {
        sendPdfPagesToTab(pageIndices, -1);
    });
    bool addedOther = false;
    for (int i = 0; i < tabs_.size(); ++i) {
        if (i == activeTabIdx_) continue;
        if (!addedOther) {
            menu.addSeparator();
            addedOther = true;
        }
        const QString title = deriveTabTitle(tabs_[i], i);
        menu.addAction(QString("Send to Tab: %1").arg(title), this, [this, pageIndices, i]() {
            sendPdfPagesToTab(pageIndices, i);
        });
    }
    menu.exec(QCursor::pos());
}

bool SlateMainWindow::sendPngToTab(const QByteArray& pngBytes, const QSizeF& worldSize, int targetTabIdx) {
    if (pngBytes.isEmpty() || !canvas) return false;
    QImage decoded;
    if (!decoded.loadFromData(pngBytes, "PNG") || decoded.isNull()) return false;

    int dest = targetTabIdx;
    if (dest < 0 || dest >= tabs_.size()) {
        dest = addNewTab(false);
    }

    double w = worldSize.isValid() && worldSize.width() > 1.0 ? worldSize.width() : static_cast<double>(decoded.width());
    double h = worldSize.isValid() && worldSize.height() > 1.0 ? worldSize.height() : static_cast<double>(decoded.height());
    constexpr double kMaxDim = 620.0;
    if (w > kMaxDim || h > kMaxDim) {
        const double sc = kMaxDim / std::max(w, h);
        w *= sc;
        h *= sc;
    }

    if (dest == activeTabIdx_) {
        canvas->insertImageBytes(pngBytes, "Snip");
        return true;
    }

    saveActiveTabSnapshot();
    SlateTabDoc& target = tabs_[dest];
    auto item = std::make_shared<BoardItem>();
    item->kind = BoardItem::Kind::Image;
    item->w = w;
    item->h = h;
    item->opacity = 1.0;
    item->imageBytes = pngBytes;

    // Stack neatly below existing content on target tab without overlap, horizontally centered on x = 0 page axis
    double placeY = 80.0;
    if (!target.state.items.isEmpty()) {
        double maxBottom = -1e18;
        for (const auto& existing : target.state.items) {
            if (existing) maxBottom = std::max(maxBottom, existing->tightBounds().bottom());
        }
        if (maxBottom > -1e17) placeY = maxBottom + 28.0;
    }
    item->x = -w * 0.5;
    item->y = placeY;
    item->invalidateGeometry();
    target.state.items.append(item);
    if (target.state.layoutMode == "continuous") {
        const QSizeF pgSz = pageDimensions(target.state.pageSize, target.state.pageOrientation);
        const double step = pgSz.height() + 40.0;
        const int needed = std::max(1, static_cast<int>(std::ceil((placeY + h + 40.0) / std::max(100.0, step))));
        target.state.pageCount = std::max(target.state.pageCount, needed);
    }
    target.dirty = true;
    target.title = deriveTabTitle(target, dest);

    if (prefs.value("switch_tab_on_send", true).toBool()) {
        switchToTab(dest);
        canvas->selectedIds = {item->id};
        canvas->tool = "select";
        canvas->updateToolCursor();
        syncToolButtons();
        if (placeY <= 140.0) {
            canvas->resetView();
        } else {
            canvas->offset = QPointF(canvas->idealViewCenterX(),
                                     std::min(92.0, canvas->height() * 0.5 - (item->y + item->h * 0.5) * canvas->zoom));
            canvas->clampPdfOnlyPanOffset();
            emit canvas->scrollChanged();
            canvas->update();
        }
        emit canvas->selectionChanged(1);
    } else {
        rebuildDocTabBar();
    }
    return true;
}

bool SlateMainWindow::sendPdfPagesToTab(const QVector<int>& pageItemIndices, int targetTabIdx) {
    if (!canvas || !canvas->hasPdf() || pageItemIndices.isEmpty()) return false;
    const auto allPages = canvas->pdfPageItems();

    struct RenderedPage {
        QByteArray png;
        QSizeF worldSz;
    };
    QVector<RenderedPage> rendered;
    for (int idx : pageItemIndices) {
        if (idx < 0 || idx >= allPages.size() || !allPages[idx]) continue;
        const QByteArray png = canvas->renderPdfPageItemToPng(idx, 1.75);
        if (!png.isEmpty()) {
            rendered.append({png, QSizeF(allPages[idx]->w, allPages[idx]->h)});
        }
    }
    if (rendered.isEmpty()) return false;

    int dest = targetTabIdx;
    if (dest < 0 || dest >= tabs_.size()) {
        dest = addNewTab(false);
    }

    const bool switchOnSend = prefs.value("switch_tab_on_send", true).toBool();
    if (dest == activeTabIdx_) {
        for (const auto& rp : rendered) {
            canvas->insertImageBytes(rp.png, "PDF Page");
        }
        return true;
    }

    saveActiveTabSnapshot();
    SlateTabDoc& target = tabs_[dest];
    double placeY = 80.0;
    if (!target.state.items.isEmpty()) {
        double maxBottom = -1e18;
        for (const auto& existing : target.state.items) {
            if (existing) maxBottom = std::max(maxBottom, existing->tightBounds().bottom());
        }
        if (maxBottom > -1e17) placeY = maxBottom + 28.0;
    }

    QString lastId;
    double lastY = 80.0;
    for (const auto& rp : rendered) {
        auto item = std::make_shared<BoardItem>();
        item->kind = BoardItem::Kind::Image;
        double w = rp.worldSz.width();
        double h = rp.worldSz.height();
        constexpr double kMaxW = 720.0;
        if (w > kMaxW) {
            const double sc = kMaxW / w;
            w *= sc;
            h *= sc;
        }
        item->x = -w * 0.5;
        item->y = placeY;
        item->w = w;
        item->h = h;
        item->opacity = 1.0;
        item->imageBytes = rp.png;
        item->invalidateGeometry();
        target.state.items.append(item);
        lastY = placeY;
        placeY += h + 28.0;
        lastId = item->id;
    }
    if (target.state.layoutMode == "continuous") {
        const QSizeF pgSz = pageDimensions(target.state.pageSize, target.state.pageOrientation);
        const double step = pgSz.height() + 40.0;
        const int needed = std::max(1, static_cast<int>(std::ceil((placeY + 40.0) / std::max(100.0, step))));
        target.state.pageCount = std::max(target.state.pageCount, needed);
    }
    target.dirty = true;
    target.title = deriveTabTitle(target, dest);

    if (switchOnSend) {
        switchToTab(dest);
        if (!lastId.isEmpty()) canvas->selectedIds = {lastId};
        canvas->tool = "select";
        canvas->updateToolCursor();
        syncToolButtons();
        if (lastY <= 140.0) {
            canvas->resetView();
        } else {
            canvas->offset = QPointF(canvas->idealViewCenterX(),
                                     std::min(92.0, 92.0 - lastY * canvas->zoom));
            canvas->clampPdfOnlyPanOffset();
            emit canvas->scrollChanged();
            canvas->update();
        }
        emit canvas->selectionChanged(lastId.isEmpty() ? 0 : 1);
    } else {
        rebuildDocTabBar();
    }
    return true;
}

}  // namespace slate
