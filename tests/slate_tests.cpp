#include "canvas.h"
#include "color_picker.h"
#include "models.h"
#include "settings_dialog.h"
#include "tablet_detector.h"
#include "theme.h"
#include "ui.h"

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFrame>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPdfBookmarkModel>
#include <QPdfDocument>
#include <QPdfSearchModel>
#include <QPdfWriter>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTextEdit>
#include <QToolButton>
#include <QTreeView>
#include <QXmlStreamReader>
#include <cmath>

using namespace slate;

class SlateNuclearTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(testConfigDir_.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, testConfigDir_.path());
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, testConfigDir_.path());
    }

    void testUndoPageCountAndLayout() {
        SlateCanvas canvas(darkTheme());
        canvas.resize(1000, 700);
        canvas.layoutMode = "fixed";
        canvas.pageCount = 1;

        canvas.addPage();
        canvas.addPage();
        QCOMPARE(canvas.pageCount, 3);

        canvas.removeLastPage();
        QCOMPARE(canvas.pageCount, 2);

        auto s = std::make_shared<BoardItem>();
        s->kind = BoardItem::Kind::Stroke;
        s->points = {{0, 10, 0.7}, {40, 20, 0.7}};
        canvas.pushUndo();
        canvas.items.append(s);

        canvas.undo();  // undoes stroke -> back to 2 pages, 0 items
        QCOMPARE(canvas.items.size(), 0);
        QCOMPARE(canvas.pageCount, 2);

        canvas.undo();  // undoes removeLastPage -> back to 3 pages
        QCOMPARE(canvas.pageCount, 3);

        canvas.undo();  // undoes 2nd addPage -> 2 pages
        QCOMPARE(canvas.pageCount, 2);

        canvas.undo();  // undoes 1st addPage -> 1 page
        QCOMPARE(canvas.pageCount, 1);

        canvas.redo();
        canvas.redo();
        canvas.redo();
        canvas.redo();
        QCOMPARE(canvas.pageCount, 2);
        QCOMPARE(canvas.items.size(), 1);
    }

    void testTightBoundsAndResizeNoDrift() {
        SlateCanvas canvas(darkTheme());
        canvas.resize(1000, 700);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;

        // Multiline bold Text bounds accuracy
        auto txt = std::make_shared<BoardItem>();
        txt->kind = BoardItem::Kind::Text;
        txt->x = 50.0;
        txt->y = 60.0;
        txt->fontSize = 24;
        txt->bold = true;
        txt->text = "Line One\nSecond Wider Line";
        const QRectF tr = txt->boundingRect();
        QVERIFY(tr.width() > 140.0);
        QVERIFY(tr.height() > 50.0);

        // Thick shape should NOT drift inward when repeatedly resized via handle
        auto rect = std::make_shared<BoardItem>();
        rect->kind = BoardItem::Kind::Shape;
        rect->shapeType = "rect";
        rect->x1 = 100.0; rect->y1 = 100.0;
        rect->x2 = 300.0; rect->y2 = 220.0;
        rect->width = 24.0;
        canvas.items.append(rect);
        canvas.selectedIds = {rect->id};
        canvas.tool = "select";

        // Stretch right handle +100px
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(304, 160));
        QTest::mouseMove(&canvas, QPoint(400, 160));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 160));

        QVERIFY2(std::abs(rect->x1 - 100.0) < 3.0, qPrintable(QString("x1 drifted to %1").arg(rect->x1)));
        QVERIFY2(std::abs(rect->x2 - 400.0) < 8.0, qPrintable(QString("x2 was %1").arg(rect->x2)));
        QVERIFY2(std::abs(rect->y1 - 100.0) < 3.0, qPrintable(QString("y1 drifted to %1").arg(rect->y1)));

        // Repeat horizontal right-edge drag back to 300px
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 160));
        QTest::mouseMove(&canvas, QPoint(300, 160));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 160));
        QVERIFY2(std::abs(rect->x1 - 100.0) < 3.0, qPrintable(QString("x1 drifted on shrink to %1").arg(rect->x1)));

        // 1D horizontal line still produces non-empty selectedBounds
        auto hline = std::make_shared<BoardItem>();
        hline->kind = BoardItem::Kind::Stroke;
        hline->points = {{10.0, 50.0, 0.7}, {210.0, 50.0, 0.7}};
        canvas.items.append(hline);
        canvas.selectedIds = {hline->id};
        canvas.selectAll();
        QVERIFY(canvas.selectedIds.size() == 2);
        canvas.selectedIds = {hline->id};
        // Hit right handle of 1D horizontal line indirectly via QVERIFY on tightBounds
        QCOMPARE(hline->tightBounds().left(), 10.0);
        QCOMPARE(hline->tightBounds().right(), 210.0);
    }

    void testExportSvgFullFidelity() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        BoardState st;
        st.bgColor = "#12141A";

        auto stroke = std::make_shared<BoardItem>();
        stroke->kind = BoardItem::Kind::Stroke;
        stroke->style = "dashed";
        stroke->color = "#38BDF8";
        stroke->width = 4.0;
        stroke->points = {{0, 0, 0.6}, {40, 20, 0.7}, {90, 10, 0.8}};
        st.items.append(stroke);

        auto rb = std::make_shared<BoardItem>();
        rb->kind = BoardItem::Kind::Stroke;
        rb->penType = "rainbow";
        rb->points = {{10, 80, 0.7}, {50, 90, 0.7}, {90, 80, 0.7}};
        st.items.append(rb);

        for (const QString& kind : QStringList{"rect", "ellipse", "diamond", "triangle", "line", "arrow"}) {
            auto sh = std::make_shared<BoardItem>();
            sh->kind = BoardItem::Kind::Shape;
            sh->shapeType = kind;
            sh->x1 = 100; sh->y1 = 100; sh->x2 = 220; sh->y2 = 180;
            sh->color = "#F8FAFC";
            sh->fillColor = "#3B82F6";
            sh->style = "dotted";
            st.items.append(sh);
        }

        auto note = std::make_shared<BoardItem>();
        note->kind = BoardItem::Kind::Note;
        note->x = 250; note->y = 100; note->w = 200; note->h = 160;
        note->text = "Line A\nLine B & C";
        st.items.append(note);

        auto txt = std::make_shared<BoardItem>();
        txt->kind = BoardItem::Kind::Text;
        txt->x = 250; txt->y = 300;
        txt->bold = true;
        txt->text = "Title\nSubtitle";
        st.items.append(txt);

        QImage px(16, 16, QImage::Format_ARGB32);
        px.fill(Qt::red);
        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        px.save(&buf, "PNG");

        auto img = std::make_shared<BoardItem>();
        img->kind = BoardItem::Kind::Image;
        img->x = 480; img->y = 100; img->w = 80; img->h = 80;
        img->opacity = 0.75;
        img->imageBytes = pngBytes;
        st.items.append(img);

        const QString svgPath = dir.filePath("full.svg");
        QString err;
        QVERIFY2(exportSvgFile(svgPath, st, &err), qPrintable(err));

        QFile f(svgPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString xml = QString::fromUtf8(f.readAll());

        QXmlStreamReader xr(xml);
        while (!xr.atEnd()) xr.readNext();
        QVERIFY2(!xr.hasError(), qPrintable(xr.errorString()));

        QVERIFY(xml.contains("<polygon"));
        QVERIFY(xml.contains("<polyline"));
        QVERIFY(xml.contains("stroke-dasharray="));
        QVERIFY(xml.contains("font-weight=\"bold\""));
        QVERIFY(xml.contains("<tspan"));
        QVERIFY(xml.contains("<image"));
        QVERIFY(xml.contains("data:image/png;base64,"));
        QVERIFY(xml.contains("Line B &amp; C"));
    }

    void testExportPngOffscreenBounds() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        SlateCanvas canvas(darkTheme());
        canvas.resize(400, 300);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;

        // Place bright red filled rectangle well outside the 400x300 viewport
        auto rect = std::make_shared<BoardItem>();
        rect->kind = BoardItem::Kind::Shape;
        rect->shapeType = "rect";
        rect->x1 = 1500.0; rect->y1 = 1200.0;
        rect->x2 = 1700.0; rect->y2 = 1400.0;
        rect->color = "#FF0000";
        rect->fillColor = "#FF0000";
        canvas.items.append(rect);

        auto rect2 = std::make_shared<BoardItem>();
        rect2->kind = BoardItem::Kind::Shape;
        rect2->shapeType = "rect";
        rect2->x1 = -400.0; rect2->y1 = -300.0;
        rect2->x2 = -200.0; rect2->y2 = -100.0;
        rect2->color = "#00FF00";
        rect2->fillColor = "#00FF00";
        canvas.items.append(rect2);

        const QString pngPath = dir.filePath("board.png");
        QString err;
        QVERIFY2(canvas.exportPng(pngPath, &err), qPrintable(err));

        QImage out(pngPath);
        QVERIFY(!out.isNull());
        QVERIFY2(out.width() > 1500, qPrintable(QString("PNG width unexpectedly clipped: %1").arg(out.width())));
        QVERIFY2(out.height() > 1200, qPrintable(QString("PNG height unexpectedly clipped: %1").arg(out.height())));
    }

    void testSlateFileRoundTrip() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        BoardState orig;
        orig.bgColor = "#0F172A";
        orig.bgPattern = "grid";
        orig.gridSpacing = 40;
        orig.gridOpacity = 0.35;
        orig.layoutMode = "fixed";
        orig.pageSize = "Letter";
        orig.pageOrientation = "landscape";
        orig.pageCount = 4;
        orig.showPageBorders = false;
        orig.pageOffsets = {100.0, 900.0};
        orig.sourcePdfPath = "/tmp/sample.pdf";
        orig.camX = 123.5;
        orig.camY = -45.25;
        orig.zoom = 1.45;

        auto sh = std::make_shared<BoardItem>();
        sh->kind = BoardItem::Kind::Shape;
        sh->shapeType = "diamond";
        sh->x1 = 10; sh->y1 = 20; sh->x2 = 120; sh->y2 = 140;
        sh->fillColor = "#10B981";
        orig.items.append(sh);
        orig.lockedIds.insert(sh->id);

        const QString slatePath = dir.filePath("test.slate");
        QString err;
        QVERIFY2(saveSlateFile(slatePath, orig, &err), qPrintable(err));

        BoardState loaded;
        QVERIFY2(loadSlateFile(slatePath, loaded, &err), qPrintable(err));
        QCOMPARE(loaded.layoutMode, QString("fixed"));
        QCOMPARE(loaded.pageSize, QString("Letter"));
        QCOMPARE(loaded.pageOrientation, QString("landscape"));
        QCOMPARE(loaded.pageCount, 4);
        QCOMPARE(loaded.showPageBorders, false);
        QCOMPARE(loaded.items.size(), 1);
        QCOMPARE(loaded.items[0]->fillColor, QString("#10B981"));
        QVERIFY(loaded.lockedIds.contains(sh->id));
        QCOMPARE(loaded.zoom, 1.45);
    }

    void testSelection80PercentShiftCtrlAEsc() {
        SlateCanvas canvas(darkTheme());
        canvas.resize(800, 600);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;
        canvas.tool = "select";

        auto a = std::make_shared<BoardItem>();
        a->kind = BoardItem::Kind::Shape;
        a->shapeType = "rect";
        a->x1 = 100; a->y1 = 100; a->x2 = 200; a->y2 = 200;

        auto b = std::make_shared<BoardItem>();
        b->kind = BoardItem::Kind::Shape;
        b->shapeType = "rect";
        b->x1 = 350; b->y1 = 100; b->x2 = 450; b->y2 = 200;

        auto locked = std::make_shared<BoardItem>();
        locked->kind = BoardItem::Kind::Image;
        locked->x = 0; locked->y = 0; locked->w = 500; locked->h = 500;

        canvas.items = {locked, a, b};
        canvas.lockedIds = {locked->id};

        // Marquee starting on empty space (60,80) covering ~50% of `a` -> must NOT select `a`
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(60, 80));
        QTest::mouseMove(&canvas, QPoint(150, 220));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(150, 220));
        QCOMPARE(canvas.selectedIds.size(), 0);

        // Marquee covering >=80% of `a` -> MUST select `a`
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(60, 80));
        QTest::mouseMove(&canvas, QPoint(220, 220));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(220, 220));
        QCOMPARE(canvas.selectedIds.size(), 1);
        QVERIFY(canvas.selectedIds.contains(a->id));

        // Shift+Click `b` -> adds `b`
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, QPoint(400, 150));
        QCOMPARE(canvas.selectedIds.size(), 2);

        // Duplicate & Z-order keep locked background item at index 0
        canvas.duplicateSelected();
        QCOMPARE(canvas.items.size(), 5);
        canvas.sendSelectedToBack();
        QCOMPARE(canvas.items[0]->id, locked->id);
        canvas.deleteSelected();
        QCOMPARE(canvas.items.size(), 3);

        // Shift+Click `a` selects `a`, Shift+Click `b` adds `b`, Shift+Click `a` removes `a`
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, QPoint(150, 150));
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, QPoint(400, 150));
        QCOMPARE(canvas.selectedIds.size(), 2);
        QTest::mouseClick(&canvas, Qt::LeftButton, Qt::ShiftModifier, QPoint(150, 150));
        QCOMPARE(canvas.selectedIds.size(), 1);
        QVERIFY(canvas.selectedIds.contains(b->id));

        // Esc clears selection
        canvas.cancelActiveOrSelection();
        QCOMPARE(canvas.selectedIds.size(), 0);

        // Ctrl+A selects both unlocked items, ignores locked image
        canvas.selectAll();
        QCOMPARE(canvas.selectedIds.size(), 2);
        QVERIFY(!canvas.selectedIds.contains(locked->id));
    }

    void testInlineTextAndNoteEditing() {
        SlateMainWindow win;
        win.resize(1100, 760);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        win.selectTool("text", false);
        QTest::mouseClick(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 260));
        auto* ed = win.canvas->findChild<QTextEdit*>();
        QVERIFY2(ed != nullptr, "Inline QTextEdit should open instead of QInputDialog");
        QVERIFY(win.canvas->isEditingInline());

        // Letters p, s, 1 must NOT trigger tool switches while typing inline!
        QTest::keyClicks(ed, "ps1 sample");
        QCOMPARE(win.canvas->tool, QString("text"));
        QCOMPARE(ed->toPlainText(), QString("ps1 sample"));

        QTest::keyClick(ed, Qt::Key_Return, Qt::ControlModifier);
        QTest::qWait(20);
        QVERIFY(!win.canvas->isEditingInline());
        QCOMPARE(win.canvas->items.size(), 1);
        QCOMPARE(win.canvas->items[0]->kind, BoardItem::Kind::Text);
        QCOMPARE(win.canvas->items[0]->text, QString("ps1 sample"));

        // Cancelled new text item adds nothing
        QTest::mouseClick(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 380));
        ed = win.canvas->findChild<QTextEdit*>();
        QVERIFY(ed != nullptr);
        QTest::keyClicks(ed, "discard");
        QTest::keyClick(ed, Qt::Key_Escape);
        QTest::qWait(20);
        QCOMPARE(win.canvas->items.size(), 1);

        // Sticky note inline create & commit
        win.selectTool("note", false);
        QTest::mouseClick(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(600, 300));
        ed = win.canvas->findChild<QTextEdit*>();
        QVERIFY(ed != nullptr);
        QTest::keyClicks(ed, "HW 5");
        QTest::keyClick(ed, Qt::Key_Return, Qt::ControlModifier);
        QTest::qWait(20);
        QCOMPARE(win.canvas->items.size(), 2);
        QCOMPARE(win.canvas->items[1]->kind, BoardItem::Kind::Note);
        QCOMPARE(win.canvas->items[1]->text, QString("HW 5"));
    }

    void testDrawAndHoldShapeSnapping() {
        // Straight line
        BoardItem lineStroke;
        lineStroke.kind = BoardItem::Kind::Stroke;
        for (int i = 0; i <= 20; ++i) {
            lineStroke.points.append({i * 10.0, 50.0 + (i % 2) * 1.2, 0.7});
        }
        BoardItem out;
        QVERIFY(SlateCanvas::detectSnappedShape(lineStroke, out));
        QCOMPARE(out.shapeType, QString("line"));

        // Circle
        BoardItem circleStroke;
        circleStroke.kind = BoardItem::Kind::Stroke;
        for (int i = 0; i <= 48; ++i) {
            const double a = (2.0 * M_PI * i) / 48.0;
            circleStroke.points.append({100.0 + 60.0 * std::cos(a), 100.0 + 60.0 * std::sin(a), 0.7});
        }
        QVERIFY(SlateCanvas::detectSnappedShape(circleStroke, out));
        QCOMPARE(out.shapeType, QString("ellipse"));

        // Rectangle
        BoardItem rectStroke;
        rectStroke.kind = BoardItem::Kind::Stroke;
        auto addSeg = [&](double x1, double y1, double x2, double y2) {
            for (int i = 0; i <= 10; ++i) {
                const double t = i / 10.0;
                rectStroke.points.append({x1 + (x2 - x1) * t, y1 + (y2 - y1) * t, 0.7});
            }
        };
        addSeg(0, 0, 140, 0);
        addSeg(140, 0, 140, 90);
        addSeg(140, 90, 0, 90);
        addSeg(0, 90, 0, 0);
        QVERIFY(SlateCanvas::detectSnappedShape(rectStroke, out));
        QCOMPARE(out.shapeType, QString("rect"));
    }

    void testPartialAndTotalEraser() {
        SlateCanvas canvas(darkTheme());
        canvas.resize(600, 400);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;

        // Draw a real red horizontal stroke via mouse press/move/release (tests writing end-to-end)
        canvas.tool = "pen";
        canvas.strokeColor = "#FF0000";
        canvas.strokeWidth = 10.0;
        canvas.shapeSnap = false;
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
        for (int x = 120; x <= 400; x += 20) {
            QTest::mouseMove(&canvas, QPoint(x, 200));
        }
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 200));
        QCOMPARE(canvas.items.size(), 1);
        // Zero-lag check: last point lands exactly where released
        QCOMPARE(canvas.items[0]->points.last().x, 400.0);
        QCOMPARE(canvas.items[0]->points.last().y, 200.0);

        auto pixelIsRed = [&canvas](int x, int y) {
            const QImage snap = canvas.grab().toImage();
            const QColor c = snap.pixelColor(x, y);
            return c.red() > 180 && c.green() < 80 && c.blue() < 80;
        };
        QVERIFY2(pixelIsRed(120, 200), "Left endpoint should be inked red");
        QVERIFY2(pixelIsRed(250, 200), "Middle should be inked red");
        QVERIFY2(pixelIsRed(380, 200), "Right endpoint should be inked red");

        // Partial eraser: cut middle and verify RENDERED PIXELS cleared in gap while endpoints remain!
        canvas.tool = "eraser";
        canvas.eraserMode = "partial";
        canvas.eraserRadius = 25.0;
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(250, 200));
        QTest::mouseMove(&canvas, QPoint(255, 200));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(255, 200));
        QCOMPARE(canvas.items.size(), 2);
        QVERIFY2(!pixelIsRed(250, 200), "Partial-erased gap pixels must actually be cleared!");
        QVERIFY2(pixelIsRed(120, 200), "Left stroke piece must stay visible");
        QVERIFY2(pixelIsRed(380, 200), "Right stroke piece must stay visible");

        // Undo restores original un-cut stroke pixels (wait for fade trail to finish clearing)
        canvas.undo();
        QCOMPARE(canvas.items.size(), 1);
        QTest::qWait(270);
        QVERIFY2(pixelIsRed(250, 200), "Undo must restore erased ink pixels");

        // Fast sweep across a thin vertical stroke without landing directly on it -> interpolation erases it cleanly
        canvas.eraserMode = "whole";
        canvas.eraserFadePreview = true;
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(250, 120));
        QTest::mouseMove(&canvas, QPoint(250, 280));
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(250, 280));
        QCOMPARE(canvas.items.size(), 0);
        QTest::qWait(270);
        QVERIFY2(!pixelIsRed(120, 200), "Whole eraser must clear entire stroke");
        QVERIFY2(!pixelIsRed(250, 200), "Whole eraser must clear middle");
        QVERIFY2(!pixelIsRed(380, 200), "Whole eraser must clear right endpoint");
    }

    void testPdfImportAndVectorOverlayExport() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString srcPdf = dir.filePath("src.pdf");

        {
            QPdfWriter w(srcPdf);
            w.setResolution(150);
            w.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&w);
            p.setFont(QFont("Sans", 18));
            p.drawText(QRect(100, 100, 800, 200), "Page 1 Algebra Problem");
            w.newPage();
            p.drawText(QRect(100, 100, 800, 200), "Page 2 Geometry Problem");
            p.end();
        }
        QVERIFY(QFileInfo::exists(srcPdf));

        SlateCanvas canvas(darkTheme());
        canvas.resize(1100, 800);
        QString err;
        QVERIFY2(canvas.importPdfNative(srcPdf, &err), qPrintable(err));
        QCOMPARE(canvas.pageOffsets.size(), 2);
        QVERIFY(canvas.hasPdf());

        // Doodle on page 1 + off-page margin doodle
        auto sPage1 = std::make_shared<BoardItem>();
        sPage1->kind = BoardItem::Kind::Stroke;
        sPage1->color = "#F43F5E";
        sPage1->points = {{-100, 150, 0.8}, {100, 220, 0.8}};
        auto sOffPage = std::make_shared<BoardItem>();
        sOffPage->kind = BoardItem::Kind::Stroke;
        sOffPage->points = {{-3000, 150, 0.8}, {-2800, 220, 0.8}};
        canvas.items.append(sPage1);
        canvas.items.append(sOffPage);

        const QString outPdf = dir.filePath("annotated.pdf");
        QVERIFY2(canvas.exportPdf(outPdf, &err), qPrintable(err));
        QPdfDocument check;
        QCOMPARE(check.load(outPdf), QPdfDocument::Error::None);
        QCOMPARE(check.pageCount(), 2);
    }

    void testMainWindowUiDrawerHudAndSettings() {
        SlateMainWindow win;
        win.resize(1200, 760);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        // Window icon loaded from embedded resource
        QVERIFY(!win.windowIcon().isNull());
        QVERIFY(!QIcon(":/icons/slate-whiteboard.svg").isNull());

        // Drawer opens for rect and creates Fill controls
        win.selectTool("rect", false);
        win.openDrawer();
        QTest::qWait(180);
        QToolButton* fillRed = nullptr;
        for (auto* b : win.findChildren<QToolButton*>()) {
            if (b->toolTip() == "Custom Fill Color") { fillRed = b; break; }
        }
        QVERIFY2(fillRed != nullptr, "Shape drawer must show Fill Color controls");

        // Drawer opens for note & text, closes for pan
        win.selectTool("note", false);
        QTest::qWait(30);
        win.selectTool("text", false);
        QTest::qWait(30);
        bool hasBoldBtn = false;
        for (auto* b : win.findChildren<QToolButton*>()) {
            if (b->text() == "B" && b->toolTip() == "Bold text") { hasBoldBtn = true; break; }
        }
        QVERIFY2(hasBoldBtn, "Text drawer must expose Bold toggle");

        // Number key 1..8 selects color without crash
        win.selectTool("pen", false);
        const QString before = win.canvas->strokeColor;
        QTest::keyClick(&win, Qt::Key_2);
        QTest::qWait(10);
        QVERIFY(win.canvas->strokeColor != before || !win.canvas->strokeColor.isEmpty());

        // Page HUD reflects fixed mode pages cleanly
        win.canvas->layoutMode = "fixed";
        win.canvas->pageCount = 1;
        win.canvas->addPage();
        QTest::qWait(20);
        bool foundHud = false;
        for (auto* lbl : win.findChildren<QLabel*>()) {
            if (lbl->isVisible() && lbl->text() == "1 / 2") { foundHud = true; break; }
        }
        QVERIFY2(foundHud, "Page HUD label should show 1 / 2 in fixed paged mode");

        // Theme toggle dark <-> light works cleanly
        win.toggleTheme();
        QTest::qWait(20);
        win.toggleTheme();
        QTest::qWait(20);

        // Document & Background popover hides Grid Spacing & Grid Opacity when Pattern is Plain ("none")
        auto popoverHasText = [&win](const QString& needle) {
            for (auto* lbl : win.findChildren<QLabel*>()) {
                if (lbl->isVisible() && lbl->text().contains(needle)) return true;
            }
            return false;
        };
        win.canvas->bgPattern = "dots";
        win.toggleBgPopover();
        QTest::qWait(20);
        QVERIFY(popoverHasText("Paper / Canvas Color"));
        QVERIFY(popoverHasText("Grid Spacing:"));
        QVERIFY(popoverHasText("Grid Opacity:"));

        win.canvas->bgPattern = "none";
        win.toggleBgPopover();
        win.toggleBgPopover();
        QTest::qWait(20);
        QVERIFY(popoverHasText("Paper / Canvas Color"));
        QVERIFY(!popoverHasText("Grid Spacing:"));
        QVERIFY(!popoverHasText("Grid Opacity:"));
        win.toggleBgPopover();
        win.canvas->bgPattern = "dots";

        // Settings dialog instantiates & renders cleanly
        SlateSettingsDialog dlg(win.prefs, win.theme, &win);
        dlg.show();
        QTest::qWait(30);
        dlg.accept();
    }

    void testCachedSplineBoundsAndSpatialStress() {
        auto st = std::make_shared<BoardItem>();
        st->kind = BoardItem::Kind::Stroke;
        st->penType = "pen";
        st->style = "solid";
        st->width = 6.0;
        for (int i = 0; i < 20; ++i) {
            st->points.append({i * 12.0, std::sin(i * 0.4) * 18.0, 0.25 + (i % 7) * 0.1});
        }
        const QPainterPath& sp1 = st->ensureSplinePath(true);
        QVERIFY(!sp1.isEmpty());
        const QRectF b1 = st->boundingRect();
        QVERIFY(!st->boundsDirty);
        QCOMPARE(st->ensureSplinePath(true).elementCount(), sp1.elementCount());

        st->translate(120.0, 80.0);
        QVERIFY(st->boundsDirty);
        const QRectF b2 = st->boundingRect();
        QVERIFY(std::abs((b2.left() - b1.left()) - 120.0) < 0.01);
        QVERIFY(std::abs((b2.top() - b1.top()) - 80.0) < 0.01);
        QVERIFY(!st->ensureSplinePath(true).isEmpty());

        // Stress test: 2,500 scattered strokes rendered across small viewport via spatial grid
        SlateCanvas canvas(darkTheme());
        canvas.resize(900, 600);
        for (int k = 0; k < 2500; ++k) {
            auto s = std::make_shared<BoardItem>();
            s->kind = BoardItem::Kind::Stroke;
            s->width = 3.0;
            const double bx = (k % 50) * 600.0;
            const double by = (k / 50) * 600.0;
            s->points = {{bx, by, 0.5}, {bx + 50, by + 35, 0.9}, {bx + 110, by + 10, 0.6}};
            canvas.items.append(s);
        }
        QElapsedTimer timer;
        timer.start();
        const QPixmap pm = canvas.grab();
        const qint64 ms = timer.elapsed();
        QVERIFY(!pm.isNull());
        QVERIFY2(ms < 1500, qPrintable(QString("Spatial grid paint took %1 ms").arg(ms)));
    }

    void testSlateV4ZipContainerAndLegacyCompat() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // Create a real PDF payload
        const QString rawPdf = dir.filePath("embedded.pdf");
        {
            QPdfWriter w(rawPdf);
            w.setResolution(150);
            w.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&w);
            p.drawText(QRect(100, 100, 500, 100), "Standalone Embedded V4 PDF");
            w.newPage();
            p.drawText(QRect(100, 100, 500, 100), "Page 2");
            p.end();
        }
        QFile pf(rawPdf);
        QVERIFY(pf.open(QIODevice::ReadOnly));
        const QByteArray pdfBytes = pf.readAll();
        pf.close();

        // PNG image item
        QImage px(20, 20, QImage::Format_ARGB32);
        px.fill(Qt::blue);
        QByteArray imgBytes;
        QBuffer ibuf(&imgBytes);
        ibuf.open(QIODevice::WriteOnly);
        px.save(&ibuf, "PNG");

        BoardState st;
        st.pdfBytes = pdfBytes;
        st.sourcePdfPath = rawPdf;
        st.pageOffsets = {400.0, 1700.0};

        auto page0 = std::make_shared<BoardItem>();
        page0->kind = BoardItem::Kind::Image;
        page0->x = -460; page0->y = 0; page0->w = 920; page0->h = 1300;
        page0->pdfPageIndex = 0;
        st.lockedIds.insert(page0->id);
        st.items.append(page0);

        auto sticker = std::make_shared<BoardItem>();
        sticker->kind = BoardItem::Kind::Image;
        sticker->x = 50; sticker->y = 50; sticker->w = 120; sticker->h = 120;
        sticker->imageBytes = imgBytes;
        st.items.append(sticker);

        const QString v4Path = dir.filePath("board_v4.slate");
        QString err;
        QVERIFY2(saveSlateFile(v4Path, st, &err), qPrintable(err));

        // Verify PKZIP magic + unzip test if available
        QFile checkMagic(v4Path);
        QVERIFY(checkMagic.open(QIODevice::ReadOnly));
        const QByteArray head = checkMagic.read(4);
        QCOMPARE(static_cast<uchar>(head[0]), static_cast<uchar>(0x50));
        QCOMPARE(static_cast<uchar>(head[1]), static_cast<uchar>(0x4B));

        const QString unzipBin = QStandardPaths::findExecutable("unzip");
        if (!unzipBin.isEmpty()) {
            QProcess uz;
            uz.start(unzipBin, {"-t", v4Path});
            QVERIFY(uz.waitForFinished(10000));
            QCOMPARE(uz.exitCode(), 0);
        }

        // Delete original source PDF and verify loaded .slate v4 still has crisp embedded PDF + image
        QVERIFY(QFile::remove(rawPdf));
        BoardState loaded;
        QVERIFY2(loadSlateFile(v4Path, loaded, &err), qPrintable(err));
        QCOMPARE(loaded.pdfBytes, pdfBytes);
        QCOMPARE(loaded.items.size(), 2);
        QCOMPARE(loaded.items[0]->pdfPageIndex, 0);
        QCOMPARE(loaded.items[1]->imageBytes, imgBytes);

        // Verify .slate v4 works inside SlateCanvas after external PDF deleted: live render + overlay PDF export!
        SlateCanvas c2(darkTheme());
        c2.resize(1000, 700);
        c2.restoreState(loaded);
        QVERIFY(c2.hasLivePdfDoc());
        c2.zoom = 2.8;
        QVERIFY(!c2.grab().isNull());

        auto page1 = std::make_shared<BoardItem>();
        page1->kind = BoardItem::Kind::Image;
        page1->x = -460; page1->y = 1320; page1->w = 920; page1->h = 1300;
        page1->pdfPageIndex = 1;
        c2.items.insert(1, page1);
        c2.lockedIds.insert(page1->id);

        const QString outOverlay = dir.filePath("overlay_from_v4.pdf");
        QVERIFY2(c2.exportPdf(outOverlay, &err), qPrintable(err));
        QPdfDocument outDoc;
        QCOMPARE(outDoc.load(outOverlay), QPdfDocument::Error::None);
        QCOMPARE(outDoc.pageCount(), 2);

        // Verify legacy v1 plain JSON backward compatibility
        QJsonObject legacy;
        legacy["bg_color"] = "#1E293B";
        legacy["page_count"] = 2;
        const QString v1Path = dir.filePath("legacy_v1.slate");
        QFile lf(v1Path);
        QVERIFY(lf.open(QIODevice::WriteOnly));
        lf.write(QJsonDocument(legacy).toJson());
        lf.close();
        BoardState legacyLoaded;
        QVERIFY(loadSlateFile(v1Path, legacyLoaded, &err));
        QCOMPARE(legacyLoaded.bgColor, QString("#1E293B"));
        QCOMPARE(legacyLoaded.pageCount, 2);
    }

    void testAsyncPdfImport() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath("async.pdf");
        {
            QPdfWriter w(pdfPath);
            w.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&w);
            p.drawText(QRect(100, 100, 400, 100), "Async Page 1");
            w.newPage();
            p.drawText(QRect(100, 100, 400, 100), "Async Page 2");
            w.newPage();
            p.drawText(QRect(100, 100, 400, 100), "Async Page 3");
            p.end();
        }

        SlateCanvas canvas(darkTheme());
        canvas.resize(1000, 700);
        QSignalSpy startSpy(&canvas, &SlateCanvas::asyncTaskStarted);
        QSignalSpy doneSpy(&canvas, &SlateCanvas::asyncTaskFinished);

        canvas.importPdfAsync(pdfPath);
        QCOMPARE(startSpy.count(), 1);
        QVERIFY(doneSpy.wait(10000));
        QCOMPARE(doneSpy.count(), 1);
        QCOMPARE(doneSpy.at(0).at(0).toBool(), true);
        QCOMPARE(canvas.pageOffsets.size(), 3);
        QVERIFY(canvas.hasLivePdfDoc());
    }

    void testPdfPageManagement() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString srcPdf = dir.filePath("pages3.pdf");
        {
            QPdfWriter w(srcPdf);
            w.setResolution(150);
            w.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&w);
            p.setFont(QFont("Sans", 22));
            p.drawText(QRect(100, 100, 600, 200), "Origin Page 0");
            w.newPage();
            p.drawText(QRect(100, 100, 600, 200), "Origin Page 1");
            w.newPage();
            p.drawText(QRect(100, 100, 600, 200), "Origin Page 2");
            p.end();
        }

        SlateMainWindow win;
        win.resize(1100, 760);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        QString err;
        QVERIFY2(win.canvas->importPdfNative(srcPdf, &err), qPrintable(err));
        QCOMPARE(win.canvas->pdfPageItems().size(), 3);

        // Annotate Page 0 and Page 1
        const auto initPages = win.canvas->pdfPageItems();
        auto stroke0 = std::make_shared<BoardItem>();
        stroke0->kind = BoardItem::Kind::Stroke;
        stroke0->color = "#F43F5E";
        stroke0->points = {{0.0, initPages[0]->y + 120.0, 0.7}, {80.0, initPages[0]->y + 150.0, 0.7}};

        auto stroke1 = std::make_shared<BoardItem>();
        stroke1->kind = BoardItem::Kind::Stroke;
        stroke1->color = "#38BDF8";
        stroke1->points = {{0.0, initPages[1]->y + 140.0, 0.7}, {80.0, initPages[1]->y + 170.0, 0.7}};

        win.canvas->items.append(stroke0);
        win.canvas->items.append(stroke1);

        // Open Document & Background popover and verify PDF layout + page management buttons exist
        win.toggleBgPopover();
        QTest::qWait(30);
        bool hasBlankBtn = false, hasUpBtn = false, hasDnBtn = false, hasDelBtn = false;
        bool hasInfBtn = false, hasPdfOnlyBtn = false, hasContBtn = false, hasFixedBtn = false;
        for (auto* b : win.findChildren<QPushButton*>()) {
            if (b->text() == "+ Blank") hasBlankBtn = true;
            if (b->text() == "↑") hasUpBtn = true;
            if (b->text() == "↓") hasDnBtn = true;
            if (b->text() == "Del Page") hasDelBtn = true;
            if (b->text() == "Infinite") hasInfBtn = true;
            if (b->text() == "PDF Only") hasPdfOnlyBtn = true;
            if (b->text() == "Continuous") hasContBtn = true;
            if (b->text() == "Fixed") hasFixedBtn = true;
        }
        QVERIFY(hasBlankBtn && hasUpBtn && hasDnBtn && hasDelBtn);
        QVERIFY(hasInfBtn && hasPdfOnlyBtn && !hasContBtn && !hasFixedBtn);

        // PDF Only mode blocks strokes outside PDF page bounds AND hides Paper/Pattern/Grid controls
        win.canvas->layoutMode = "pdf_only";
        win.toggleBgPopover();
        win.toggleBgPopover();
        QTest::qWait(20);
        bool hasPaper = false, hasPat = false, hasGridSp = false;
        for (auto* lbl : win.findChildren<QLabel*>()) {
            if (!lbl->isVisible()) continue;
            if (lbl->text() == "Paper / Canvas Color") hasPaper = true;
            if (lbl->text() == "Pattern") hasPat = true;
            if (lbl->text().startsWith("Grid Spacing:")) hasGridSp = true;
        }
        QVERIFY(!hasPaper && !hasPat && !hasGridSp);

        win.canvas->tool = "pen";
        const int beforeCount = win.canvas->items.size();
        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QTest::mouseMove(win.canvas, QPoint(20, 20));
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(20, 20));
        QCOMPARE(win.canvas->items.size(), beforeCount);
        win.canvas->layoutMode = "infinite";

        // 1) Insert blank page after Page 0 -> [0, -1, 1, 2]
        win.canvas->insertBlankPdfPageAfter(0);
        auto pages = win.canvas->pdfPageItems();
        QCOMPARE(pages.size(), 4);
        QCOMPARE(pages[0]->pdfPageIndex, 0);
        QCOMPARE(pages[1]->pdfPageIndex, -1);
        QCOMPARE(pages[2]->pdfPageIndex, 1);
        QCOMPARE(pages[3]->pdfPageIndex, 2);
        // stroke1 must have shifted down into pages[2]
        QVERIFY(stroke1->tightBounds().center().y() >= pages[2]->y &&
                stroke1->tightBounds().center().y() <= pages[2]->y + pages[2]->h);

        // 2) Move blank page down (1 -> 2) -> [0, 1, -1, 2]
        QVERIFY(win.canvas->movePdfPage(1, 1));
        pages = win.canvas->pdfPageItems();
        QCOMPARE(pages[1]->pdfPageIndex, 1);
        QCOMPARE(pages[2]->pdfPageIndex, -1);
        // stroke1 moved back up with Page 1!
        QVERIFY(stroke1->tightBounds().center().y() >= pages[1]->y &&
                stroke1->tightBounds().center().y() <= pages[1]->y + pages[1]->h);

        // 3) Delete Page 0 -> [1, -1, 2] and stroke0 removed
        QVERIFY(win.canvas->deletePdfPage(0));
        pages = win.canvas->pdfPageItems();
        QCOMPARE(pages.size(), 3);
        QCOMPARE(pages[0]->pdfPageIndex, 1);
        QCOMPARE(pages[1]->pdfPageIndex, -1);
        QCOMPARE(pages[2]->pdfPageIndex, 2);
        QVERIFY(!win.canvas->items.contains(stroke0));
        QVERIFY(stroke1->tightBounds().center().y() >= pages[0]->y &&
                stroke1->tightBounds().center().y() <= pages[0]->y + pages[0]->h);

        // 4) Undo restores Page 0 + stroke0, then undo move, then undo insert
        win.canvas->undo();
        QCOMPARE(win.canvas->pdfPageItems().size(), 4);
        QCOMPARE(win.canvas->pdfPageItems()[0]->pdfPageIndex, 0);
        win.canvas->undo();
        QCOMPARE(win.canvas->pdfPageItems()[1]->pdfPageIndex, -1);
        win.canvas->undo();
        QCOMPARE(win.canvas->pdfPageItems().size(), 3);

        // Redo all 3 operations -> [1, -1, 2]
        win.canvas->redo();
        win.canvas->redo();
        win.canvas->redo();
        pages = win.canvas->pdfPageItems();
        QCOMPARE(pages.size(), 3);
        QCOMPARE(pages[0]->pdfPageIndex, 1);
        QCOMPARE(pages[1]->pdfPageIndex, -1);
        QCOMPARE(pages[2]->pdfPageIndex, 2);

        // 5) Save .slate v4, reload in fresh canvas, export vector overlay PDF (3 pages!)
        const QString slatePath = dir.filePath("managed.slate");
        QVERIFY2(saveSlateFile(slatePath, win.canvas->snapshotState(), &err), qPrintable(err));
        QVERIFY(QFile::remove(srcPdf));

        BoardState reloaded;
        QVERIFY2(loadSlateFile(slatePath, reloaded, &err), qPrintable(err));
        SlateCanvas c2(darkTheme());
        c2.resize(1000, 700);
        c2.restoreState(reloaded);
        const auto p2 = c2.pdfPageItems();
        QCOMPARE(p2.size(), 3);
        QCOMPARE(p2[0]->pdfPageIndex, 1);
        QCOMPARE(p2[1]->pdfPageIndex, -1);
        QCOMPARE(p2[2]->pdfPageIndex, 2);

        const QString outPdf = dir.filePath("managed_export.pdf");
        QVERIFY2(c2.exportPdf(outPdf, &err), qPrintable(err));
        QPdfDocument outDoc;
        QCOMPARE(outDoc.load(outPdf), QPdfDocument::Error::None);
        QCOMPARE(outDoc.pageCount(), 3);

        // Guard: deleting last remaining page is rejected
        QVERIFY(c2.deletePdfPage(0));
        QVERIFY(c2.deletePdfPage(0));
        QCOMPARE(c2.pdfPageItems().size(), 1);
        QVERIFY(!c2.deletePdfPage(0));

        // Scrollbar drag updates Page HUD label AND enables ↑ button to move page up!
        win.canvas->jumpToPage(0);
        QTest::qWait(15);
        auto* sb = win.findChild<QScrollBar*>();
        QVERIFY(sb != nullptr);
        sb->setValue(950);
        QTest::qWait(30);
        QVERIFY2(win.canvas->currentPageIdx == 2,
                 qPrintable(QString("Expected page 2 after scrollbar drag, got %1").arg(win.canvas->currentPageIdx)));
        bool hudUpdated = false;
        for (auto* lbl : win.findChildren<QLabel*>()) {
            if (lbl->isVisible() && lbl->text() == "3 / 3") { hudUpdated = true; break; }
        }
        QVERIFY2(hudUpdated, "Page HUD label must follow right scrollbar to 3 / 3");

        // Open Document & Background popover, click ↑, and verify Page 2 moves up to index 1 and viewport translates!
        win.toggleBgPopover();
        QTest::qWait(30);
        QPushButton* upAction = nullptr;
        for (auto* b : win.findChildren<QPushButton*>()) {
            if (b->text() == "↑" && b->isVisible()) { upAction = b; break; }
        }
        QVERIFY(upAction != nullptr);
        QVERIFY(upAction->isEnabled());
        const double yBefore = win.canvas->offset.y();
        upAction->click();
        QTest::qWait(20);
        QCOMPARE(win.canvas->currentPageIdx, 1);
        QCOMPARE(win.canvas->pdfPageItems()[1]->pdfPageIndex, 2);
        QVERIFY(win.canvas->offset.y() != yBefore);
    }

    void testTabletDetectionAndSettingsUi() {
        // 1. Parse real libwacom XP-Pen Deco 01 V3 format (8 tablet buttons, 2 pen buttons)
        const QString tabletTxt =
            "[Device]\n"
            "Name=XP-Pen Deco 01 V3\n"
            "DeviceMatch=usb|28bd|0947\n"
            "Styli=@generic-no-eraser\n"
            "[Buttons]\n"
            "Left=A;B;C;D;E;F;G;H\n"
            "EvdevCodes=BTN_0;BTN_1;BTN_2;BTN_3;BTN_4;BTN_5;BTN_6;BTN_7\n";
        const QString stylusDb =
            "[0x0:0xffffd]\n"
            "Group=generic-no-eraser\n"
            "Buttons=2\n";
        TabletDeviceInfo parsed;
        QVERIFY(parseLibwacomTabletText(tabletTxt, "usb", "28bd", "0947", stylusDb, parsed));
        QCOMPARE(parsed.name, QString("XP-Pen Deco 01 V3"));
        QCOMPARE(parsed.tabletButtonCount, 8);
        QCOMPARE(parsed.penButtonCount, 2);

        // 2. Synthetic sysfs tree detection (4 pad buttons, 2 stylus buttons)
        QTemporaryDir sysRoot;
        QVERIFY(sysRoot.isValid());
        const QString penDev = sysRoot.filePath("event99/device");
        QVERIFY(QDir().mkpath(penDev + "/id"));
        QVERIFY(QDir().mkpath(penDev + "/capabilities"));
        auto writeSys = [](const QString& p, const QString& val) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(val.toUtf8());
        };
        writeSys(penDev + "/name", "Mock Tablet Pen");
        writeSys(penDev + "/id/vendor", "1234\n");
        writeSys(penDev + "/id/product", "5678\n");
        writeSys(penDev + "/id/bustype", "0003\n");
        writeSys(penDev + "/capabilities/key", "1801 f 0 0 0 0\n");

        const TabletDeviceInfo sysDetected = detectGraphicsTablet(sysRoot.path(), "/nonexistent-libwacom");
        QVERIFY(sysDetected.connected);
        QCOMPARE(sysDetected.name, QString("Mock Tablet"));
        QCOMPARE(sysDetected.penButtonCount, 2);
        QCOMPARE(sysDetected.tabletButtonCount, 4);

        // 2b. Empty/unplugged sysfs root MUST report disconnected (ignore Wayland virtual stylus)
        QTemporaryDir unpluggedSysRoot;
        QVERIFY(unpluggedSysRoot.isValid());
        const TabletDeviceInfo unpluggedInfo = detectGraphicsTablet(unpluggedSysRoot.path(), "/nonexistent-libwacom");
        QVERIFY(!unpluggedInfo.connected);
        QCOMPARE(unpluggedInfo.penButtonCount, 0);
        QCOMPARE(unpluggedInfo.tabletButtonCount, 0);

        // 3. Settings UI when NO tablet is connected -> controls box is GRAYED OUT (disabled)
        SlateMainWindow win;
        {
            TabletDeviceInfo disconnected;
            disconnected.connected = false;
            SlateSettingsDialog dlg(win.prefs, win.theme, disconnected, &win);
            auto* ctrlBox = dlg.findChild<QWidget*>("tabletControlsBox");
            auto* titleLbl = dlg.findChild<QLabel*>("tabletTitleLabel");
            QVERIFY(ctrlBox != nullptr && titleLbl != nullptr);
            QVERIFY2(!ctrlBox->isEnabled(), "Tablet controls must be grayed out when no tablet is connected");
            QVERIFY(titleLbl->text().contains("No graphics tablet"));
        }

        // 4. Settings UI when tablet IS connected (8 tablet btns, 2 pen btns) -> active, toggles driver passthrough, saves mappings
        {
            TabletDeviceInfo connected;
            connected.connected = true;
            connected.name = "XP-Pen Deco 01 V3";
            connected.tabletButtonCount = 8;
            connected.penButtonCount = 2;

            SlateSettingsDialog dlg(win.prefs, win.theme, connected, &win);
            auto* ctrlBox = dlg.findChild<QWidget*>("tabletControlsBox");
            auto* mapBox = dlg.findChild<QWidget*>("tabletMappingBox");
            auto* overrideChk = dlg.findChild<QCheckBox*>("tabletOverrideCheck");
            auto* countsLbl = dlg.findChild<QLabel*>("tabletCountsLabel");
            QVERIFY(ctrlBox && mapBox && overrideChk && countsLbl);
            QVERIFY(ctrlBox->isEnabled());
            QVERIFY(countsLbl->text().contains("8 tablet buttons"));
            QVERIFY(countsLbl->text().contains("2 pen buttons"));

            // Verify exact button combo counts (2 pen + 8 tablet)
            QVERIFY(dlg.findChild<QComboBox*>("penBtnCombo_0") != nullptr);
            QVERIFY(dlg.findChild<QComboBox*>("penBtnCombo_1") != nullptr);
            QVERIFY(dlg.findChild<QComboBox*>("penBtnCombo_2") == nullptr);
            for (int i = 0; i < 8; ++i) {
                QVERIFY(dlg.findChild<QComboBox*>(QString("tabletBtnCombo_%1").arg(i)) != nullptr);
            }
            QVERIFY(dlg.findChild<QComboBox*>("tabletBtnCombo_8") == nullptr);

            // Turning app control OFF grays out mapping dropdowns (leaves to driver)
            overrideChk->setChecked(false);
            QVERIFY(!mapBox->isEnabled());
            overrideChk->setChecked(true);
            QVERIFY(mapBox->isEnabled());

            // Refresh button must never crash even when clicked repeatedly
            auto* refreshBtn = dlg.findChild<QPushButton*>("tabletRefreshBtn");
            QVERIFY(refreshBtn != nullptr);
            refreshBtn->click();
            refreshBtn->click();

            // Customize Pen Button 1 -> highlighter (Toggle mode), Tablet Button 1 -> toggle_zen (mode hidden)
            auto* pb0 = dlg.findChild<QComboBox*>("penBtnCombo_0");
            auto* pm0 = dlg.findChild<QComboBox*>("penBtnMode_0");
            auto* pa0 = dlg.findChild<QComboBox*>("penBtnAct_0");
            auto* pm1 = dlg.findChild<QComboBox*>("penBtnMode_1");
            auto* pa1 = dlg.findChild<QComboBox*>("penBtnAct_1");
            auto* tb0 = dlg.findChild<QComboBox*>("tabletBtnCombo_0");
            auto* tm0 = dlg.findChild<QComboBox*>("tabletBtnMode_0");
            QVERIFY(pb0 && pm0 && pa0 && pm1 && pa1 && tb0 && tm0);

            pb0->setCurrentIndex(pb0->findData("highlighter"));
            QVERIFY(!pm0->isHidden());
            QVERIFY(!pa0->isHidden());
            pm0->setCurrentIndex(pm0->findData("toggle"));
            pa0->setCurrentIndex(pa0->findData("hover"));

            auto* pb1 = dlg.findChild<QComboBox*>("penBtnCombo_1");
            QVERIFY(pb1 != nullptr);
            pb1->setCurrentIndex(pb1->findData("undo"));
            QVERIFY(pm1->isHidden());
            QVERIFY(pa1->isHidden());

            tb0->setCurrentIndex(tb0->findData("eraser"));
            QVERIFY(!tm0->isHidden());
            tb0->setCurrentIndex(tb0->findData("toggle_zen"));
            QVERIFY(tm0->isHidden());

            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            const QVariantMap res = dlg.resultPrefs();
            QCOMPARE(res.value("tablet_override_enabled").toBool(), true);
            QCOMPARE(res.value("pen_btn_actions").toStringList().value(0), QString("highlighter"));
            QCOMPARE(res.value("pen_btn_modes").toStringList().value(0), QString("toggle"));
            QCOMPARE(res.value("pen_btn_activations").toStringList().value(0), QString("hover"));
            QCOMPARE(res.value("tablet_btn_actions").toStringList().value(0), QString("toggle_zen"));
        }

        // 5. Runtime canvas tablet button remapping (hold & toggle, QTabletEvent & stylus QMouseEvent) vs driver passthrough
        SlateCanvas canvas(darkTheme());
        canvas.resize(800, 600);
        canvas.tabletOverrideEnabled = true;
        canvas.penBtnActions = {"eraser", "pan"};
        canvas.penBtnModes = {"hold", "hold"};

        // Add a stroke at (200, 200) to verify hover + barrel button NEVER erases without nib contact!
        auto testStroke = std::make_shared<BoardItem>();
        testStroke->id = "hover_guard_stroke";
        testStroke->kind = BoardItem::Kind::Stroke;
        testStroke->color = "#FFFFFF";
        testStroke->width = 4.0;
        testStroke->points = {{190, 200, 0.5}, {210, 200, 0.5}};
        testStroke->invalidateGeometry();
        canvas.items.append(testStroke);
        const QPointF sp(200, 200);
        const QPointF wp = canvas.screenToWorld(sp);
        testStroke->points = {{wp.x() - 10, wp.y(), 0.5}, {wp.x() + 10, wp.y(), 0.5}};
        testStroke->invalidateGeometry();

        QSignalSpy tempSpy(&canvas, &SlateCanvas::temporaryToolChanged);
        QSignalSpy actSpy(&canvas, &SlateCanvas::tabletActionTriggered);

        QPointingDevice stylusDev("TestStylus", 1, QInputDevice::DeviceType::Stylus,
                                  QPointingDevice::PointerType::Pen,
                                  QInputDevice::Capability::Position | QInputDevice::Capability::Pressure,
                                  1, 3);
        QPointingDevice eraserDev("TestStylusEraser", 2, QInputDevice::DeviceType::Stylus,
                                  QPointingDevice::PointerType::Eraser,
                                  QInputDevice::Capability::Position | QInputDevice::Capability::Pressure,
                                  1, 3);

        auto sendTab = [&](QEvent::Type type, Qt::MouseButtons btns, double pressure = 0.5,
                           QPointingDevice* dev = nullptr, QPointF pos = QPointF(200, 200)) {
            QTabletEvent ev(type, dev ? dev : &stylusDev, pos, pos,
                            pressure, 0, 0, 0.0, 0.0, 0.0, Qt::NoModifier, Qt::NoButton, btns);
            QCoreApplication::sendEvent(&canvas, &ev);
        };

        auto sendStylusMouse = [&](QEvent::Type type, Qt::MouseButton btn, Qt::MouseButtons btns,
                                   QPointF pos = QPointF(200, 200)) {
            QMouseEvent ev(type, pos, pos, btn, btns, Qt::NoModifier, &stylusDev);
            QCoreApplication::sendEvent(&canvas, &ev);
        };

        // Hovering with Pen Button 1 (MiddleButton, eraser hold) via QEvent::TabletPress with pressure==0.0 MUST NOT erase!
        sendTab(QEvent::TabletPress, Qt::MiddleButton, 0.0, &stylusDev, QPointF(200, 200));
        QCOMPARE(tempSpy.last().at(0).toString(), QString("eraser"));
        sendTab(QEvent::TabletMove, Qt::MiddleButton, 0.0, &stylusDev, QPointF(205, 200));
        QCOMPARE(canvas.items.size(), 1);  // Still intact while hovering!
        sendTab(QEvent::TabletRelease, Qt::NoButton, 0.0, &stylusDev, QPointF(205, 200));
        QCOMPARE(tempSpy.last().at(0).toString(), QString());

        // Hovering with Pen Button 1 (MiddleButton, eraser hold) via stylus QMouseEvent MUST NOT erase!
        sendStylusMouse(QEvent::MouseButtonPress, Qt::MiddleButton, Qt::MiddleButton);
        QCOMPARE(tempSpy.last().at(0).toString(), QString("eraser"));
        sendStylusMouse(QEvent::MouseMove, Qt::NoButton, Qt::MiddleButton, QPointF(205, 200));
        QCOMPARE(canvas.items.size(), 1);  // Still intact while hovering!
        // Now nib touches down (LeftButton) -> erases!
        sendStylusMouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton | Qt::MiddleButton);
        sendStylusMouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::MiddleButton);
        QCOMPARE(canvas.items.size(), 0);  // Erased only when nib touched!
        sendStylusMouse(QEvent::MouseButtonRelease, Qt::MiddleButton, Qt::NoButton);
        QCOMPARE(tempSpy.last().at(0).toString(), QString());

        // Pen Button 2 (RightButton, pan hold) with "nib" activation even if PointerType::Eraser is reported by driver -> pans on nib down, NOT eraser!
        canvas.penBtnActivations = {"nib", "nib"};
        const QPointF offsetBefore = canvas.offset;
        sendTab(QEvent::TabletMove, Qt::RightButton, 0.0, &eraserDev, QPointF(200, 200));
        QCOMPARE(tempSpy.last().at(0).toString(), QString("pan"));
        sendTab(QEvent::TabletMove, Qt::RightButton, 0.0, &eraserDev, QPointF(250, 220));
        QCOMPARE(canvas.offset, offsetBefore);  // Hovering does NOT pan!
        // Now nib touches down & moves -> pans!
        sendTab(QEvent::TabletPress, Qt::LeftButton | Qt::RightButton, 0.5, &eraserDev, QPointF(200, 200));
        sendTab(QEvent::TabletMove, Qt::LeftButton | Qt::RightButton, 0.5, &eraserDev, QPointF(240, 230));
        QVERIFY(canvas.offset != offsetBefore);
        sendTab(QEvent::TabletRelease, Qt::NoButton, 0.0, &eraserDev, QPointF(240, 230));
        QCOMPARE(tempSpy.last().at(0).toString(), QString());

        // XP-Pen Pen Button 2 (rubberIsPenBtn2=true): PointerType::Eraser with Qt::NoButton maps to penBtnActions[1] ("pan"), NOT eraser!
        // With penBtnActivations[1] == "hover", hovering IMMEDIATELY pans without nib contact!
        canvas.rubberIsPenBtn2 = true;
        canvas.penBtnActivations = {"nib", "hover"};
        const QPointF offsetBefore2 = canvas.offset;
        sendTab(QEvent::TabletMove, Qt::NoButton, 0.0, &eraserDev, QPointF(200, 200));
        QCOMPARE(tempSpy.last().at(0).toString(), QString("pan"));
        sendTab(QEvent::TabletMove, Qt::NoButton, 0.0, &eraserDev, QPointF(230, 225));
        QVERIFY(canvas.offset != offsetBefore2);  // Hover & Nib pans immediately while hovering!
        sendTab(QEvent::TabletRelease, Qt::NoButton, 0.0, &eraserDev, QPointF(230, 225));
        QCOMPARE(tempSpy.last().at(0).toString(), QString());

        // With penBtnActivations[1] == "nib" (Nib Down Only), hovering does NOT pan; nib down DOES pan!
        canvas.penBtnActivations = {"nib", "nib"};
        const QPointF offsetBefore3 = canvas.offset;
        sendTab(QEvent::TabletMove, Qt::NoButton, 0.0, &eraserDev, QPointF(200, 200));
        QCOMPARE(tempSpy.last().at(0).toString(), QString("pan"));
        sendTab(QEvent::TabletMove, Qt::NoButton, 0.0, &eraserDev, QPointF(250, 220));
        QCOMPARE(canvas.offset, offsetBefore3);  // Nib Down Only: hovering does NOT pan!
        sendTab(QEvent::TabletPress, Qt::LeftButton, 0.5, &eraserDev, QPointF(200, 200));
        sendTab(QEvent::TabletMove, Qt::LeftButton, 0.5, &eraserDev, QPointF(230, 225));
        QVERIFY(canvas.offset != offsetBefore3);
        sendTab(QEvent::TabletRelease, Qt::NoButton, 0.0, &eraserDev, QPointF(230, 225));
        QCOMPARE(tempSpy.last().at(0).toString(), QString());
        canvas.rubberIsPenBtn2 = false;

        // Toggle mode test on Pen Button 2
        canvas.penBtnActions = {"highlighter", "eraser"};
        canvas.penBtnModes = {"hold", "toggle"};
        sendTab(QEvent::TabletPress, Qt::LeftButton | Qt::RightButton);
        QCOMPARE(actSpy.count(), 1);
        QCOMPARE(actSpy.at(0).at(0).toString(), QString("eraser"));
        QCOMPARE(actSpy.at(0).at(1).toBool(), true);
        sendTab(QEvent::TabletRelease, Qt::NoButton);

        // Stylus QMouseEvent toggle fallback
        tempSpy.clear();
        actSpy.clear();
        sendStylusMouse(QEvent::MouseButtonPress, Qt::MiddleButton, Qt::MiddleButton);
        QCOMPARE(tempSpy.last().at(0).toString(), QString("highlighter"));
        sendStylusMouse(QEvent::MouseButtonRelease, Qt::MiddleButton, Qt::NoButton);
        QCOMPARE(tempSpy.last().at(0).toString(), QString());

        sendStylusMouse(QEvent::MouseButtonPress, Qt::RightButton, Qt::RightButton);
        QCOMPARE(actSpy.count(), 1);
        QCOMPARE(actSpy.at(0).at(0).toString(), QString("eraser"));
        QCOMPARE(actSpy.at(0).at(1).toBool(), true);
        sendStylusMouse(QEvent::MouseButtonRelease, Qt::RightButton, Qt::NoButton);

        // Instant action ("undo") on Pen Button 2
        canvas.penBtnActions = {"highlighter", "undo"};
        actSpy.clear();
        sendTab(QEvent::TabletPress, Qt::LeftButton | Qt::RightButton);
        QCOMPARE(actSpy.count(), 1);
        QCOMPARE(actSpy.at(0).at(0).toString(), QString("undo"));
        QCOMPARE(actSpy.at(0).at(1).toBool(), false);
        sendTab(QEvent::TabletRelease, Qt::NoButton);

        // Turn OFF Slate control -> leave to driver! Right/Middle buttons no longer trigger Slate overrides
        canvas.tabletOverrideEnabled = false;
        tempSpy.clear();
        actSpy.clear();
        sendTab(QEvent::TabletPress, Qt::LeftButton | Qt::RightButton);
        sendTab(QEvent::TabletRelease, Qt::NoButton);
        sendTab(QEvent::TabletPress, Qt::LeftButton | Qt::MiddleButton);
        sendTab(QEvent::TabletRelease, Qt::NoButton);
        sendStylusMouse(QEvent::MouseButtonPress, Qt::MiddleButton, Qt::MiddleButton);
        sendStylusMouse(QEvent::MouseButtonRelease, Qt::MiddleButton, Qt::NoButton);
        QCOMPARE(tempSpy.count(), 0);
        QCOMPARE(actSpy.count(), 0);

        // 6. Cycle Tool Color action cycles pen palette, highlighter palette, and note color, and ignores eraser
        {
            SlateMainWindow w2;
            w2.selectTool("pen", false);
            const QStringList penPal = w2.prefs.value(w2.theme.isDark ? "pen_palette_dark" : "pen_palette_light").toStringList();
            if (penPal.size() >= 2) {
                w2.canvas->strokeColor = penPal[0];
                emit w2.canvas->tabletActionTriggered("cycle_color", false);
                QCOMPARE(w2.canvas->strokeColor.toLower(), penPal[1].toLower());
            }
            w2.selectTool("highlighter", false);
            const QStringList hlPal = w2.prefs.value("highlighter_palette").toStringList();
            if (hlPal.size() >= 2) {
                w2.canvas->highlighterColor = hlPal[0];
                emit w2.canvas->tabletActionTriggered("cycle_color", false);
                QCOMPARE(w2.canvas->highlighterColor.toLower(), hlPal[1].toLower());
            }
            w2.selectTool("note", false);
            w2.canvas->noteColorIdx = 0;
            emit w2.canvas->tabletActionTriggered("cycle_color", false);
            QCOMPARE(w2.canvas->noteColorIdx, 1);

            const QString penColorBefore = w2.canvas->strokeColor;
            w2.selectTool("eraser", false);
            emit w2.canvas->tabletActionTriggered("cycle_color", false);
            QCOMPARE(w2.canvas->strokeColor, penColorBefore);
        }

        // 7. Universal TabletPadWatcher key capture + custom signature routing (no brand hardcodes required)
        {
            TabletPadWatcher watcher;
            QSignalSpy padSpy(&watcher, &TabletPadWatcher::tabletPadButtonEvent);
            QSignalSpy capSpy(&watcher, &TabletPadWatcher::padKeyCaptured);

            // Capture an arbitrary Ctrl+F5 shortcut (e.g. Huion/Veikk/user-rebound key)
            watcher.startCapture();
            watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, true, true);
            watcher.processKeyEvent(63 /* KEY_F5 */, true, true);
            watcher.processKeyEvent(63 /* KEY_F5 */, false, true);
            watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, false, true);
            QCOMPARE(capSpy.count(), 1);
            const QString recordedSig = capSpy.at(0).at(0).toString();
            QCOMPARE(capSpy.at(0).at(1).toString(), QString("Ctrl+F5"));

            // Bind recorded signature to Tablet Button 3 (index 2) and verify dispatch
            watcher.setPadKeySignatures({QString(), QString(), recordedSig});
            watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, true, true);
            watcher.processKeyEvent(63 /* KEY_F5 */, true, true);
            watcher.processKeyEvent(63 /* KEY_F5 */, false, true);
            watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, false, true);
            QCOMPARE(padSpy.count(), 2);
            QCOMPARE(padSpy.at(0).at(0).toInt(), 2);
            QCOMPARE(padSpy.at(0).at(1).toBool(), true);
            QCOMPARE(padSpy.at(1).at(0).toInt(), 2);
            QCOMPARE(padSpy.at(1).at(1).toBool(), false);

            // Verify all 8 unconfigured fallback virtual-keyboard buttons map cleanly 0..7 without offset
            watcher.setPadKeySignatures({});
            padSpy.clear();
            auto tapKey = [&](int code, bool withCtrl = false) {
                if (withCtrl) watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, true, true);
                watcher.processKeyEvent(code, true, true);
                watcher.processKeyEvent(code, false, true);
                if (withCtrl) watcher.processKeyEvent(29 /* KEY_LEFTCTRL */, false, true);
            };
            tapKey(48 /* KEY_B */);
            tapKey(18 /* KEY_E */);
            tapKey(56 /* KEY_LEFTALT */);
            tapKey(57 /* KEY_SPACE */);
            tapKey(31 /* KEY_S */, true);
            tapKey(44 /* KEY_Z */, true);
            tapKey(13 /* KEY_EQUAL */, true);
            tapKey(12 /* KEY_MINUS */, true);
            QCOMPARE(padSpy.count(), 16);
            for (int b = 0; b < 8; ++b) {
                QCOMPARE(padSpy.at(b * 2).at(0).toInt(), b);
                QCOMPARE(padSpy.at(b * 2).at(1).toBool(), true);
                QCOMPARE(padSpy.at(b * 2 + 1).at(0).toInt(), b);
                QCOMPARE(padSpy.at(b * 2 + 1).at(1).toBool(), false);
            }
        }

        // 8. Automatic rubberIsPenBtn2 detection:
        //    - BTN_TOOL_RUBBER without BTN_STYLUS2 (e.g. XP-Pen 0xc03) -> rubberIsPenBtn2 = true
        //    - BTN_TOOL_RUBBER WITH BTN_STYLUS2 (e.g. Wacom physical tail eraser 0x1803) -> rubberIsPenBtn2 = false
        {
            QTemporaryDir xpDir;
            QVERIFY(xpDir.isValid());
            const QString xpDev = xpDir.filePath("event1/device");
            QVERIFY(QDir().mkpath(xpDev + "/id"));
            QVERIFY(QDir().mkpath(xpDev + "/capabilities"));
            auto ws = [](const QString& p, const QString& val) {
                QFile f(p); QVERIFY(f.open(QIODevice::WriteOnly)); f.write(val.toUtf8());
            };
            ws(xpDev + "/name", "Generic Pen");
            ws(xpDev + "/id/vendor", "28bd\n");
            ws(xpDev + "/id/product", "0947\n");
            ws(xpDev + "/id/bustype", "0003\n");
            ws(xpDev + "/capabilities/key", "c03 0 0 0 0 0\n");  // BTN_TOOL_PEN(320)+BTN_TOOL_RUBBER(321)+BTN_STYLUS(331)
            const TabletDeviceInfo xpInfo = detectGraphicsTablet(xpDir.path(), "/nonexistent-libwacom");
            QVERIFY(xpInfo.connected);
            QVERIFY2(xpInfo.rubberIsPenBtn2, "BTN_TOOL_RUBBER without BTN_STYLUS2 must auto-map to Pen Button 2");

            ws(xpDev + "/capabilities/key", "1803 0 0 0 0 0\n");  // + BTN_STYLUS2(332)
            const TabletDeviceInfo wacomInfo = detectGraphicsTablet(xpDir.path(), "/nonexistent-libwacom");
            QVERIFY(wacomInfo.connected);
            QVERIFY2(!wacomInfo.rubberIsPenBtn2, "Pen with BTN_STYLUS2 + BTN_TOOL_RUBBER has a real tail eraser");
        }

        // 9. Settings UI: no confusing rubberBtn2 checkbox, Bind Key buttons shown for virtual-keyboard tablets
        {
            TabletDeviceInfo virtTab;
            virtTab.connected = true;
            virtTab.name = "Virtual Pad Tablet";
            virtTab.tabletButtonCount = 8;
            virtTab.penButtonCount = 2;
            virtTab.hasVirtualPadKeyboard = true;

            SlateSettingsDialog dlg(win.prefs, win.theme, virtTab, &win);
            QVERIFY(dlg.findChild<QCheckBox*>("tabletRubberBtn2Check") == nullptr);
            for (int i = 0; i < 8; ++i) {
                QVERIFY(dlg.findChild<QPushButton*>(QString("tabletPadBind_%1").arg(i)) != nullptr);
            }
        }
    }

    void testShapeToolDropdownSharpRectAndCoordAxes() {
        SlateMainWindow win;
        win.show();
        QCoreApplication::processEvents();

        // 1. Unified Shape tool on toolbar, no separate rect/ellipse/triangle/rainbow buttons
        bool hasShapeBtn = false, hasRectBtn = false, hasEllipseBtn = false, hasTriBtn = false, hasRainbowBtn = false;
        for (auto* tb : win.findChildren<QToolButton*>()) {
            const QString tip = tb->toolTip();
            if (tip == "Shapes (R)") hasShapeBtn = true;
            if (tip == "Rectangle (R)") hasRectBtn = true;
            if (tip == "Ellipse (O)") hasEllipseBtn = true;
            if (tip == "Triangle") hasTriBtn = true;
            if (tip == "Rainbow Pen") hasRainbowBtn = true;
        }
        QVERIFY(hasShapeBtn);
        QVERIFY(!hasRectBtn);
        QVERIFY(!hasEllipseBtn);
        QVERIFY(!hasTriBtn);
        QVERIFY(!hasRainbowBtn);

        // 1b. Rainbow swatch is inside Pen drawer and creates rainbow strokes
        win.selectTool("pen", false);
        win.selectTool("pen", true);
        QCoreApplication::processEvents();
        auto* rbSwatch = win.findChild<QToolButton*>("penColor_rainbow");
        QVERIFY(rbSwatch != nullptr);
        rbSwatch->click();
        QCoreApplication::processEvents();
        QCOMPARE(win.canvas->strokeColor, QString("rainbow"));
        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(120, 120));
        QTest::mouseMove(win.canvas, QPoint(160, 140));
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(160, 140));
        QVERIFY(!win.canvas->items.isEmpty());
        QCOMPARE(win.canvas->items.last()->penType, QString("rainbow"));
        win.selectTool("pen", true);  // close drawer
        win.canvas->items.clear();

        // 2. Open Shape tool dropdown and verify all 8 shape pickers exist
        win.selectTool("shape", false);
        win.selectTool("shape", true);  // toggles dropdown open
        QCoreApplication::processEvents();
        const QStringList expectedShapes = {"rect", "ellipse", "triangle", "diamond", "line", "arrow", "coord2d", "coord3d"};
        for (const QString& sk : expectedShapes) {
            QVERIFY2(win.findChild<QToolButton*>(QString("shapePick_%1").arg(sk)) != nullptr,
                     qPrintable("Missing shape picker: " + sk));
        }

        // 3. Selecting coord3d remembers shape across tool switches
        auto* btn3d = win.findChild<QToolButton*>("shapePick_coord3d");
        QVERIFY(btn3d != nullptr);
        btn3d->click();
        QCoreApplication::processEvents();
        QCOMPARE(win.canvas->shapeType, QString("coord3d"));
        win.selectTool("pen", false);
        QCOMPARE(win.canvas->tool, QString("pen"));
        win.selectTool("shape", false);
        QCOMPARE(win.canvas->shapeType, QString("coord3d"));

        // 4. cycle_color on Shape tool cycles the remembered shape, NOT strokeColor!
        const QString colorBefore = win.canvas->strokeColor;
        emit win.canvas->tabletActionTriggered("cycle_color", false);
        QCOMPARE(win.canvas->shapeType, QString("rect"));
        QCOMPARE(win.canvas->strokeColor, colorBefore);
        emit win.canvas->tabletActionTriggered("cycle_color", false);
        QCOMPARE(win.canvas->shapeType, QString("ellipse"));
        QCOMPARE(win.canvas->strokeColor, colorBefore);

        // 4b. Shape tool must use custom crosshair cursor (NOT Qt::ArrowCursor!) and survive leave/enter
        QVERIFY(win.canvas->cursor().shape() != Qt::ArrowCursor);
        win.canvas->setCursor(Qt::ArrowCursor);
        QEvent leaveEv(QEvent::Leave);
        QCoreApplication::sendEvent(win.canvas, &leaveEv);
        QEnterEvent enterEv(QPointF(200, 200), QPointF(200, 200), QPointF(200, 200));
        QCoreApplication::sendEvent(win.canvas, &enterEv);
        QCoreApplication::processEvents();
        QVERIFY(win.canvas->cursor().shape() != Qt::ArrowCursor);

        // 5. Sharp rectangle (no rx="8" in SVG) + 2D/3D coordinate axes drawing & bounds
        auto rItem = std::make_shared<BoardItem>();
        rItem->kind = BoardItem::Kind::Shape;
        rItem->shapeType = "rect";
        rItem->x1 = 10; rItem->y1 = 10; rItem->x2 = 110; rItem->y2 = 90;
        rItem->color = "#FFFFFF";
        rItem->width = 3.0;
        win.canvas->items.append(rItem);

        auto c2 = std::make_shared<BoardItem>();
        c2->kind = BoardItem::Kind::Shape;
        c2->shapeType = "coord2d";
        c2->x1 = 200; c2->y1 = 200; c2->x2 = 340; c2->y2 = 320;
        c2->color = "#38BDF8";
        c2->width = 2.5;
        win.canvas->items.append(c2);

        auto c3 = std::make_shared<BoardItem>();
        c3->kind = BoardItem::Kind::Shape;
        c3->shapeType = "coord3d";
        c3->x1 = 420; c3->y1 = 200; c3->x2 = 560; c3->y2 = 100;
        c3->color = "#10B981";
        c3->width = 2.5;
        win.canvas->items.append(c3);
        const QRectF c3Bounds = c3->tightBounds();
        QVERIFY2(c3Bounds.left() < 420.0, "coord3d tightBounds must include Z-axis extension");

        QTemporaryDir td;
        QVERIFY(td.isValid());
        const QString svgPath = td.filePath("shapes_check.svg");
        BoardState st;
        st.items = win.canvas->items;
        QString err;
        QVERIFY2(exportSvgFile(svgPath, st, &err), qPrintable(err));
        QFile sf(svgPath);
        QVERIFY(sf.open(QIODevice::ReadOnly));
        const QString svg = QString::fromUtf8(sf.readAll());
        QVERIFY(!svg.contains("rx=\"8\""));
        QVERIFY(svg.contains("<rect "));
        QVERIFY(svg.contains("<polyline "));

        // 6. Interactive coord2d / coord3d placement splits into per-arm arrows & exact eraser hits only touched arm
        SlateCanvas c2dCanvas(darkTheme());
        c2dCanvas.resize(800, 600);
        c2dCanvas.tool = "shape";
        c2dCanvas.shapeType = "coord2d";
        c2dCanvas.eraserMode = "total";
        c2dCanvas.eraserFadePreview = false;
        c2dCanvas.eraserRadius = 12.0;

        QTest::mousePress(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 300));
        QTest::mouseMove(&c2dCanvas, QPoint(400, 400));
        QTest::mouseRelease(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 400));
        QCOMPARE(c2dCanvas.items.size(), 4);  // +X, -X, +Y, -Y arms

        // Hover-erasing empty quadrant (top-right, away from axes) must erase NOTHING
        c2dCanvas.tool = "eraser";
        QTest::mousePress(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(360, 240));
        QTest::mouseRelease(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(360, 240));
        QCOMPARE(c2dCanvas.items.size(), 4);

        // Erasing on the top +Y arm (300, 230) deletes ONLY that arm (leaving 3!)
        QTest::mousePress(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 230));
        QTest::mouseRelease(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 230));
        QCOMPARE(c2dCanvas.items.size(), 3);

        // Undo erase restores 4, undo placement removes all 4 cleanly
        c2dCanvas.undo();
        QCOMPARE(c2dCanvas.items.size(), 4);
        c2dCanvas.undo();
        QCOMPARE(c2dCanvas.items.size(), 0);

        // 7. coord3d splits into 6 symmetric arms (+X, -X, +Y, -Y, +Z, -Z) & single-arm erase works
        c2dCanvas.tool = "shape";
        c2dCanvas.shapeType = "coord3d";
        QTest::mousePress(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 300));
        QTest::mouseMove(&c2dCanvas, QPoint(400, 400));
        QTest::mouseRelease(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 400));
        QCOMPARE(c2dCanvas.items.size(), 6);
        c2dCanvas.tool = "eraser";
        QTest::mousePress(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 230));
        QTest::mouseRelease(&c2dCanvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 230));
        QCOMPARE(c2dCanvas.items.size(), 5);

        // 8. Zoom in/out via tablet action uses exact 5% increments
        win.canvas->setZoom(1.0);
        emit win.canvas->tabletActionTriggered("zoom_in", false);
        QCOMPARE(qRound(win.canvas->zoom * 100.0), 105);
        emit win.canvas->tabletActionTriggered("zoom_in", false);
        QCOMPARE(qRound(win.canvas->zoom * 100.0), 110);
        emit win.canvas->tabletActionTriggered("zoom_out", false);
        QCOMPARE(qRound(win.canvas->zoom * 100.0), 105);
        emit win.canvas->tabletActionTriggered("zoom_out", false);
        QCOMPARE(qRound(win.canvas->zoom * 100.0), 100);
        emit win.canvas->tabletActionTriggered("zoom_out", false);
        QCOMPARE(qRound(win.canvas->zoom * 100.0), 95);

        // 9. Per-theme background defaults, theme persistence on reopen, legacy migration,
        //    separate pen palettes per theme, and Settings tab renamed to Defaults / App Defaults.
        {
            const QString lightDef = lightTheme().defaultCanvasBg.name();
            if (!win.theme.isDark) win.toggleTheme();
            win.prefs["default_bg_color_dark"] = "#000000";
            win.prefs["default_bg_color_light"] = lightDef;
            win.canvas->bgColor = QColor("#000000");
            win.canvas->strokeColor = "#F8FAFC";

            win.toggleTheme(); // -> Light (saves prefs automatically)
            QVERIFY(!win.theme.isDark);
            QCOMPARE(win.prefs.value("theme").toString(), QString("light"));
            QCOMPARE(win.prefs.value("default_bg_color_dark").toString().toLower(), QString("#000000"));
            QCOMPARE(win.prefs.value("default_bg_color_light").toString().toLower(), lightDef.toLower());
            QCOMPARE(win.canvas->bgColor.name().toLower(), lightDef.toLower());
            QCOMPARE(win.canvas->strokeColor.toLower(), QString("#0f172a"));

            // Reopen fresh window in Light mode with legacy dark default_bg_color=#000000 present
            {
                QSettings qs("Slate", "SlateWhiteboard");
                qs.setValue("default_bg_color", "#000000");
                qs.remove("default_bg_color_dark");
                qs.remove("default_bg_color_light");
                qs.sync();

                SlateMainWindow reopened;
                QVERIFY(!reopened.theme.isDark);
                QCOMPARE(reopened.prefs.value("default_bg_color_dark").toString().toLower(), QString("#000000"));
                QCOMPARE(reopened.prefs.value("default_bg_color_light").toString().toLower(), lightDef.toLower());
                QVERIFY(reopened.canvas->bgColor.lightness() > 200);
            }

            // Separate Dark and Light pen palettes apply dynamically per theme
            QStringList darkPal = win.prefs.value("pen_palette_dark").toStringList();
            QStringList lightPal = win.prefs.value("pen_palette_light").toStringList();
            QCOMPARE(darkPal.size(), 8);
            QCOMPARE(lightPal.size(), 8);
            darkPal[0] = "#112233";
            darkPal[1] = "#445566";
            lightPal[0] = "#AABBCC";
            lightPal[1] = "#DDEEFF";
            win.prefs["pen_palette_dark"] = darkPal;
            win.prefs["pen_palette_light"] = lightPal;

            // Currently Light -> uses lightPal
            win.selectTool("pen", false);
            win.canvas->strokeColor = "#AABBCC";
            emit win.canvas->tabletActionTriggered("cycle_color", false);
            QCOMPARE(win.canvas->strokeColor.toUpper(), QString("#DDEEFF"));

            // Toggle back -> Dark -> uses darkPal & #000000 background
            win.toggleTheme();
            QVERIFY(win.theme.isDark);
            QCOMPARE(win.canvas->bgColor.name().toLower(), QString("#000000"));
            win.selectTool("pen", false);
            win.canvas->strokeColor = "#112233";
            emit win.canvas->tabletActionTriggered("cycle_color", false);
            QCOMPARE(win.canvas->strokeColor.toUpper(), QString("#445566"));

            // Settings dialog shows "Defaults" / "App Defaults" and both pen palettes + bg rows
            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            auto* navList = dlg.findChild<QListWidget*>();
            QVERIFY(navList != nullptr);
            bool foundDefaultsTab = false;
            for (int i = 0; i < navList->count(); ++i) {
                if (navList->item(i)->text().contains("Defaults")) foundDefaultsTab = true;
                QVERIFY(navList->item(i)->text() != "Document");
            }
            QVERIFY(foundDefaultsTab);
            bool foundAppDefaultsHdr = false;
            for (auto* lbl : dlg.findChildren<QLabel*>()) {
                if (lbl->text() == "Canvas & Defaults" || lbl->text() == "App Defaults") foundAppDefaultsHdr = true;
            }
            QVERIFY(foundAppDefaultsHdr);
            QVERIFY(dlg.findChild<QPushButton*>("defaultBgDark_custom") != nullptr);
            QVERIFY(dlg.findChild<QPushButton*>("defaultBgLight_custom") != nullptr);
            QVERIFY(dlg.findChild<QPushButton*>("penPalDark_0") != nullptr);
            QVERIFY(dlg.findChild<QPushButton*>("penPalLight_0") != nullptr);
        }

        // 10. Text tool preset font chips + BoardItem serialization + SVG export
        win.selectTool("text", false);
        win.selectTool("text", true);
        QCoreApplication::processEvents();
        auto* monoBtn = win.findChild<QToolButton*>("textFont_mono");
        auto* comicBtn = win.findChild<QToolButton*>("textFont_comic");
        QVERIFY(monoBtn != nullptr && comicBtn != nullptr);
        monoBtn->click();
        QCoreApplication::processEvents();
        QCOMPARE(win.canvas->textFont, QString("Monospace"));

        auto txtItem = std::make_shared<BoardItem>();
        txtItem->kind = BoardItem::Kind::Text;
        txtItem->x = 50; txtItem->y = 50;
        txtItem->text = "Hello";
        txtItem->fontSize = 20;
        txtItem->fontFamily = "Monospace";
        const auto rtTxt = BoardItem::fromJson(txtItem->toJson());
        QCOMPARE(rtTxt->fontFamily, QString("Monospace"));
        win.selectTool("text", true);

        // 11. Page size presets + Custom WxH in Document & Background popover
        win.canvas->layoutMode = "fixed";
        win.toggleBgPopover();
        QCoreApplication::processEvents();
        auto* a3Btn = win.findChild<QPushButton*>("pageSize_A3");
        auto* custBtn = win.findChild<QPushButton*>("pageSize_Custom");
        QVERIFY(a3Btn != nullptr && custBtn != nullptr);
        a3Btn->click();
        QCoreApplication::processEvents();
        QCOMPARE(win.canvas->pageSize, QString("A3"));

        custBtn = win.findChild<QPushButton*>("pageSize_Custom");
        QVERIFY(custBtn != nullptr);
        custBtn->click();
        QCoreApplication::processEvents();
        auto* wSpin = win.findChild<QSpinBox*>("customPageWidth");
        auto* hSpin = win.findChild<QSpinBox*>("customPageHeight");
        QVERIFY(wSpin != nullptr && hSpin != nullptr);
        wSpin->setValue(900);
        hSpin->setValue(1200);
        QCOMPARE(win.canvas->pageSize, QString("Custom:900x1200"));
        QCOMPARE(pageDimensions(win.canvas->pageSize, "portrait"), QSizeF(900, 1200));
        win.toggleBgPopover();

        // 12. Settings Document default custom page size + syncing when switching Infinite -> Fixed
        {
            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            auto* szCb = dlg.findChild<QComboBox*>("defaultPageSizeCombo");
            auto* dw = dlg.findChild<QSpinBox*>("defaultCustomPageWidth");
            auto* dh = dlg.findChild<QSpinBox*>("defaultCustomPageHeight");
            QVERIFY(szCb && dw && dh);
            szCb->setCurrentIndex(szCb->findData("Custom"));
            dw->setValue(1050);
            dh->setValue(1400);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            win.prefs = dlg.resultPrefs();
            QCOMPARE(win.prefs.value("default_page_size").toString(), QString("Custom:1050x1400"));

            win.canvas->layoutMode = "infinite";
            win.canvas->pageSize = "A4";
            win.toggleBgPopover();
            QCoreApplication::processEvents();
            for (auto* b : win.findChildren<QPushButton*>()) {
                if (b->text() == "Fixed") { b->click(); break; }
            }
            QCoreApplication::processEvents();
            QCOMPARE(win.canvas->pageSize, QString("Custom:1050x1400"));
            win.toggleBgPopover();
        }

        // 13. Every UI icon loads cleanly from embedded Lucide SVGs with non-empty alpha pixels
        const QStringList allIcons = {
            "select", "pan", "pen", "highlighter", "laser", "eraser", "spacer",
            "rect", "ellipse", "diamond", "triangle", "line", "arrow", "coord2d", "coord3d",
            "note", "text", "image", "undo", "redo", "menu", "grid",
            "sun", "moon", "zen", "fullscreen", "plus", "minus",
            "chevron_left", "chevron_right", "trash", "front", "back", "settings", "export"
        };
        for (const QString& iconName : allIcons) {
            const QImage img = makeIcon(iconName, QColor("#FFFFFF"), 24).pixmap(24, 24).toImage();
            bool hasInk = false;
            for (int y = 0; y < img.height() && !hasInk; ++y) {
                for (int x = 0; x < img.width(); ++x) {
                    if (qAlpha(img.pixel(x, y)) > 0) { hasInk = true; break; }
                }
            }
            QVERIFY2(hasInk, qPrintable("Icon rendered empty: " + iconName));
        }

        // 14. Unified Pen dropdown contains only Pen & Highlighter, and Tilt + Pressure settings work
        win.selectTool("pen", false);
        win.selectTool("pen", true); // open drawer
        QCoreApplication::processEvents();
        QVERIFY(win.findChild<QToolButton*>("penPick_pen") != nullptr);
        QVERIFY(win.findChild<QToolButton*>("penPick_highlighter") != nullptr);
        QVERIFY(win.findChild<QToolButton*>("penPick_fountain") == nullptr);
        QVERIFY(win.findChild<QToolButton*>("penPick_ballpoint") == nullptr);
        QVERIFY(win.findChild<QToolButton*>("penPick_pencil") == nullptr);

        win.canvas->strokeColor = "#112233";
        win.canvas->highlighterColor = "#FDE047";
        win.findChild<QToolButton*>("penPick_highlighter")->click();
        QCoreApplication::processEvents();
        QCOMPARE(win.canvas->penKind, QString("highlighter"));
        QCOMPARE(win.canvas->highlighterColor, QString("#FDE047"));

        // Pressing P restores pen
        win.selectTool("pen", false);
        QCOMPARE(win.canvas->penKind, QString("pen"));
        QCOMPARE(win.canvas->strokeColor, QString("#112233"));

        // Verify tilt sensitivity checkbox in Settings
        {
            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            auto* prCb = dlg.findChild<QCheckBox*>("pressureSensitivityCheck");
            auto* tiltCb = dlg.findChild<QCheckBox*>("tiltSensitivityCheck");
            QVERIFY(prCb != nullptr && tiltCb != nullptr);
            prCb->setChecked(false);
            tiltCb->setChecked(false);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(dlg.resultPrefs().value("pressure_sensitivity").toBool(), false);
            QCOMPARE(dlg.resultPrefs().value("tilt_sensitivity").toBool(), false);
        }

        // Verify StrokePoint::tilt JSON round-trip and QTabletEvent tilt capture (45° / 60° = 0.75)
        {
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->points = {{10, 10, 0.5, 0.75}, {50, 50, 0.8, 0.25}};
            const auto rt = BoardItem::fromJson(st->toJson());
            QVERIFY(std::abs(rt->points[0].tilt - 0.75) < 1e-6);
            QVERIFY(std::abs(rt->points[1].tilt - 0.25) < 1e-6);

            SlateCanvas tc(darkTheme());
            tc.resize(400, 300);
            tc.tool = "pen";
            tc.penKind = "pen";
            tc.shapeSnap = false;
            QPointingDevice stylus("Stylus", 1, QInputDevice::DeviceType::Stylus,
                                   QPointingDevice::PointerType::Pen,
                                   QInputDevice::Capability::Position | QInputDevice::Capability::Pressure | QInputDevice::Capability::XTilt | QInputDevice::Capability::YTilt,
                                   1, 3);
            QTabletEvent evPress(QEvent::TabletPress, &stylus, QPointF(40, 40), QPointF(40, 40),
                                 0.6, 45.0, 0.0, 0.0, 0.0, 0.0, Qt::NoModifier,
                                 Qt::LeftButton, Qt::LeftButton);
            QTabletEvent evMove(QEvent::TabletMove, &stylus, QPointF(120, 80), QPointF(120, 80),
                                0.8, 36.0, 48.0, 0.0, 0.0, 0.0, Qt::NoModifier,
                                Qt::LeftButton, Qt::LeftButton);
            QTabletEvent evRel(QEvent::TabletRelease, &stylus, QPointF(120, 80), QPointF(120, 80),
                               0.0, 0.0, 0.0, 0.0, 0.0, 0.0, Qt::NoModifier,
                               Qt::NoButton, Qt::LeftButton);
            QCoreApplication::sendEvent(&tc, &evPress);
            QCoreApplication::sendEvent(&tc, &evMove);
            QCoreApplication::sendEvent(&tc, &evRel);
            QCOMPARE(tc.items.size(), 1);
            QVERIFY(tc.items[0]->points.size() >= 2);
            QVERIFY(std::abs(tc.items[0]->points[0].tilt - 0.75) < 1e-3);
            QVERIFY(std::abs(tc.items[0]->points[1].tilt - 1.0) < 1e-3);

            // Verify tilted stroke visibly renders significantly more ink pixels than non-tilted
            tc.bgColor = QColor("#000000");
            tc.bgPattern = "plain";
            tc.items[0]->color = "#FFFFFF";
            tc.items[0]->width = 6.0;
            tc.pressureSensitivity = false;
            auto countLit = [&](bool tiltOn) {
                tc.tiltSensitivity = tiltOn;
                QImage img(400, 300, QImage::Format_ARGB32);
                img.fill(Qt::black);
                tc.render(&img);
                int lit = 0;
                for (int y = 0; y < img.height(); ++y)
                    for (int x = 0; x < img.width(); ++x)
                        if (qRed(img.pixel(x, y)) > 128) ++lit;
                return lit;
            };
            const int litNoTilt = countLit(false);
            const int litTilt = countLit(true);
            QVERIFY2(litTilt > litNoTilt * 2, qPrintable(QString("Expected tilt stroke >2x pixels: %1 vs %2").arg(litTilt).arg(litNoTilt)));
        }
        win.selectTool("pen", true); // close drawer
    }

    void testPdfSidebarSearchLinksAutoSaveAndLayering() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 1. Construct valid 2-page PDF with Helvetica text ("AlphaNeedle" p1, "BetaTarget" p2),
        //    /Outlines bookmark pointing to Page 2, and a clickable /Link annotation on Page 1 -> Page 2.
        const QString pdfPath = dir.filePath("interactive_doc.pdf");
        {
            const QByteArray s1 = "BT /F1 18 Tf 72 700 Td (AlphaNeedle page one link to p2) Tj ET\n";
            const QByteArray s2 = "BT /F1 18 Tf 72 700 Td (BetaTarget page two destination) Tj ET\n";
            QList<QByteArray> objs;
            objs << "1 0 obj\n<< /Type /Catalog /Pages 2 0 R /Outlines 8 0 R >>\nendobj\n";
            objs << "2 0 obj\n<< /Type /Pages /Kids [3 0 R 4 0 R] /Count 2 >>\nendobj\n";
            objs << "3 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 5 0 R /Resources << /Font << /F1 7 0 R >> >> /Annots [10 0 R] >>\nendobj\n";
            objs << "4 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Contents 6 0 R /Resources << /Font << /F1 7 0 R >> >> >>\nendobj\n";
            objs << QString("5 0 obj\n<< /Length %1 >>\nstream\n%2endstream\nendobj\n").arg(s1.size()).arg(QString::fromLatin1(s1)).toLatin1();
            objs << QString("6 0 obj\n<< /Length %1 >>\nstream\n%2endstream\nendobj\n").arg(s2.size()).arg(QString::fromLatin1(s2)).toLatin1();
            objs << "7 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>\nendobj\n";
            objs << "8 0 obj\n<< /Type /Outlines /First 9 0 R /Last 9 0 R /Count 1 >>\nendobj\n";
            objs << "9 0 obj\n<< /Title (Jump To Page 2) /Parent 8 0 R /Dest [4 0 R /XYZ 0 792 0] >>\nendobj\n";
            objs << "10 0 obj\n<< /Type /Annot /Subtype /Link /Rect [50 650 550 750] /Border [0 0 0] /Dest [4 0 R /XYZ 0 792 0] >>\nendobj\n";

            QByteArray pdf = "%PDF-1.4\n";
            QList<int> offsets;
            for (const QByteArray& ob : objs) {
                offsets << pdf.size();
                pdf += ob;
            }
            const int xrefPos = pdf.size();
            pdf += QString("xref\n0 %1\n0000000000 65535 f \n").arg(objs.size() + 1).toLatin1();
            for (int off : offsets) {
                pdf += QString("%1 00000 n \n").arg(off, 10, 10, QChar('0')).toLatin1();
            }
            pdf += QString("trailer\n<< /Size %1 /Root 1 0 R >>\nstartxref\n%2\n%%EOF\n").arg(objs.size() + 1).arg(xrefPos).toLatin1();
            QFile pf(pdfPath);
            QVERIFY(pf.open(QIODevice::WriteOnly));
            pf.write(pdf);
            pf.close();
        }

        SlateMainWindow win;
        win.resize(1200, 800);
        win.show();
        QCoreApplication::processEvents();
        QVERIFY(win.canvas->importPdfNative(pdfPath));
        QCOMPARE(win.canvas->pdfPageItems().size(), 2);
        QCOMPARE(win.canvas->currentPageIdx, 0);

        auto* pdfBtn = win.findChild<QToolButton*>("pdfSidebarToggleBtn");
        QVERIFY(pdfBtn != nullptr);
        QVERIFY(pdfBtn->isVisibleTo(&win));

        // 2. Thumbnails tab -> renders 2 items, clicking 2nd item jumps to Page 2
        win.togglePdfSidebar(0);
        QVERIFY(win.isPdfSidebarVisible());
        auto* thumbList = win.findChild<QListWidget*>("pdfThumbList");
        QVERIFY(thumbList != nullptr);
        QCOMPARE(thumbList->count(), 2);
        QTest::qWait(40);
        emit thumbList->itemClicked(thumbList->item(1));
        QCOMPARE(win.canvas->currentPageIdx, 1);

        // Reset back to page 1
        win.canvas->jumpToPage(0);
        QCOMPARE(win.canvas->currentPageIdx, 0);

        // 3. Outline tab -> QPdfBookmarkModel has "Jump To Page 2", clicking jumps to Page 2
        win.togglePdfSidebar(1);
        auto* tree = win.findChild<QTreeView*>("pdfOutlineTree");
        QVERIFY(tree != nullptr);
        QVERIFY(tree->model() != nullptr);
        QVERIFY(tree->model()->rowCount() >= 1);
        const QModelIndex bmIdx = tree->model()->index(0, 0);
        QVERIFY(bmIdx.isValid());
        emit tree->clicked(bmIdx);
        QCOMPARE(win.canvas->currentPageIdx, 1);

        // 4. Search tab -> QPdfSearchModel finds "BetaTarget" on page 2 and highlights + jumps
        win.canvas->jumpToPage(0);
        win.togglePdfSidebar(2);
        auto* searchEdit = win.findChild<QLineEdit*>("pdfSearchInput");
        auto* searchList = win.findChild<QListWidget*>("pdfSearchList");
        auto* nextMatchBtn = win.findChild<QToolButton*>("pdfSearchNextBtn");
        QVERIFY(searchEdit != nullptr && searchList != nullptr && nextMatchBtn != nullptr);
        searchEdit->setText("BetaTarget");
        QTRY_VERIFY_WITH_TIMEOUT(searchList->count() >= 1, 3000);
        nextMatchBtn->click();
        QCOMPARE(win.canvas->currentPageIdx, 1);

        // 5. Clicking internal PDF hyperlink at page 1 rect [50, 650, 550, 750] (top-left Y ~ 42..142 pt)
        win.canvas->jumpToPage(0);
        QCOMPARE(win.canvas->currentPageIdx, 0);
        const auto pg0 = win.canvas->pdfPageItems()[0];
        const QPointF linkWorld(pg0->x + pg0->w * 0.5, pg0->y + pg0->h * 0.12);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
        QVERIFY(win.canvas->followPdfLinkAtWorldPos(linkWorld));
        QCOMPARE(win.canvas->currentPageIdx, 1);
#else
        Q_UNUSED(linkWorld);
#endif

        // Blank page insert & page reorder update thumbnail count and order; removePdf closes sidebar & hides toggle
        win.canvas->insertBlankPdfPageAfter(0);
        QCoreApplication::processEvents();
        QCOMPARE(thumbList->count(), 3);
        QCOMPARE(thumbList->item(1)->data(Qt::UserRole + 1).toInt(), -1);
        QVERIFY(win.canvas->movePdfPage(1, 1));
        QCoreApplication::processEvents();
        QCOMPARE(thumbList->item(2)->data(Qt::UserRole + 1).toInt(), -1);
        win.canvas->removePdf();
        QCoreApplication::processEvents();
        QVERIFY(!win.isPdfSidebarVisible());
        QVERIFY(!pdfBtn->isVisibleTo(&win));

        // 6. Highlighter-behind-ink layering check (yellow highlighter drawn AFTER black ink keeps ink dark!)
        {
            SlateCanvas lc(lightTheme());
            lc.resize(300, 200);
            lc.bgColor = Qt::white;
            lc.bgPattern = "plain";
            lc.offset = QPointF(0, 0);
            lc.zoom = 1.0;

            auto ink = std::make_shared<BoardItem>();
            ink->kind = BoardItem::Kind::Stroke;
            ink->penType = "pen";
            ink->color = "#000000";
            ink->width = 14.0;
            ink->points = {{40, 100, 0.7}, {200, 100, 0.7}};
            lc.items.append(ink);

            auto hl = std::make_shared<BoardItem>();
            hl->kind = BoardItem::Kind::Stroke;
            hl->penType = "highlighter";
            hl->color = "#FDE047";
            hl->width = 40.0;
            hl->opacity = 0.5;
            hl->points = {{120, 40, 0.7}, {120, 160, 0.7}};
            lc.items.append(hl);

            QImage img(300, 200, QImage::Format_ARGB32);
            img.fill(Qt::white);
            lc.render(&img);
            const QColor cross = img.pixelColor(120, 100);
            QVERIFY2(cross.red() < 35 && cross.green() < 35 && cross.blue() < 35,
                     qPrintable(QString("Expected black ink on top of yellow highlighter, got rgb(%1,%2,%3)")
                                    .arg(cross.red()).arg(cross.green()).arg(cross.blue())));
        }

        // 7. Auto-Save writes recovery.slate when unsaved & auto-saves saved .slate in place + Recent list
        {
            SlateMainWindow wSave;
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->points = {{10, 10, 0.7}, {50, 50, 0.7}};
            wSave.canvas->items.append(st);
            emit wSave.canvas->boardModified();

            const QString recFile = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recovery.slate";
            QFile::remove(recFile);
            wSave.runAutoSaveTick();
            QVERIFY(QFileInfo::exists(recFile));

            const QString boardFile = dir.filePath("autosaved_board.slate");
            QVERIFY(saveSlateFile(boardFile, wSave.canvas->snapshotState(), nullptr));
            wSave.openFile(boardFile);
            QVERIFY(!QFileInfo::exists(recFile));
            QVERIFY(wSave.prefs.value("recent_files").toStringList().contains(QFileInfo(boardFile).absoluteFilePath()));

            // Modify loaded board -> runAutoSaveTick writes directly to boardFile & clears dirty marker
            auto st2 = std::make_shared<BoardItem>();
            st2->kind = BoardItem::Kind::Stroke;
            st2->points = {{20, 20, 0.7}, {80, 80, 0.7}};
            wSave.canvas->items.append(st2);
            emit wSave.canvas->boardModified();
            wSave.runAutoSaveTick();
            BoardState reloaded;
            QVERIFY(loadSlateFile(boardFile, reloaded));
            QCOMPARE(reloaded.items.size(), 2);

            SlateSettingsDialog dlg(wSave.prefs, wSave.theme, TabletDeviceInfo{}, &wSave);
            auto* autoCb = dlg.findChild<QCheckBox*>("autoSaveCheck");
            QVERIFY(autoCb != nullptr);
            autoCb->setChecked(false);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(dlg.resultPrefs().value("auto_save").toBool(), false);
        }

        // 8. Memory optimization: CoW locked PDF snapshots, lazy outline/search models & offscreen thumb pruning
        {
            SlateMainWindow wMem;
            wMem.resize(1100, 760);
            wMem.show();
            QCoreApplication::processEvents();
            QVERIFY(wMem.canvas->importPdfNative(pdfPath));

            // Outline & Search models stay null until their tabs or queries are used
            QCOMPARE(wMem.findChild<QPdfBookmarkModel*>(), nullptr);
            QCOMPARE(wMem.findChild<QPdfSearchModel*>(), nullptr);

            const auto origPages = wMem.canvas->pdfPageItems();
            QCOMPARE(origPages.size(), 2);
            const double origY0 = origPages[0]->y;
            const double origY1 = origPages[1]->y;

            // Regular stroke undo shares immutable locked PDF page items via CoW
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->points = {{0, 10, 0.7}, {40, 20, 0.7}};
            wMem.canvas->items.append(st);
            wMem.canvas->pushUndo();
            QVERIFY(wMem.canvas->pdfPageItems()[0].use_count() >= 2);

            // Mutating PDF pages detaches locked items so undo restores exact original coordinates
            wMem.canvas->insertBlankPdfPageAfter(0);
            QCOMPARE(wMem.canvas->pdfPageItems().size(), 3);
            QVERIFY(wMem.canvas->pdfPageItems()[2]->y > origY1);
            wMem.canvas->undo();
            const auto restoredPages = wMem.canvas->pdfPageItems();
            QCOMPARE(restoredPages.size(), 2);
            QCOMPARE(restoredPages[0]->y, origY0);
            QCOMPARE(restoredPages[1]->y, origY1);

            // Opening Outline & Search creates models lazily; clearing search destroys QPdfSearchModel
            wMem.togglePdfSidebar(1);
            QVERIFY(wMem.findChild<QPdfBookmarkModel*>() != nullptr);
            auto* searchTabBtn = wMem.findChild<QToolButton*>("pdftab_search");
            auto* pagesTabBtn = wMem.findChild<QToolButton*>("pdftab_pages");
            auto* searchEdit = wMem.findChild<QLineEdit*>("pdfSearchInput");
            auto* searchList = wMem.findChild<QListWidget*>("pdfSearchList");
            auto* thumbList = wMem.findChild<QListWidget*>("pdfThumbList");
            QVERIFY(searchTabBtn && pagesTabBtn && searchEdit && searchList && thumbList);

            searchTabBtn->click();
            QVERIFY(wMem.findChild<QPdfSearchModel*>() != nullptr);
            searchEdit->setText("BetaTarget");
            QTRY_VERIFY_WITH_TIMEOUT(searchList->count() >= 1, 3000);
            searchEdit->clear();
            QCOMPARE(wMem.findChild<QPdfSearchModel*>(), nullptr);

            // Offscreen thumbnail pruning drops icon payload far outside viewport (>= 36 rows away)
            const QString manyPath = dir.filePath("many_pages.pdf");
            {
                constexpr int kPages = 90;
                QList<QByteArray> objs;
                objs << "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n";
                QByteArray kids = "[";
                for (int i = 0; i < kPages; ++i) {
                    kids += QByteArray::number(3 + i) + " 0 R ";
                }
                kids += "]";
                objs << QByteArray("2 0 obj\n<< /Type /Pages /Kids ") + kids + " /Count " + QByteArray::number(kPages) + " >>\nendobj\n";
                for (int i = 0; i < kPages; ++i) {
                    objs << QByteArray::number(3 + i) + " 0 obj\n<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 260] >>\nendobj\n";
                }
                QByteArray pdf = "%PDF-1.4\n";
                QList<int> offs;
                for (const QByteArray& o : objs) { offs << pdf.size(); pdf += o; }
                const int xrefPos = pdf.size();
                pdf += QString("xref\n0 %1\n0000000000 65535 f \n").arg(objs.size() + 1).toLatin1();
                for (int off : offs) pdf += QString("%1 00000 n \n").arg(off, 10, 10, QChar('0')).toLatin1();
                pdf += QString("trailer\n<< /Size %1 /Root 1 0 R >>\nstartxref\n%2\n%%EOF\n").arg(objs.size() + 1).arg(xrefPos).toLatin1();
                QFile mf(manyPath);
                QVERIFY(mf.open(QIODevice::WriteOnly));
                mf.write(pdf);
            }
            pagesTabBtn->click();
            QVERIFY(wMem.canvas->importPdfNative(manyPath));
            QCoreApplication::processEvents();
            QCOMPARE(thumbList->count(), 90);
            thumbList->item(85)->setData(Qt::UserRole + 2, true);
            wMem.canvas->jumpToPage(1);
            wMem.canvas->jumpToPage(0);
            QCoreApplication::processEvents();
            QCOMPARE(thumbList->item(85)->data(Qt::UserRole + 2).toBool(), false);
        }
    }

    void testFavoritesSpacerTemplatesHighlighterSnapAndSmartExport() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 1. Spacer tool shifts items below anchor Y, leaves items above untouched, and supports Undo
        {
            SlateMainWindow win;
            win.resize(1000, 700);
            win.show();
            QCoreApplication::processEvents();
            win.canvas->offset = QPointF(0, 0);
            win.canvas->zoom = 1.0;

            auto above = std::make_shared<BoardItem>();
            above->kind = BoardItem::Kind::Stroke;
            above->color = "#F8FAFC";
            above->width = 4.0;
            above->points = {{120.0, 90.0, 0.7}, {280.0, 95.0, 0.7}};
            auto below = std::make_shared<BoardItem>();
            below->kind = BoardItem::Kind::Stroke;
            below->color = "#38BDF8";
            below->width = 4.0;
            below->points = {{120.0, 310.0, 0.7}, {280.0, 320.0, 0.7}};
            win.canvas->items = {above, below};
            win.canvas->update();

            win.selectTool("spacer", false);
            QCOMPARE(win.canvas->tool, QString("spacer"));
            QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(200, 200));
            QTest::mouseMove(win.canvas, QPoint(200, 325));
            QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(200, 325));
            QCoreApplication::processEvents();

            QVERIFY(std::abs(win.canvas->items[0]->points[0].y - 90.0) < 0.01);
            QVERIFY(std::abs(win.canvas->items[1]->points[0].y - 435.0) < 0.5);

            win.canvas->undo();
            QCoreApplication::processEvents();
            QVERIFY(std::abs(win.canvas->items[1]->points[0].y - 310.0) < 0.5);
        }

        // 2. Quick Favorites bar, cycle_favorites tablet action, and Settings visibility toggle
        {
            SlateMainWindow win;
            win.resize(1100, 750);
            win.show();
            QCoreApplication::processEvents();

            auto* favBar = win.findChild<QWidget*>("favoritesBar");
            QVERIFY(favBar != nullptr);
            QVERIFY(favBar->isVisible());
            auto* slot0 = win.findChild<QToolButton*>("favSlot_0");
            auto* slot1 = win.findChild<QToolButton*>("favSlot_1");
            auto* addBtn = win.findChild<QToolButton*>("favAddBtn");
            QVERIFY(slot0 != nullptr && slot1 != nullptr && addBtn != nullptr);

            // Pin a distinct new preset
            win.selectTool("pen", false);
            win.canvas->penKind = "pen";
            win.canvas->strokeColor = "#22C55E";
            win.canvas->strokeWidth = 7.0;
            addBtn->click();
            QCoreApplication::processEvents();
            QVERIFY(win.findChild<QToolButton*>("favSlot_4") != nullptr);

            slot0->click();
            QCoreApplication::processEvents();
            const QString firstColor = win.canvas->penKind == "highlighter"
                                           ? win.canvas->highlighterColor
                                           : win.canvas->strokeColor;
            emit win.canvas->tabletActionTriggered("cycle_favorites", false);
            QCoreApplication::processEvents();
            const QString nextColor = win.canvas->penKind == "highlighter"
                                          ? win.canvas->highlighterColor
                                          : win.canvas->strokeColor;
            QVERIFY(nextColor != firstColor || win.canvas->penKind == "highlighter");

            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            auto* showFavCb = dlg.findChild<QCheckBox*>("showFavoritesCheck");
            auto* hlSnapCb = dlg.findChild<QCheckBox*>("highlighterSnapCheck");
            QVERIFY(showFavCb != nullptr && hlSnapCb != nullptr);
            QCOMPARE(showFavCb->isChecked(), true);
            showFavCb->setChecked(false);
            hlSnapCb->setChecked(false);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(dlg.resultPrefs().value("show_favorites_bar").toBool(), false);
            QCOMPARE(dlg.resultPrefs().value("highlighter_snap").toBool(), false);
        }

        // 3. Straight-line Highlighter draw-and-hold snap
        {
            SlateCanvas canvas(darkTheme());
            canvas.resize(700, 500);
            canvas.offset = QPointF(0, 0);
            canvas.zoom = 1.0;
            canvas.tool = "pen";
            canvas.penKind = "highlighter";
            canvas.highlighterColor = "#FDE047";
            canvas.highlighterWidth = 22.0;
            canvas.shapeSnap = true;
            canvas.highlighterSnap = true;

            QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(80, 220));
            for (int x = 100; x <= 400; x += 20) {
                QTest::mouseMove(&canvas, QPoint(x, 220 + ((x / 20) % 2 == 0 ? 0 : -3)));
                QTest::qWait(8);
            }
            // Hold still long enough for draw-and-hold snapTimer_ (380 ms)
            QTest::qWait(480);
            QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 220));
            QCoreApplication::processEvents();

            QCOMPARE(canvas.items.size(), 1);
            QCOMPARE(canvas.items[0]->kind, BoardItem::Kind::Stroke);
            QCOMPARE(canvas.items[0]->penType, QString("highlighter"));
            QCOMPARE(canvas.items[0]->points.size(), 2);
            QVERIFY(std::abs(canvas.items[0]->points[0].y - canvas.items[0]->points[1].y) <= 2.0);

            // Disabling highlighterSnap keeps raw multi-point freehand highlighter stroke
            canvas.highlighterSnap = false;
            QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(80, 300));
            for (int x = 100; x <= 300; x += 20) {
                QTest::mouseMove(&canvas, QPoint(x, 300 + ((x / 20) % 2 == 0 ? 2 : -2)));
                QTest::qWait(8);
            }
            QTest::qWait(480);
            QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(300, 300));
            QCoreApplication::processEvents();
            QCOMPARE(canvas.items.size(), 2);
            QVERIFY(canvas.items[1]->points.size() > 4);
        }

        // 4. Structured paper templates (Margin Ruled + Cornell) render in Fixed/Continuous & Exports
        {
            SlateMainWindow win;
            win.resize(900, 700);
            win.show();
            QCoreApplication::processEvents();

            win.canvas->layoutMode = "fixed";
            win.canvas->pageSize = "A4";
            win.canvas->bgColor = QColor("#FFFFFF");
            win.toggleBgPopover();
            QCoreApplication::processEvents();

            auto* marginBtn = win.findChild<QPushButton*>("bgPattern_margin_ruled");
            auto* cornellBtn = win.findChild<QPushButton*>("bgPattern_cornell");
            QVERIFY(marginBtn != nullptr && cornellBtn != nullptr);
            marginBtn->click();
            QCoreApplication::processEvents();
            QCOMPARE(win.canvas->bgPattern, QString("margin_ruled"));

            cornellBtn->click();
            QCoreApplication::processEvents();
            QCOMPARE(win.canvas->bgPattern, QString("cornell"));
            win.toggleBgPopover();
        }

        // 5. Smart Export contrast adaptation + Background/Pattern overrides (PNG, PDF, SVG)
        {
            BoardState dark;
            dark.layoutMode = "fixed";
            dark.pageSize = "A4";
            dark.bgColor = "#12141A";
            dark.bgPattern = "grid";

            auto whiteStroke = std::make_shared<BoardItem>();
            whiteStroke->kind = BoardItem::Kind::Stroke;
            whiteStroke->color = "#F8FAFC"; // Conflicts on white!
            whiteStroke->width = 4.0;
            whiteStroke->points = {{100.0, 140.0, 0.7}, {280.0, 140.0, 0.7}};

            auto cyanStroke = std::make_shared<BoardItem>();
            cyanStroke->kind = BoardItem::Kind::Stroke;
            cyanStroke->color = "#38BDF8"; // Conflicts on white (~2.0 contrast)
            cyanStroke->width = 4.0;
            cyanStroke->points = {{100.0, 210.0, 0.7}, {280.0, 210.0, 0.7}};

            auto deepBlueStroke = std::make_shared<BoardItem>();
            deepBlueStroke->kind = BoardItem::Kind::Stroke;
            deepBlueStroke->color = "#1D4ED8"; // Strong contrast on white (~6.7) -> MUST NOT change!
            deepBlueStroke->width = 4.0;
            deepBlueStroke->points = {{100.0, 280.0, 0.7}, {280.0, 280.0, 0.7}};

            dark.items = {whiteStroke, cyanStroke, deepBlueStroke};

            // A: No background override -> zero color changes!
            SlateExportOptions noChangeOpts;
            noChangeOpts.withBackground = true;
            noChangeOpts.withPattern = true;
            noChangeOpts.adaptInkContrast = true;
            QVector<ColorAdaptPair> nonePairs;
            const BoardState same = prepareBoardForExport(dark, noChangeOpts, &nonePairs);
            QVERIFY(nonePairs.isEmpty());
            QCOMPARE(same.items[0]->color, QString("#F8FAFC"));
            QCOMPARE(same.items[1]->color, QString("#38BDF8"));
            QCOMPARE(same.items[2]->color, QString("#1D4ED8"));

            // B: Print White override -> adapts conflicting colors ONLY, leaves #1D4ED8 untouched!
            SlateExportOptions whiteOpts;
            whiteOpts.withBackground = true;
            whiteOpts.withPattern = true;
            whiteOpts.bgColorOverride = "#FFFFFF";
            whiteOpts.patternOverride = "cornell";
            whiteOpts.adaptInkContrast = true;
            QVector<ColorAdaptPair> adaptedPairs;
            const BoardState whiteBoard = prepareBoardForExport(dark, whiteOpts, &adaptedPairs);
            QCOMPARE(QColor(whiteBoard.bgColor), QColor("#FFFFFF"));
            QCOMPARE(whiteBoard.bgPattern, QString("cornell"));
            QCOMPARE(adaptedPairs.size(), 2);
            QVERIFY(whiteBoard.items[0]->color != QString("#F8FAFC"));
            QVERIFY(colorContrastRatio(QColor(whiteBoard.items[0]->color), QColor("#FFFFFF")) >= 3.20);
            QVERIFY(whiteBoard.items[1]->color != QString("#38BDF8"));
            QVERIFY(colorContrastRatio(QColor(whiteBoard.items[1]->color), QColor("#FFFFFF")) >= 3.20);
            QVERIFY(QColor(whiteBoard.items[1]->color).blue() > QColor(whiteBoard.items[1]->color).red());
            QCOMPARE(whiteBoard.items[2]->color, QString("#1D4ED8")); // Non-conflicting color preserved verbatim!

            // C: Real file export verification (PDF, PNG, SVG)
            SlateCanvas expCanvas(darkTheme());
            expCanvas.resize(900, 700);
            expCanvas.restoreState(dark);

            const QString pdfPath = dir.filePath("smart_export.pdf");
            const QString pngPath = dir.filePath("smart_export.png");
            const QString svgWhitePath = dir.filePath("smart_white.svg");
            const QString svgOrigPath = dir.filePath("smart_orig.svg");
            QString err;
            QVERIFY2(expCanvas.exportPdf(pdfPath, &err, whiteOpts), qPrintable(err));
            QVERIFY2(expCanvas.exportPng(pngPath, &err, whiteOpts), qPrintable(err));
            QVERIFY2(exportSvgFile(svgWhitePath, expCanvas.snapshotState(), &err, whiteOpts), qPrintable(err));
            QVERIFY2(exportSvgFile(svgOrigPath, expCanvas.snapshotState(), &err, noChangeOpts), qPrintable(err));

            QVERIFY(QFileInfo(pdfPath).size() > 500);
            QImage exportedImg(pngPath);
            QVERIFY(!exportedImg.isNull());
            // Page margins / white background + dark adapted ink pixels + Cornell lines must all appear
            QCOMPARE(exportedImg.pixelColor(20, 20), QColor("#FFFFFF"));

            QFile fOrig(svgOrigPath);
            QVERIFY(fOrig.open(QIODevice::ReadOnly));
            const QString origSvg = QString::fromUtf8(fOrig.readAll());
            QVERIFY(origSvg.contains("#f8fafc", Qt::CaseInsensitive));

            QFile fWhite(svgWhitePath);
            QVERIFY(fWhite.open(QIODevice::ReadOnly));
            const QString whiteSvg = QString::fromUtf8(fWhite.readAll());
            QVERIFY(whiteSvg.contains("#ffffff", Qt::CaseInsensitive));
            QVERIFY(whiteSvg.contains("#1d4ed8", Qt::CaseInsensitive));
        }

        // 6. Export Options dialog stays smaller (non-fullscreen), renders live side preview, and omits background controls for PDFs
        {
            SlateMainWindow win;
            win.resize(1100, 750);
            win.show();
            QCoreApplication::processEvents();

            BoardState twoPage = {};
            twoPage.layoutMode = "fixed";
            twoPage.pageSize = "A4";
            twoPage.pageCount = 2;
            twoPage.bgColor = "#12141A";
            twoPage.bgPattern = "grid";
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->color = "#F8FAFC";
            st->width = 4.0;
            st->points = {{120.0, 140.0, 0.7}, {280.0, 140.0, 0.7}};
            twoPage.items = {st};
            win.canvas->restoreState(twoPage);

            SlateExportOptions picked;
            std::unique_ptr<QDialog> dlg(win.createExportOptionsDialog(SlateExportOptions::Format::Pdf, &picked));
            dlg->show();
            QCoreApplication::processEvents();

            QVERIFY(!dlg->isFullScreen());
            QVERIFY(!dlg->isMaximized());
            QVERIFY(dlg->width() <= 920 && dlg->height() <= 620);

            auto* bgCombo = dlg->findChild<QComboBox*>("exportBgCombo");
            auto* patCombo = dlg->findChild<QComboBox*>("exportPatCombo");
            auto* pvLbl = dlg->findChild<QLabel*>("exportPreviewImage");
            auto* pvCap = dlg->findChild<QLabel*>("exportPreviewCaption");
            auto* pvNext = dlg->findChild<QPushButton*>("exportPreviewNext");
            QVERIFY(bgCombo != nullptr && patCombo != nullptr && pvLbl != nullptr && pvCap != nullptr && pvNext != nullptr);
            QVERIFY(!pvLbl->pixmap().isNull());

            const QColor darkCorner = pvLbl->pixmap().toImage().pixelColor(10, 10);
            QCOMPARE(darkCorner, QColor("#12141A"));

            // Switching to Print White (#FFFFFF) updates the live side preview immediately
            const int whiteIdx = bgCombo->findData("#FFFFFF");
            QVERIFY(whiteIdx >= 0);
            bgCombo->setCurrentIndex(whiteIdx);
            QCoreApplication::processEvents();
            const QColor whiteCorner = pvLbl->pixmap().toImage().pixelColor(10, 10);
            QCOMPARE(whiteCorner, QColor("#FFFFFF"));

            // Multi-page preview navigation works
            QVERIFY(pvCap->text().contains("Page 1 of 2"));
            pvNext->click();
            QCoreApplication::processEvents();
            QVERIFY(pvCap->text().contains("Page 2 of 2"));
            dlg->hide();

            // Imported PDF: background/pattern/ink-adaptation options must NOT exist, while live preview renders PDF
            const QString samplePdf = dir.filePath("sample_export_ui.pdf");
            QPdfWriter pw(samplePdf);
            pw.setPageSize(QPageSize(QPageSize::A4));
            pw.setResolution(72);
            QPainter pp(&pw);
            pp.drawText(QRectF(60, 80, 300, 40), "Slate Test PDF Page 1");
            pw.newPage();
            pp.drawText(QRectF(60, 80, 300, 40), "Slate Test PDF Page 2");
            pp.end();
            QVERIFY(win.canvas->importPdfNative(samplePdf));

            SlateExportOptions pdfPicked;
            std::unique_ptr<QDialog> pdfDlg(win.createExportOptionsDialog(SlateExportOptions::Format::Pdf, &pdfPicked));
            pdfDlg->show();
            QCoreApplication::processEvents();

            QVERIFY(!pdfDlg->isFullScreen());
            QVERIFY(pdfDlg->width() <= 820 && pdfDlg->height() <= 560);
            QVERIFY(pdfDlg->findChild<QCheckBox*>("exportWithBgCheck") == nullptr);
            QVERIFY(pdfDlg->findChild<QCheckBox*>("exportWithPatCheck") == nullptr);
            QVERIFY(pdfDlg->findChild<QComboBox*>("exportBgCombo") == nullptr);
            QVERIFY(pdfDlg->findChild<QComboBox*>("exportPatCombo") == nullptr);
            QVERIFY(pdfDlg->findChild<QCheckBox*>("exportAdaptCheck") == nullptr);
            QVERIFY(pdfDlg->findChild<QFrame*>("exportPdfInfoBox") != nullptr);
            auto* pdfPv = pdfDlg->findChild<QLabel*>("exportPreviewImage");
            auto* pdfCap = pdfDlg->findChild<QLabel*>("exportPreviewCaption");
            QVERIFY(pdfPv != nullptr && !pdfPv->pixmap().isNull());
            QVERIFY(pdfCap != nullptr && pdfCap->text().contains("PDF Page 1 of 2"));
        }

        // 7. PDF Sidebar shifts PDF smoothly right + larger centered thumbnails, PDF-Only pan lock setting, and Infinite "Back to PDF"
        {
            const QString navPdf = dir.filePath("pdf_nav_pan_ux.pdf");
            QPdfWriter pw(navPdf);
            pw.setPageSize(QPageSize(QPageSize::A4));
            pw.setResolution(72);
            QPainter pp(&pw);
            pp.drawText(QRectF(60, 80, 300, 40), "Page 1");
            pw.newPage();
            pp.drawText(QRectF(60, 80, 300, 40), "Page 2");
            pp.end();

            SlateMainWindow win;
            win.resize(1200, 800);
            win.show();
            QCoreApplication::processEvents();
            QVERIFY(win.canvas->importPdfNative(navPdf));
            QCoreApplication::processEvents();

            const double xBeforeSidebar = win.canvas->offset.x();
            win.togglePdfSidebar(0);
            QTRY_VERIFY_WITH_TIMEOUT(win.canvas->contentLeftInset >= 270.0, 1000);
            QVERIFY(win.isPdfSidebarVisible());

            auto* sidebar = win.findChild<QWidget*>("pdfSidebar");
            auto* thumbList = win.findChild<QListWidget*>("pdfThumbList");
            QVERIFY(sidebar != nullptr && thumbList != nullptr);
            QVERIFY(sidebar->width() <= 264);
            QVERIFY(thumbList->iconSize().width() >= 160);
            QVERIFY(thumbList->gridSize().width() >= thumbList->viewport()->width() - 10);

            // Opening sidebar shifts PDF rightward into unobstructed workspace center
            QVERIFY2(win.canvas->offset.x() > xBeforeSidebar + 100.0,
                     qPrintable(QString("Expected rightward shift; before=%1 after=%2")
                                    .arg(xBeforeSidebar).arg(win.canvas->offset.x())));

            // Closing sidebar shifts PDF back smoothly
            win.togglePdfSidebar();
            QTRY_VERIFY_WITH_TIMEOUT(win.canvas->contentLeftInset < 1.0, 1000);
            QVERIFY(std::abs(win.canvas->offset.x() - xBeforeSidebar) < 4.0);

            // Infinite mode: panning horizontally beside PDF reveals "Back to PDF" button; clicking preserves vertical Y
            win.canvas->layoutMode = "infinite";
            win.canvas->setZoom(1.0);
            win.canvas->jumpToPage(0);
            QTRY_VERIFY_WITH_TIMEOUT(!win.canvas->isPdfOffCenter(), 1000);
            win.canvas->scrollBy(-520.0, -240.0);
            QCoreApplication::processEvents();
            const double yBeside = win.canvas->offset.y();
            auto* backPill = win.findChild<QWidget*>("backToPdfPill");
            auto* backBtn = win.findChild<QPushButton*>("backToPdfBtn");
            QVERIFY(backPill != nullptr && backBtn != nullptr);
            QVERIFY(backPill->isVisible());

            backBtn->click();
            QTRY_VERIFY_WITH_TIMEOUT(!win.canvas->isPdfOffCenter(), 1200);
            QVERIFY(std::abs(win.canvas->offset.y() - yBeside) < 2.0);
            QVERIFY(!backPill->isVisible());

            // PDF-Only mode: horizontal pan locked when page fits width, unlocked when zoomed wide, and toggleable in Settings
            win.canvas->layoutMode = "pdf_only";
            win.canvas->allowPdfOnlyPanX = false;
            win.canvas->setZoom(0.75);
            win.canvas->clampPdfOnlyPanOffset();
            const double lockedX = win.canvas->offset.x();
            win.canvas->scrollBy(260.0, -60.0);
            QVERIFY2(std::abs(win.canvas->offset.x() - lockedX) < 1.5,
                     "PDF-Only mode must hold horizontal center when page fits viewport width");

            win.canvas->setZoom(2.2); // wider than viewport -> pan allowed cleanly inside zoomed page
            const double zoomedCenterX = win.canvas->offset.x();
            win.canvas->scrollBy(140.0, 0.0);
            QVERIFY(std::abs(win.canvas->offset.x() - zoomedCenterX) > 20.0);

            // Settings toggle updates allow_pdf_only_pan_x and unlocks horizontal pan at fit zoom
            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            auto* panCheck = dlg.findChild<QCheckBox*>("allowPdfOnlyPanXCheck");
            QVERIFY(panCheck != nullptr);
            QCOMPARE(panCheck->isChecked(), false);
            panCheck->setChecked(true);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(dlg.resultPrefs().value("allow_pdf_only_pan_x").toBool(), true);
        }

        // 8. Pattern Color (popover + Settings default + .slate file persistence), Non-squished Settings layout, Start Maximized & Fullscreen restore
        {
            QSettings qs("Slate", "SlateWhiteboard");
            qs.setValue("default_layout", "continuous");
            qs.sync();

            SlateMainWindow win;
            win.resize(1380, 860);
            win.show();
            QCoreApplication::processEvents();
            QTest::qWait(20);
            QCOMPARE(win.prefs.value("start_maximized").toBool(), true);
            QCOMPARE(win.canvas->layoutMode, QString("continuous"));
            // Page 1 must launch centered at the resized viewport width, NOT glued off to the left
            QVERIFY2(std::abs(win.canvas->offset.x() - win.canvas->width() * 0.5) < 3.0,
                     qPrintable(QString("Expected centered continuous page on launch: offset.x=%1 halfW=%2")
                                    .arg(win.canvas->offset.x()).arg(win.canvas->width() * 0.5)));

            // Continuous & Fixed modes also lock horizontal pan unless zoomed wide or toggled on
            win.canvas->allowPdfOnlyPanX = false;
            win.canvas->setZoom(0.75);
            const double lockedContX = win.canvas->offset.x();
            win.canvas->scrollBy(220.0, -40.0);
            QVERIFY(std::abs(win.canvas->offset.x() - lockedContX) < 1.5);
            win.canvas->layoutMode = "fixed";
            win.canvas->clampPdfOnlyPanOffset();
            win.canvas->scrollBy(-220.0, 0.0);
            QVERIFY(std::abs(win.canvas->offset.x() - lockedContX) < 1.5);
            win.canvas->setZoom(2.5);
            const double zoomedContX = win.canvas->offset.x();
            win.canvas->scrollBy(120.0, 0.0);
            QVERIFY(std::abs(win.canvas->offset.x() - zoomedContX) > 20.0);

            // Switch back to infinite for clean fullscreen toggle test
            win.canvas->layoutMode = "infinite";
            qs.remove("default_layout");

            auto* fsBtn = win.findChild<QToolButton*>("fullscreenBtn");
            QVERIFY(fsBtn != nullptr);
            fsBtn->click();
            QCoreApplication::processEvents();
            QVERIFY(win.isFullScreen());
            fsBtn->click();
            QCoreApplication::processEvents();
            QTest::qWait(20);
            QVERIFY(!win.isFullScreen());
            QVERIFY2(win.width() >= 900 && win.height() >= 560,
                     qPrintable(QString("Window shrank after exiting fullscreen: %1x%2").arg(win.width()).arg(win.height())));

            // Switch pattern to grid and pick custom preset pattern color (#F43F5E) from bgPopover_
            win.canvas->bgPattern = "grid";
            win.toggleBgPopover();
            QCoreApplication::processEvents();

            auto* patColBtn = win.findChild<QToolButton*>("bgPatternColor_f43f5e");
            auto* patAutoBtn = win.findChild<QPushButton*>("bgPatternColor_auto");
            QVERIFY(patColBtn != nullptr && patAutoBtn != nullptr);
            patColBtn->click();
            QCoreApplication::processEvents();
            QCOMPARE(win.canvas->patternColor, QColor("#F43F5E"));

            // Round-trip save/load preserves patternColor
            const QString patPath = dir.filePath("pattern_color_rt.slate");
            QString err;
            QVERIFY2(saveSlateFile(patPath, win.canvas->snapshotState(), &err), qPrintable(err));
            BoardState loaded;
            QVERIFY2(loadSlateFile(patPath, loaded, &err), qPrintable(err));
            QCOMPARE(QColor(loaded.patternColor), QColor("#F43F5E"));

            patAutoBtn->click();
            QCoreApplication::processEvents();
            QVERIFY(!win.canvas->patternColor.isValid());
            win.toggleBgPopover();

            // Compact (840x620) Settings dialog: Defaults tab inside QScrollArea keeps controls unsquished & stores default_pattern_color + start_maximized
            SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
            dlg.show();
            auto* navList = dlg.findChild<QListWidget*>();
            QVERIFY(navList != nullptr);
            navList->setCurrentRow(1); // App Defaults tab
            QCoreApplication::processEvents();

            auto* szCombo = dlg.findChild<QComboBox*>("defaultPageSizeCombo");
            auto* defPatColBtn = dlg.findChild<QPushButton*>("defaultPatternColor_38bdf8");
            auto* maxCb = dlg.findChild<QCheckBox*>("startMaximizedCheck");
            QVERIFY(szCombo != nullptr && defPatColBtn != nullptr && maxCb != nullptr);
            QVERIFY2(szCombo->height() >= 24, qPrintable(QString("Settings combo squished: h=%1").arg(szCombo->height())));
            QCOMPARE(maxCb->isChecked(), true);

            defPatColBtn->click();
            maxCb->setChecked(false);
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(QColor(dlg.resultPrefs().value("default_pattern_color").toString()), QColor("#38BDF8"));
            QCOMPARE(dlg.resultPrefs().value("start_maximized").toBool(), false);
        }

        // 9. Trackpad NativeGesture pinch-zoom & 2-finger pan without pen disturbance, fast mouse wheel scroll, clean Light/Dark scrollbars
        {
            SlateMainWindow win;
            win.resize(1100, 760);
            win.show();
            QCoreApplication::processEvents();

            // Pen stays selected throughout trackpad gestures and zero stray strokes are created
            win.selectTool("pen", false);
            win.canvas->setZoom(1.0);
            const QPointF anchor(550, 380);
            QNativeGestureEvent zoomEv(Qt::ZoomNativeGesture, QPointingDevice::primaryPointingDevice(),
                                       2, anchor, anchor, win.canvas->mapToGlobal(anchor), 0.25, QPointF(), 0);
            QCoreApplication::sendEvent(win.canvas, &zoomEv);
            QVERIFY(win.canvas->zoom > 1.20);
            QCOMPARE(win.canvas->tool, QString("pen"));
            QCOMPARE(win.canvas->items.size(), 0);

            // Mouse wheel notch (120) AND Wayland phase/null-angleDelta fallback both scroll fast (>= 320 px)
            const double yBeforeWheel = win.canvas->offset.y();
            QWheelEvent wheelEv(anchor, win.canvas->mapToGlobal(anchor), QPoint(0, -15), QPoint(0, -120),
                                Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventNotSynthesized);
            QCoreApplication::sendEvent(win.canvas, &wheelEv);
            QVERIFY2((yBeforeWheel - win.canvas->offset.y()) >= 320.0,
                     qPrintable(QString("Mouse wheel scrolled too slowly: dy=%1")
                                    .arg(yBeforeWheel - win.canvas->offset.y())));

            const double yBeforeRaw = win.canvas->offset.y();
            QWheelEvent rawMouseEv(anchor, win.canvas->mapToGlobal(anchor), QPoint(0, -15), QPoint(0, 0),
                                   Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventNotSynthesized);
            QCoreApplication::sendEvent(win.canvas, &rawMouseEv);
            QVERIFY2((yBeforeRaw - win.canvas->offset.y()) >= 300.0,
                     qPrintable(QString("Raw Wayland mouse axis scrolled too slowly: dy=%1")
                                    .arg(yBeforeRaw - win.canvas->offset.y())));

            // Genuine trackpad 2-finger scroll (MouseEventSynthesizedBySystem + pixelDelta) scales smoothly
            const double yBeforePad = win.canvas->offset.y();
            QWheelEvent padEv(anchor, win.canvas->mapToGlobal(anchor), QPoint(0, -18), QPoint(0, -18),
                              Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false, Qt::MouseEventSynthesizedBySystem);
            QCoreApplication::sendEvent(win.canvas, &padEv);
            QVERIFY(std::abs((yBeforePad - win.canvas->offset.y()) - 28.8) < 0.5);

            // Light & Dark scrollbar stylesheets cover vertical + horizontal + arrow/corner subcontrols cleanly
            if (win.theme.isDark) win.toggleTheme(); // switch to Light mode
            QCoreApplication::processEvents();
            auto* sb = win.findChild<QScrollBar*>();
            auto* sidebar = win.findChild<QWidget*>("pdfSidebar");
            auto* searchList = win.findChild<QListWidget*>("pdfSearchList");
            QVERIFY(sb != nullptr && sidebar != nullptr && searchList != nullptr);
            QCOMPARE(searchList->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
            QVERIFY(sb->styleSheet().contains("add-page:vertical"));
            QVERIFY(sb->styleSheet().contains("up-arrow:vertical"));
            QVERIFY(sb->styleSheet().contains("#64748B"));
            QVERIFY(sidebar->styleSheet().contains("add-page:vertical"));
            QVERIFY(sidebar->styleSheet().contains("QScrollBar:horizontal"));
            QVERIFY(sidebar->styleSheet().contains("QAbstractScrollArea::corner"));
            QVERIFY(sidebar->styleSheet().contains("#94A3B8"));

            // Active Pen button uses tinted accent border/glass instead of solid accent flood
            QToolButton* penBtn = nullptr;
            for (auto* b : win.findChildren<QToolButton*>()) {
                if (b->toolTip().startsWith("Pen")) { penBtn = b; break; }
            }
            QVERIFY(penBtn != nullptr);
            QVERIFY(penBtn->styleSheet().contains("2px solid"));
        }

        // 10. PDF Memory Optimization: disk-backed QPdfDocument avoids duplicating raw pdfBytes in RAM & resetForNewBoard purges caches/undo
        {
            const QString memPdf = dir.filePath("mem_opt.pdf");
            QPdfWriter pw(memPdf);
            pw.setPageSize(QPageSize(QPageSize::A4));
            pw.setResolution(72);
            QPainter pp(&pw);
            pp.drawText(QRectF(60, 80, 300, 40), "Memory Test Page 1");
            pw.newPage();
            pp.drawText(QRectF(60, 80, 300, 40), "Memory Test Page 2");
            pp.end();

            SlateMainWindow win;
            win.resize(1100, 760);
            win.show();
            QCoreApplication::processEvents();
            QVERIFY(win.canvas->importPdfNative(memPdf));
            QVERIFY(win.canvas->hasLivePdfDoc());
            QVERIFY2(win.canvas->pdfBytes().isEmpty(),
                     "Disk-imported PDF must stream via QPdfDocument::load(path) instead of pinning full QByteArray copy");

            // Vector overlay export still succeeds cleanly via sourcePdfPath even with empty pdfBytes()
            const QString overlayOut = dir.filePath("mem_opt_overlay.pdf");
            QString err;
            QVERIFY2(win.canvas->exportPdf(overlayOut, &err), qPrintable(err));
            QVERIFY(QFileInfo(overlayOut).size() > 500);

            // resetForNewBoard clears PDF, items, sidebar list, and undo history
            win.canvas->resetForNewBoard();
            QCoreApplication::processEvents();
            QVERIFY(!win.canvas->hasPdf());
            QVERIFY(!win.canvas->hasLivePdfDoc());
            QCOMPARE(win.canvas->items.size(), 0);
            win.canvas->undo(); // Must remain empty (no leftover 1GB PDF undo snapshot!)
            QCOMPARE(win.canvas->items.size(), 0);

            // Cloning an Image item drops decoded cachedImage so undo snapshots do not duplicate bitmaps
            BoardItem imgItem;
            imgItem.kind = BoardItem::Kind::Image;
            imgItem.cachedImage = QImage(32, 32, QImage::Format_ARGB32);
            auto cloned = imgItem.clone();
            QVERIFY(cloned->cachedImage.isNull());
        }
    }

    void testSmoothWritingEngineCubicRibbonsOneEuroAndCache() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        // 1. Centripetal Catmull-Rom Cubic Bezier spline uses CurveToElement & passes near/through control knots
        BoardItem curve;
        curve.kind = BoardItem::Kind::Stroke;
        curve.width = 8.0;
        curve.color = "#38BDF8";
        curve.points = {{20, 100, 0.2}, {70, 40, 0.55}, {130, 110, 0.95}, {190, 50, 0.25}};
        const QPainterPath& sp = curve.ensureSplinePath(true);
        bool hasCubic = false;
        for (int i = 0; i < sp.elementCount(); ++i) {
            if (sp.elementAt(i).type == QPainterPath::CurveToElement) { hasCubic = true; break; }
        }
        QVERIFY2(hasCubic, "Smooth ink must generate Catmull-Rom cubic Bezier segments");
        QVERIFY(sp.contains(QPointF(70, 40)) || QLineF(sp.pointAtPercent(0.35), QPointF(70, 40)).length() < 14.0);

        // 2. Variable-width ribbon produces WindingFill closed outline thicker at peak pressure (x=130) than light start (x=20)
        QVERIFY(curve.hasVariableWidth(true, false));
        const QPainterPath& ribSoft = curve.ensureRibbonPath(true, true, false, 0.72);
        const QPainterPath& ribFirm = curve.ensureRibbonPath(true, true, false, 1.35);
        QCOMPARE(ribSoft.fillRule(), Qt::WindingFill);
        QVERIFY(!ribSoft.isEmpty());
        QVERIFY(ribSoft.contains(QPointF(130, 110)));
        // Verify width swell: x=130 slice taller than x=20 slice AND soft curve thicker mid-pressure than firm
        auto verticalSpanAt = [](const QPainterPath& path, double x) {
            double top = 1e9, bot = -1e9;
            for (int y = 0; y <= 200; ++y) {
                if (path.contains(QPointF(x, y))) {
                    top = std::min(top, static_cast<double>(y));
                    bot = std::max(bot, static_cast<double>(y));
                }
            }
            return bot - top;
        };
        QVERIFY(verticalSpanAt(ribSoft, 130) > verticalSpanAt(ribSoft, 20));
        QVERIFY(verticalSpanAt(ribSoft, 70) >= verticalSpanAt(ribFirm, 70));

        // SVG exports variable-width stroke cleanly with zero XML errors
        BoardState svgSt;
        svgSt.items.append(std::make_shared<BoardItem>(curve));
        const QString svgPath = dir.filePath("ribbon.svg");
        QVERIFY(exportSvgFile(svgPath, svgSt));
        QFile sf(svgPath);
        QVERIFY(sf.open(QIODevice::ReadOnly));
        const QString xml = QString::fromUtf8(sf.readAll());
        QVERIFY(xml.contains("fill-rule=\"nonzero\""));
        QVERIFY(!xml.contains("stroke-width=\"8\""));

        // 3. Adaptive One-Euro tablet filter stabilizes micro-jitter while tracking fast movement & landing release point
        SlateCanvas canvas(darkTheme());
        canvas.resize(800, 600);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;
        canvas.tool = "pen";
        canvas.shapeSnap = false;
        canvas.strokeStabilizer = 0.65;
        canvas.inkPrediction = true;

        auto* stylus = new QPointingDevice("TestStylus", 9001, QInputDevice::DeviceType::Stylus,
                                           QPointingDevice::PointerType::Pen,
                                           QInputDevice::Capability::Position | QInputDevice::Capability::Pressure,
                                           1, 0, QString(), QPointingDeviceUniqueId::fromNumericId(9001), &canvas);
        auto sendTab = [&](QEvent::Type t, QPointF pos, double pr) {
            QTabletEvent ev(t, stylus, pos, pos, pr, 0, 0, 0.0, 0.0, 0.0,
                            Qt::NoModifier, Qt::LeftButton, Qt::LeftButton);
            QCoreApplication::sendEvent(&canvas, &ev);
        };
        sendTab(QEvent::TabletPress, QPointF(100, 200), 0.5);
        for (int i = 1; i <= 14; ++i) {
            const double jx = 100.0 + i * 6.0;
            const double jy = 200.0 + ((i % 2 == 0) ? 3.5 : -3.5);
            QTest::qWait(8);
            sendTab(QEvent::TabletMove, QPointF(jx, jy), 0.55);
        }
        sendTab(QEvent::TabletRelease, QPointF(190, 200), 0.55);
        QCOMPARE(canvas.items.size(), 1);
        double maxDev = 0.0;
        for (int i = 1; i + 1 < canvas.items[0]->points.size(); ++i) {
            maxDev = std::max(maxDev, std::abs(canvas.items[0]->points[i].y - 200.0));
        }
        QVERIFY2(maxDev < 2.6, qPrintable(QString("One-Euro stabilizer did not damp +-3.5px jitter: maxDev=%1").arg(maxDev)));
        QCOMPARE(canvas.items[0]->points.last().x, 190.0);
        QCOMPARE(canvas.items[0]->points.last().y, 200.0);

        // 4. Static scene cache renders active stroke over 400 background strokes smoothly with clean image output
        for (int i = 0; i < 400; ++i) {
            auto bgSt = std::make_shared<BoardItem>();
            bgSt->kind = BoardItem::Kind::Stroke;
            bgSt->color = "#64748B";
            bgSt->points = {{10.0, 20.0 + (i % 200), 0.7}, {200.0, 30.0 + (i % 200), 0.7}};
            canvas.items.append(bgSt);
        }
        canvas.releaseMemory();
        canvas.strokeColor = "#22C55E";
        canvas.strokeWidth = 6.0;
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(400, 300));
        QTest::mouseMove(&canvas, QPoint(460, 320));
        QCoreApplication::processEvents();
        QTest::mouseMove(&canvas, QPoint(540, 310));
        QCoreApplication::processEvents();
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, QPoint(540, 310));
        const QImage grab = canvas.grab().toImage();
        const QColor tipCol = grab.pixelColor(540, 310);
        QVERIFY(tipCol.green() > 160 && tipCol.red() < 80);

        // 5. Settings dialog persists stabilizer, pressure feel & predictive ink
        SlateMainWindow win;
        SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
        auto* stabSl = dlg.findChild<QSlider*>("strokeStabilizerSlider");
        auto* pCurve = dlg.findChild<QComboBox*>("pressureCurveCombo");
        auto* predCb = dlg.findChild<QCheckBox*>("inkPredictionCheck");
        QVERIFY(stabSl && pCurve && predCb);
        stabSl->setValue(75);
        pCurve->setCurrentIndex(0);
        predCb->setChecked(false);
        for (auto* b : dlg.findChildren<QPushButton*>()) {
            if (b->text() == "Apply") { b->click(); break; }
        }
        QCOMPARE(dlg.resultPrefs().value("stroke_stabilizer").toInt(), 75);
        QVERIFY(std::abs(dlg.resultPrefs().value("pressure_curve").toDouble() - 0.72) < 0.02);
        QCOMPARE(dlg.resultPrefs().value("ink_prediction").toBool(), false);
    }

    void testMotionZoomCacheToolbarsPinnedBarAndColorPicker() {
        // 1. Custom SlateColorPickerDialog sets HSV/Hex & optional alpha cleanly
        {
            SlateColorPickerDialog cp(QColor("#3B82F6"), darkTheme(), "Test Picker", true);
            auto* hex = cp.findChild<QLineEdit*>("colorPickerHexInput");
            QVERIFY(hex != nullptr);
            hex->setText("#80EF4444");
            emit hex->textEdited("#80EF4444");
            QCOMPARE(cp.selectedColor().red(), 0xEF);
            QCOMPARE(cp.selectedColor().green(), 0x44);
            QCOMPARE(cp.selectedColor().blue(), 0x44);
            QCOMPARE(cp.selectedColor().alpha(), 0x80);
        }

        // 2. Settings dialog prevents main toolbar & pinned tool settings bar from colliding on the same edge
        {
            QVariantMap p;
            p["toolbar_pos"] = "bottom";
            p["tool_props_mode"] = "pinned";
            p["tool_props_pos"] = "bottom"; // deliberate conflict on open -> auto-resolved
            SlateSettingsDialog dlg(p, darkTheme());
            auto* mainCb = dlg.findChild<QComboBox*>("mainToolbarPosCombo");
            auto* modeCb = dlg.findChild<QComboBox*>("toolPropsModeCombo");
            auto* propsCb = dlg.findChild<QComboBox*>("toolPropsPosCombo");
            QVERIFY(mainCb && modeCb && propsCb);
            QVERIFY(propsCb->currentData().toString() != "bottom");

            // Switch main toolbar to top -> props stays separate; if moved onto props edge, props shifts away
            mainCb->setCurrentIndex(mainCb->findData("top"));
            QVERIFY(propsCb->currentData().toString() != mainCb->currentData().toString());
            const QString occupied = mainCb->currentData().toString();
            const int occupiedIdx = propsCb->findData(occupied);
            QVERIFY(!propsCb->model()->flags(propsCb->model()->index(occupiedIdx, 0)).testFlag(Qt::ItemIsEnabled));

            // Set main = bottom, props = top -> Apply saves cleanly
            mainCb->setCurrentIndex(mainCb->findData("bottom"));
            propsCb->setCurrentIndex(propsCb->findData("top"));
            for (auto* b : dlg.findChildren<QPushButton*>()) {
                if (b->text() == "Apply") { b->click(); break; }
            }
            QCOMPARE(dlg.resultPrefs().value("toolbar_pos").toString(), QString("bottom"));
            QCOMPARE(dlg.resultPrefs().value("tool_props_mode").toString(), QString("pinned"));
            QCOMPARE(dlg.resultPrefs().value("tool_props_pos").toString(), QString("top"));
        }

        // 3. Cold launch with persisted pinned mode + 4-edge Main Toolbar + Pinned Tool Settings Bar layout & zero overlap
        {
            QSettings qs("Slate", "SlateWhiteboard");
            qs.setValue("toolbar_pos", "left");
            qs.setValue("tool_props_mode", "pinned");
            qs.setValue("tool_props_pos", "top");
            qs.sync();
        }
        SlateMainWindow win;
        win.resize(1200, 780);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        auto* propsBar = win.findChild<QWidget*>("toolPropsBar");
        auto* badge = propsBar ? propsBar->findChild<QLabel*>("toolPropsBadge") : nullptr;
        QVERIFY(propsBar != nullptr && badge != nullptr);
        QVERIFY(propsBar->isVisible());
        QCOMPARE(badge->text(), QString("PEN"));

        // Switching to shape updates persistent pinned bar immediately; clicking again keeps it visible
        win.selectTool("shape", true);
        badge = propsBar->findChild<QLabel*>("toolPropsBadge");
        QVERIFY(badge != nullptr);
        QCOMPARE(badge->text(), QString("SHAPE"));
        QVERIFY(propsBar->height() >= 38 && propsBar->height() <= 52);
        QToolButton* noFillBtn = nullptr;
        QToolButton* widthBtn = nullptr;
        for (auto* b : propsBar->findChildren<QToolButton*>()) {
            if (b->toolTip() == "No Fill") noFillBtn = b;
            if (b->toolTip() == "Stroke Width: 12 px") widthBtn = b;
        }
        QVERIFY(noFillBtn != nullptr && widthBtn != nullptr);
        QVERIFY(!noFillBtn->icon().isNull());
        QVERIFY(!widthBtn->icon().isNull());
        QCOMPARE(noFillBtn->width(), noFillBtn->height());
        QCOMPARE(noFillBtn->width() % 2, 0);
        win.selectTool("shape", true);
        QVERIFY(propsBar->isVisible());

        // Switching to pan keeps persistent bar visible with minimal indicator
        win.selectTool("pan", true);
        QVERIFY(propsBar->isVisible());
        badge = propsBar->findChild<QLabel*>("toolPropsBadge");
        QVERIFY(badge != nullptr);
        QCOMPARE(badge->text(), QString("PAN"));

        // Left toolbar + Top pinned bar do not intersect
        QVERIFY(propsBar->geometry().top() <= 60);

        // 4. Temporary pan/zoom motion cache smooth scroll + zoom + clean settle without visual corruption
        win.selectTool("pen", false);
        win.canvas->bgColor = QColor("#12141A");
        win.canvas->bgPattern = "plain";
        auto stroke = std::make_shared<BoardItem>();
        stroke->kind = BoardItem::Kind::Stroke;
        stroke->color = "#22C55E";
        stroke->width = 12.0;
        stroke->points = {{100, 100, 0.7}, {260, 100, 0.7}};
        win.canvas->items.append(stroke);
        win.canvas->offset = QPointF(0, 0);
        win.canvas->zoom = 1.0;
        win.canvas->releaseMemory();
        win.canvas->repaint();

        // Trigger smooth pan & zoom motion across wheel/scrollBy and settle timer (110ms)
        win.canvas->scrollBy(24.0, 18.0);
        const QPointF anchor(200, 120);
        win.canvas->setZoom(1.25, &anchor);
        win.canvas->repaint();
        QTest::qWait(150); // allow motionSettleTimer_ to purge temporary motionCache_ and sharpen
        win.canvas->repaint();
        const QImage settled = win.canvas->grab().toImage();
        const QColor p = settled.pixelColor(qRound(180 * 1.25 + win.canvas->offset.x()),
                                            qRound(100 * 1.25 + win.canvas->offset.y()));
        QVERIFY2(p.green() > 160 && p.red() < 80, "Settled zoom render must crisp-render vector stroke");
    }

    void testIsotropicStabilizerAndDefaultZero() {
        QSettings qs("Slate", "SlateWhiteboard");
        qs.clear();
        qs.sync();

        SlateCanvas canvas(darkTheme());
        QCOMPARE(canvas.strokeStabilizer, 0.0);

        SlateMainWindow win;
        QCOMPARE(win.canvas->strokeStabilizer, 0.0);
        SlateSettingsDialog dlg(win.prefs, win.theme, TabletDeviceInfo{}, &win);
        auto* stabSl = dlg.findChild<QSlider*>("strokeStabilizerSlider");
        auto* tabMode = dlg.findChild<QComboBox*>("tabBarModeCombo");
        auto* switchSend = dlg.findChild<QCheckBox*>("switchTabOnSendCheck");
        QVERIFY(stabSl != nullptr && tabMode != nullptr && switchSend != nullptr);
        QCOMPARE(stabSl->value(), 0);
        QVERIFY(switchSend->isChecked());

        // Coupled 2D One-Euro filter preserves straight diagonals without S-curve XY phase wiggle
        canvas.resize(800, 600);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;
        canvas.tool = "pen";
        canvas.penKind = "pen";
        canvas.strokeStabilizer = 0.45;

        const QPointF p0(80.0, 120.0);
        const QPointF dir(400.0, 260.0);
        const double len = std::hypot(dir.x(), dir.y());
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, p0.toPoint());
        for (int i = 1; i <= 18; ++i) {
            const double t = i / 18.0;
            const QPoint pt((p0 + dir * t).toPoint());
            QTest::mouseMove(&canvas, pt);
            QTest::qWait(8);
        }
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, (p0 + dir).toPoint());

        QVERIFY(!canvas.items.isEmpty());
        const auto st = canvas.items.last();
        QVERIFY(st->kind == BoardItem::Kind::Stroke && st->points.size() >= 6);
        double maxPerpDev = 0.0;
        for (const auto& sp : st->points) {
            const double dx = sp.x - p0.x();
            const double dy = sp.y - p0.y();
            const double cross = std::abs(dx * dir.y() - dy * dir.x()) / len;
            maxPerpDev = std::max(maxPerpDev, cross);
        }
        // Integer mouse coords contribute <= 0.71 px rounding; isotropic filter adds 0 wiggle
        QVERIFY2(maxPerpDev < 1.25, qPrintable(QString("Expected straight diagonal, max dev=%1").arg(maxPerpDev)));
    }

    void testSelectionRotationJsonAndSvg() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        SlateCanvas canvas(darkTheme());
        canvas.resize(900, 650);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;

        auto rect = std::make_shared<BoardItem>();
        rect->kind = BoardItem::Kind::Shape;
        rect->shapeType = "rect";
        rect->x1 = 200; rect->y1 = 200; rect->x2 = 340; rect->y2 = 260;
        rect->color = "#38BDF8";
        rect->fillColor = "#1D4ED8";
        canvas.items.append(rect);

        auto note = std::make_shared<BoardItem>();
        note->kind = BoardItem::Kind::Note;
        note->x = 400; note->y = 200; note->w = 120; note->h = 80;
        note->text = "RotTest";
        canvas.items.append(note);

        canvas.selectedIds = {rect->id};
        canvas.rotateSelectedBy(45.0);
        QVERIFY(std::abs(rect->rotation - 45.0) < 0.01);

        // Unrotated height was 60, diagonal after 45° rotation expands significantly
        const QRectF tb = rect->tightBounds();
        QVERIFY(tb.height() > 110.0);

        // Save/load .slate roundtrip preserves rotation
        const QString slatePath = dir.filePath("rot.slate");
        QVERIFY(saveSlateFile(slatePath, canvas.snapshotState()));
        BoardState loaded;
        QVERIFY(loadSlateFile(slatePath, loaded));
        QCOMPARE(loaded.items.size(), 2);
        QVERIFY(std::abs(loaded.items[0]->rotation - 45.0) < 0.01);

        // SVG export includes SVG rotate transform
        const QString svgPath = dir.filePath("rot.svg");
        QVERIFY(exportSvgFile(svgPath, loaded));
        QFile sf(svgPath);
        QVERIFY(sf.open(QIODevice::ReadOnly));
        const QString svgTxt = QString::fromUtf8(sf.readAll());
        QVERIFY(svgTxt.contains("transform=\"rotate(45.00"));

        // Undo restores rotation back to 0
        canvas.undo();
        QVERIFY(std::abs(canvas.items[0]->rotation) < 0.01);

        // Interactive Rotate handle drag with Shift 15° snap
        canvas.tool = "select";
        auto liveNote = canvas.items[1];
        QVERIFY(liveNote != nullptr);
        canvas.selectedIds = {liveNote->id};
        const QRectF nWb = liveNote->tightBounds();
        const QPoint rotHandleScreen(qRound(nWb.center().x()), qRound(nWb.top() - 4 - 28));
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::ShiftModifier, rotHandleScreen);
        // Drag 90° clockwise to the right side of pivot
        const QPoint rightOfPivot(qRound(nWb.center().x() + 80), qRound(nWb.center().y()));
        QTest::mouseMove(&canvas, rightOfPivot);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::ShiftModifier, rightOfPivot);
        QVERIFY2(std::abs(liveNote->rotation - 90.0) < 1.0,
                 qPrintable(QString("Expected 90° snapped rotation, got %1").arg(liveNote->rotation)));
    }

    void testInlineImageCropAndRotate() {
        QImage quad(80, 80, QImage::Format_ARGB32);
        quad.fill(QColor("#EF4444")); // Red everywhere except bottom-right quadrant blue
        for (int y = 40; y < 80; ++y) {
            for (int x = 40; x < 80; ++x) {
                quad.setPixelColor(x, y, QColor("#2563EB"));
            }
        }
        QByteArray pngBytes;
        {
            QBuffer buf(&pngBytes);
            buf.open(QIODevice::WriteOnly);
            QVERIFY(quad.save(&buf, "PNG"));
        }

        SlateCanvas canvas(darkTheme());
        canvas.resize(800, 600);
        canvas.offset = QPointF(0, 0);
        canvas.zoom = 1.0;
        canvas.insertImageBytes(pngBytes, "quad");
        auto imgItem = canvas.singleSelectedImage();
        QVERIFY(imgItem != nullptr);
        imgItem->x = 100; imgItem->y = 100; imgItem->w = 80; imgItem->h = 80;
        imgItem->invalidateGeometry();

        // Enter crop mode and drag BottomRight handle to center (keep top-left red quadrant only)
        canvas.startImageCrop();
        QVERIFY(canvas.isImageCropActive());
        const QPoint brHandle(180, 180);
        const QPoint centerPt(140, 140);
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, brHandle);
        QTest::mouseMove(&canvas, centerPt);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, centerPt);

        QVERIFY(canvas.applyImageCrop());
        QVERIFY(!canvas.isImageCropActive());
        QCOMPARE(imgItem->cachedImage.width(), 40);
        QCOMPARE(imgItem->cachedImage.height(), 40);
        QVERIFY(imgItem->w <= 42.0 && imgItem->h <= 42.0);
        const QColor c = imgItem->cachedImage.pixelColor(35, 35);
        QVERIFY2(c.red() > 180 && c.blue() < 80, "Cropped region should contain only red quadrant");

        // Rotate 90° and Undo
        canvas.rotateSelectedBy(90.0);
        imgItem = canvas.singleSelectedImage();
        QVERIFY(imgItem != nullptr);
        QVERIFY(std::abs(imgItem->rotation - 90.0) < 0.01);
        canvas.undo();
        QCOMPARE(canvas.items.size(), 1);
        QVERIFY(std::abs(canvas.items[0]->rotation) < 0.01);
        canvas.undo(); // Undo crop restores 80x80
        QCOMPARE(canvas.items.size(), 1);
        QCOMPARE(canvas.items[0]->ensureImage().width(), 80);
    }

    void testMultiTabLeanPdfSwitching() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath("multipage.pdf");
        {
            QPdfWriter writer(pdfPath);
            writer.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&writer);
            p.setFont(QFont("Sans", 24));
            p.drawText(QRect(100, 100, 600, 200), Qt::AlignLeft, "Homework Page 1");
            writer.newPage();
            p.drawText(QRect(100, 100, 600, 200), Qt::AlignLeft, "Homework Page 2");
            p.end();
        }

        SlateMainWindow win;
        win.resize(1200, 780);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        QCOMPARE(win.tabCount(), 1);
        QVERIFY(win.canvas->importPdfNative(pdfPath));
        win.canvas->jumpToPage(1);

        // Add ink note on PDF Tab 0 (Page 2)
        auto ink = std::make_shared<BoardItem>();
        ink->kind = BoardItem::Kind::Stroke;
        ink->color = "#F43F5E";
        ink->width = 5.0;
        ink->points = {{200, 1200, 0.7}, {320, 1200, 0.7}};
        win.canvas->pushUndo();
        win.canvas->items.append(ink);
        QVERIFY(win.canvas->hasLivePdfDoc());

        // Single tab defaults to hidden tabBar ("multi") inside custom title bar; appears on 2+ tabs, hides on close
        auto* titleBar = win.findChild<QWidget*>("customTitleBar");
        auto* tabBar = win.findChild<QWidget*>("docTabBar");
        auto* minBtn = win.findChild<QToolButton*>("titleMinBtn");
        auto* maxBtn = win.findChild<QToolButton*>("titleMaxBtn");
        auto* closeBtn = win.findChild<QToolButton*>("titleCloseBtn");
        QVERIFY(titleBar != nullptr && titleBar->isVisible());
        QVERIFY(minBtn && maxBtn && closeBtn);
        QVERIFY(tabBar != nullptr);
        QCOMPARE(win.tabCount(), 1);
        QVERIFY(!tabBar->isVisible());

        // Open Tab 2 scratchpad: active canvas drops live PDF so inactive tab holds zero live QPdfDocument
        const int tab2 = win.addNewTab(true);
        QCOMPARE(win.tabCount(), 2);
        QCOMPARE(win.activeTabIndex(), tab2);
        QVERIFY(!win.canvas->hasPdf());
        QVERIFY(!win.canvas->hasLivePdfDoc());
        QVERIFY(tabBar->isVisible());
        QVERIFY2(tabBar->parentWidget() == titleBar && tabBar->geometry().bottom() <= titleBar->height(),
                 "Tabs should live inside the Chrome-style custom title bar");

        // Switch back to Tab 0: PDF doc & Page 2 & stroke restore cleanly
        QVERIFY(win.switchToTab(0));
        QCOMPARE(win.activeTabIndex(), 0);
        QVERIFY(win.canvas->hasPdf());
        QVERIFY(win.canvas->hasLivePdfDoc());
        QCOMPARE(win.canvas->currentPageIdx, 1);
        bool foundInk = false;
        for (const auto& it : win.canvas->items) {
            if (it && it->kind == BoardItem::Kind::Stroke) { foundInk = true; break; }
        }
        QVERIFY(foundInk);

        // Closing Tab 2 hides tab bar again cleanly
        QVERIFY(tabBar->isVisible());
        QVERIFY(win.closeTab(1));
        QCOMPARE(win.tabCount(), 1);
        QVERIFY(!tabBar->isVisible());
    }

    void testSnipToolAndSendPdfPagesToTab() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath("hw.pdf");
        {
            QPdfWriter writer(pdfPath);
            writer.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&writer);
            p.fillRect(QRect(0, 0, 1200, 1600), QColor("#FFFFFF"));
            p.fillRect(QRect(80, 80, 500, 300), QColor("#1D4ED8"));
            writer.newPage();
            p.fillRect(QRect(80, 80, 500, 300), QColor("#16A34A"));
            p.end();
        }

        SlateMainWindow win;
        win.resize(1200, 780);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        QVERIFY(win.canvas->importPdfNative(pdfPath));
        win.prefs["prompt_save_on_close"] = false;
        win.prefs["switch_tab_on_send"] = true;

        // 1. Multi-select send Pages 1 & 2 into a new scratch tab
        QVERIFY(win.sendPdfPagesToTab({0, 1}, -1));
        QCOMPARE(win.tabCount(), 2);
        QCOMPARE(win.activeTabIndex(), 1);
        QCOMPARE(win.canvas->items.size(), 2);
        QVERIFY(win.canvas->items[0]->kind == BoardItem::Kind::Image);
        QVERIFY(win.canvas->items[1]->kind == BoardItem::Kind::Image);
        QVERIFY2(win.canvas->items[1]->y > win.canvas->items[0]->tightBounds().bottom(),
                 "Sent pages must stack vertically without overlapping");

        // 2. Verify Snip tool button renders visible scissors icon & Snip bar cleanly swaps Favorites bar
        QToolButton* snipToolBtn = nullptr;
        for (auto* b : win.findChildren<QToolButton*>()) {
            if (b->toolTip().contains("Snip Area")) { snipToolBtn = b; break; }
        }
        QVERIFY(snipToolBtn != nullptr && !snipToolBtn->icon().isNull());
        QVERIFY(!snipToolBtn->icon().pixmap(22, 22).isNull());
        const QImage snipIconImg = makeIcon("snip", QColor("#F8FAFC"), 22).pixmap(22, 22).toImage();
        int nonZeroAlpha = 0;
        for (int y = 0; y < snipIconImg.height(); ++y) {
            for (int x = 0; x < snipIconImg.width(); ++x) {
                if (snipIconImg.pixelColor(x, y).alpha() > 10) ++nonZeroAlpha;
            }
        }
        QVERIFY2(nonZeroAlpha > 20, "Snip icon SVG must render non-empty strokes");

        QVERIFY(win.switchToTab(0));
        // Clicking Snip twice or switching from open Pen drawer must never show an empty drawer oval
        win.selectTool("pen", true);
        win.selectTool("pen", true);
        auto* toolDrawer = win.findChild<QWidget*>("toolPropsBar");
        QVERIFY(toolDrawer && toolDrawer->isVisible());
        win.selectTool("snip", false);
        win.selectTool("snip", true);
        QTest::qWait(180);
        QVERIFY2(!toolDrawer->isVisible(), "Drawer must stay closed for Snip tool (no empty oval)");
        const auto pages = win.canvas->pdfPageItems();
        QVERIFY(!pages.isEmpty());
        const QPointF topLeftScreen = win.canvas->worldToScreen(QPointF(pages[0]->x + 20, pages[0]->y + 20));
        const QPointF botRightScreen = win.canvas->worldToScreen(QPointF(pages[0]->x + 260, pages[0]->y + 200));

        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, topLeftScreen.toPoint());
        QTest::mouseMove(win.canvas, botRightScreen.toPoint());
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, botRightScreen.toPoint());

        auto* snipBar = win.findChild<QWidget*>("snipBar");
        auto* favBar = win.findChild<QWidget*>("favoritesBar");
        QVERIFY(snipBar != nullptr && snipBar->isVisible());
        QVERIFY(!favBar || !favBar->isVisible());
        auto* sendToTab1Btn = snipBar->findChild<QPushButton*>("snipSendTab_1");
        QVERIFY(sendToTab1Btn != nullptr);
        sendToTab1Btn->click();

        QCOMPARE(win.activeTabIndex(), 1);
        QCOMPARE(win.canvas->items.size(), 3);
        QVERIFY(!snipBar->isVisible());

        // 3. Dragging inserted snip across multi-tab canvas works cleanly, stays horizontally centered, and Fullscreen exposes tab switcher
        auto snippedImg = win.canvas->items[2];
        QVERIFY(snippedImg != nullptr);
        QVERIFY2(std::abs(snippedImg->tightBounds().center().x()) < 2.0, "Snipped item must center cleanly around x=0 axis");
        QVERIFY2(std::abs(win.canvas->offset.x() - win.canvas->idealViewCenterX()) < 2.0, "Tab camera must stay centered horizontally");
        QPointer<QPushButton> stableTabBtn = win.findChild<QPushButton*>("docTabBtn_1");
        QVERIFY(!stableTabBtn.isNull());
        const double startX = snippedImg->x;
        const QPoint dragStart = win.canvas->worldToScreen(snippedImg->tightBounds().center()).toPoint();
        const QPoint dragMid(dragStart.x() + 45, dragStart.y() + 20);
        const QPoint dragEnd(dragStart.x() + 90, dragStart.y() + 35);
        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, dragStart);
        QTest::mouseMove(win.canvas, dragMid);
        QTest::mouseMove(win.canvas, dragEnd);
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, dragEnd);
        QVERIFY(!stableTabBtn.isNull());
        QVERIFY(snippedImg->x > startX + 40.0);

        auto* fsTabsBtn = win.findChild<QToolButton*>("tabsFullscreenBtn");
        QVERIFY(fsTabsBtn != nullptr);
        QVERIFY(!fsTabsBtn->isVisible());
    }

    void testPdfThumbSidebarScrollRendersFarPages() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath("long25.pdf");
        {
            QPdfWriter writer(pdfPath);
            writer.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&writer);
            for (int pg = 0; pg < 25; ++pg) {
                if (pg > 0) writer.newPage();
                p.fillRect(QRect(0, 0, 1200, 1600), QColor("#FFFFFF"));
                p.fillRect(QRect(120, 120, 700, 700), QColor(pg >= 18 ? "#DC2626" : "#2563EB"));
            }
            p.end();
        }

        SlateMainWindow win;
        win.resize(1200, 780);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        QVERIFY(win.canvas->importPdfNative(pdfPath));
        win.togglePdfSidebar(0);
        QTest::qWait(220);

        auto* thumbList = win.findChild<QListWidget*>("pdfThumbList");
        QVERIFY(thumbList != nullptr && thumbList->count() == 25);

        // Scroll sidebar down to bottom WITHOUT clicking page 24 (canvas currentPageIdx remains 0)
        QCOMPARE(win.canvas->currentPageIdx, 0);
        thumbList->verticalScrollBar()->setValue(thumbList->verticalScrollBar()->maximum());
        QTest::qWait(320);

        // Last page thumbnail MUST be rendered & flagged ready (not left blank placeholder)
        QVERIFY2(thumbList->item(24)->data(Qt::UserRole + 2).toBool(),
                 "Scrolled bottom PDF thumbnail must render without clicking it first");
    }

    void testComprehensiveExportsSizesAndFidelity() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        auto measurePdfPagePt = [](const QString& pdfPath, int pageIdx = 0) -> QSizeF {
            QPdfDocument doc;
            if (doc.load(pdfPath) != QPdfDocument::Error::None || pageIdx >= doc.pageCount()) return {};
            return doc.pagePointSize(pageIdx);
        };

        // 1. Verify exact aspect ratios across 1:1 Square, 16:9 Widescreen, Custom:1200x500, A3, and Infinite PDF exports
        struct SizeCase { QString sz; QString orient; double expectRatio; int pages; };
        const QVector<SizeCase> cases = {
            {"Square", "portrait", 1.0, 2},
            {"16:9", "landscape", 16.0 / 9.0, 2},
            {"4:3", "landscape", 4.0 / 3.0, 1},
            {"Custom:1200x500", "landscape", 1200.0 / 500.0, 2},
            {"A3", "portrait", 1123.0 / 1587.0, 1},
        };
        for (int ci = 0; ci < cases.size(); ++ci) {
            const auto& tc = cases[ci];
            SlateCanvas c(darkTheme());
            c.resize(1000, 700);
            c.layoutMode = "continuous";
            c.pageSize = tc.sz;
            c.pageOrientation = tc.orient;
            c.pageCount = tc.pages;
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->color = "#F8FAFC";
            st->width = 5.0;
            st->points = {{-150, 80, 0.8}, {150, 160, 0.8}};
            c.items.append(st);

            const QString outPdf = dir.filePath(QString("case_%1.pdf").arg(ci));
            QString err;
            SlateExportOptions opts;
            opts.bgColorOverride = "#FFFFFF";
            QVERIFY2(c.exportPdf(outPdf, &err, opts), qPrintable(err));

            QPdfDocument checkDoc;
            QCOMPARE(checkDoc.load(outPdf), QPdfDocument::Error::None);
            QCOMPARE(checkDoc.pageCount(), tc.pages);
            const QSizeF ptSz = measurePdfPagePt(outPdf, 0);
            QVERIFY(ptSz.width() > 50.0 && ptSz.height() > 50.0);
            const double gotRatio = ptSz.width() / ptSz.height();
            QVERIFY2(std::abs(gotRatio - tc.expectRatio) < 0.04,
                     qPrintable(QString("Size %1 ratio mismatch: got %2 (%3x%4) expected %5")
                                    .arg(tc.sz).arg(gotRatio).arg(ptSz.width()).arg(ptSz.height()).arg(tc.expectRatio)));
        }

        // 2. Infinite layout PDF/PNG/SVG export + rotated Image .slate v4 persistence
        SlateCanvas infCanvas(darkTheme());
        infCanvas.resize(900, 600);
        infCanvas.layoutMode = "infinite";
        QImage swatch(120, 60, QImage::Format_ARGB32_Premultiplied);
        swatch.fill(QColor("#3B82F6"));
        QByteArray imgBytes;
        {
            QBuffer buf(&imgBytes);
            buf.open(QIODevice::WriteOnly);
            QVERIFY(swatch.save(&buf, "PNG"));
        }
        auto imgItem = std::make_shared<BoardItem>();
        imgItem->kind = BoardItem::Kind::Image;
        imgItem->x = -60; imgItem->y = -30; imgItem->w = 120; imgItem->h = 60;
        imgItem->rotation = 90.0;
        imgItem->imageBytes = imgBytes;
        imgItem->invalidateGeometry();
        infCanvas.items.append(imgItem);

        auto whiteStroke = std::make_shared<BoardItem>();
        whiteStroke->kind = BoardItem::Kind::Stroke;
        whiteStroke->color = "#F8FAFC";
        whiteStroke->width = 4.0;
        whiteStroke->points = {{-100, -10, 0.7}, {100, 20, 0.7}};
        infCanvas.items.append(whiteStroke);

        const QString rotSlate = dir.filePath("rot_img.slate");
        QVERIFY(saveSlateFile(rotSlate, infCanvas.snapshotState()));
        BoardState reloaded;
        QVERIFY(loadSlateFile(rotSlate, reloaded));
        QCOMPARE(reloaded.items.size(), 2);
        QVERIFY2(std::abs(reloaded.items[0]->rotation - 90.0) < 0.01,
                 ".slate v4 image save must preserve rotation");

        SlateExportOptions lightPrintOpts;
        lightPrintOpts.withBackground = true;
        lightPrintOpts.bgColorOverride = "#FFFFFF";
        lightPrintOpts.adaptInkContrast = true;

        const QString infPdf = dir.filePath("inf.pdf");
        const QString infPng = dir.filePath("inf.png");
        const QString infSvg = dir.filePath("inf.svg");
        QVERIFY(infCanvas.exportPdf(infPdf, nullptr, lightPrintOpts));
        QVERIFY(infCanvas.exportPng(infPng, nullptr, lightPrintOpts));
        QVERIFY(exportSvgFile(infSvg, infCanvas.snapshotState(false), nullptr, lightPrintOpts));

        QImage exportedPng(infPng);
        QVERIFY(!exportedPng.isNull() && exportedPng.width() > 200 && exportedPng.height() > 150);
        // Rotated 90 deg 120x60 image -> tall 60x120 in exported PNG center
        const QColor midCol = exportedPng.pixelColor(exportedPng.width() / 2, exportedPng.height() / 2 - 40);
        QVERIFY2(midCol.blue() > 150, "Rotated image must render upright vertically in PNG export");
    }

    void testFluidityLatencyAndMemoryStress() {
        auto readRssMb = []() -> double {
            QFile f("/proc/self/statm");
            if (!f.open(QIODevice::ReadOnly)) return 0.0;
            const QList<QByteArray> parts = f.readAll().trimmed().split(' ');
            if (parts.size() < 2) return 0.0;
            const double rssPages = parts[1].toDouble();
            return (rssPages * 4096.0) / (1024.0 * 1024.0);
        };

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pdfPath = dir.filePath("stress20.pdf");
        {
            QPdfWriter w(pdfPath);
            w.setPageSize(QPageSize(QPageSize::A4));
            QPainter p(&w);
            for (int pg = 0; pg < 20; ++pg) {
                if (pg > 0) w.newPage();
                p.fillRect(QRect(0, 0, 1200, 1600), QColor("#FFFFFF"));
                p.setPen(QPen(QColor("#1E293B"), 3));
                p.drawRect(QRect(80, 80, 900, 1200));
                p.drawText(QRect(120, 120, 600, 100), Qt::AlignLeft, QString("Stress Page %1").arg(pg + 1));
            }
            p.end();
        }

        SlateMainWindow win;
        win.resize(1280, 800);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        win.prefs["prompt_save_on_close"] = false;

        // 1. Load 20-page PDF + add 600 cubic strokes + 6 hi-res images on Tab 0
        QVERIFY(win.canvas->importPdfNative(pdfPath));
        for (int s = 0; s < 600; ++s) {
            auto st = std::make_shared<BoardItem>();
            st->kind = BoardItem::Kind::Stroke;
            st->color = "#38BDF8";
            st->width = 3.0;
            const double bx = -300.0 + (s % 20) * 30.0;
            const double by = 60.0 + (s / 20) * 24.0;
            for (int k = 0; k < 10; ++k) {
                st->points.append({bx + k * 2.5, by + (k % 2) * 4.0, 0.4 + 0.05 * k, 0.1});
            }
            st->invalidateGeometry();
            win.canvas->items.append(st);
        }
        QImage hiImg(480, 320, QImage::Format_ARGB32_Premultiplied);
        hiImg.fill(QColor("#10B981"));
        QByteArray hiBytes;
        {
            QBuffer buf(&hiBytes);
            buf.open(QIODevice::WriteOnly);
            QVERIFY(hiImg.save(&buf, "PNG"));
        }
        std::shared_ptr<BoardItem> dragImg;
        for (int i = 0; i < 6; ++i) {
            auto im = std::make_shared<BoardItem>();
            im->kind = BoardItem::Kind::Image;
            im->x = -240.0 + (i % 3) * 170.0;
            im->y = 80.0 + (i / 3) * 140.0;
            im->w = 150.0; im->h = 100.0;
            im->imageBytes = hiBytes;
            im->invalidateGeometry();
            win.canvas->items.append(im);
            if (i == 0) dragImg = im;
        }
        win.canvas->repaint();

        // 2. Benchmark 30 frames of interactive rotation + drag over 600 strokes + 20-page PDF
        win.selectTool("select", false);
        win.canvas->selectedIds = {dragImg->id};
        const QPointF centerPt = win.canvas->worldToScreen(dragImg->tightBounds().center());
        const QPointF rotKnob(centerPt.x(), win.canvas->worldToScreen(dragImg->tightBounds().topLeft()).y() - 32.0);
        QElapsedTimer timer;
        timer.start();
        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, rotKnob.toPoint());
        for (int f = 1; f <= 30; ++f) {
            const double ang = f * 0.12;
            const QPoint pt(qRound(centerPt.x() + 90.0 * std::cos(ang)),
                            qRound(centerPt.y() + 90.0 * std::sin(ang)));
            QTest::mouseMove(win.canvas, pt);
            win.canvas->repaint();
        }
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, centerPt.toPoint());
        const qint64 rotMs = timer.elapsed();
        QVERIFY2(!dragImg->cachedImage.isNull(), "Rotate drag must preserve decoded cachedImage (no per-frame PNG re-decode)");
        QVERIFY2(rotMs < 3500, qPrintable(QString("30-frame heavy rotate too slow: %1 ms").arg(rotMs)));

        // 3. Benchmark active stroke & shape rubber-band fluid drawing (warm cache)
        win.selectTool("shape", false);
        timer.restart();
        QTest::mousePress(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(350, 250));
        for (int f = 1; f <= 25; ++f) {
            QTest::mouseMove(win.canvas, QPoint(350 + f * 6, 250 + f * 4));
            win.canvas->repaint();
        }
        QTest::mouseRelease(win.canvas, Qt::LeftButton, Qt::NoModifier, QPoint(500, 350));
        const qint64 shapeMs = timer.elapsed();
        QVERIFY2(shapeMs < 2500, qPrintable(QString("25-frame shape drag too slow: %1 ms").arg(shapeMs)));

        // 4. Multi-tab RSS stress across 8 swaps + closing PDF tab
        const double rssLoaded = readRssMb();
        const int tab1 = win.addNewTab(true);
        const int tab2 = win.addNewTab(true);
        QCOMPARE(win.tabCount(), 3);
        for (int k = 0; k < 6; ++k) {
            QVERIFY(win.switchToTab(k % 3));
            win.canvas->repaint();
        }
        QVERIFY(win.switchToTab(tab1));
        QVERIFY(win.closeTab(0)); // Close heavy 20-page PDF + 600 stroke tab
        QVERIFY(win.switchToTab(tab2 - 1));
        QVERIFY(win.closeTab(1));
        QCOMPARE(win.tabCount(), 1);
        QVERIFY(!win.canvas->hasLivePdfDoc());
        const double rssAfterClose = readRssMb();
        qInfo("Stress metrics: rotate30=%lldms, shape25=%lldms, rssLoaded=%.1fMB, rssAfterClose=%.1fMB",
              rotMs, shapeMs, rssLoaded, rssAfterClose);
        QVERIFY2(rssAfterClose <= rssLoaded + 45.0,
                 qPrintable(QString("Unexpected RSS growth across stress tabs: %1 -> %2 MB")
                                .arg(rssLoaded, 0, 'f', 1).arg(rssAfterClose, 0, 'f', 1)));
    }

private:
    QTemporaryDir testConfigDir_;
};

QTEST_MAIN(SlateNuclearTests)
#include "slate_tests.moc"
