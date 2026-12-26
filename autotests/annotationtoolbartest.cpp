/*
    SPDX-FileCopyrightText: 2020 Simone Gaiarin <simgunz@gmail.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

// clazy:excludeall=qstring-allocations

#include <QTest>

#include <QKeyEvent>
#include <QMenu>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QWidget>

#include <KActionCollection>
#include <KSelectAction>

#include "../core/page.h"
#include "../part/annotationtools.h"
#include "../part/pageview.h"
#include "../part/part.h"
#include "../part/toggleactionmenu.h"
#include "../settings.h"
#include "../shell/okular_main.h"
#include "../shell/shell.h"
#include "../shell/shellutils.h"
#include "closedialoghelper.h"

namespace Okular
{
class PartTest
{
public:
    Okular::Document *partDocument(Okular::Part *part) const
    {
        return part->m_document;
    }
    PageView *pageView(Okular::Part *part) const
    {
        return part->m_pageView;
    }
};
}

class AnnotationToolBarTest : public QObject, public Okular::PartTest
{
    Q_OBJECT

public:
    static void initMain();
    static QTabWidget *tabWidget(Shell *s)
    {
        return s->m_tabWidget;
    }

private Q_SLOTS:
    void initTestCase();
    void init();
    void cleanup();

    void testAnnotationToolBar();
    void testAnnotationToolBar_data();
    void testCompactToolbarTabletClick();
    void testSelectionToolMenu();
    void testMomentaryToolSwitching();
    void testAnnotationToolBarActionsEnabledState();
    void testAnnotationToolBarActionsEnabledState_data();
    void testAnnotationToolBarConfigActionsEnabledState();
    void testAnnotationToolBarConfigActionsEnabledState_data();
    void testFreehandLiveMatchesRelease_data();
    void testFreehandLiveMatchesRelease();

private:
    bool simulateAddPopupAnnotation(Okular::Part *part, int mouseX, int mouseY);
};

Shell *findShell(Shell *ignore = nullptr)
{
    const QWidgetList wList = QApplication::topLevelWidgets();
    for (QWidget *widget : wList) {
        Shell *s = qobject_cast<Shell *>(widget);
        if (s && s != ignore) {
            return s;
        }
    }
    return nullptr;
}

void AnnotationToolBarTest::initMain()
{
    // Ensure consistent configs/caches and Default UI
    QTemporaryDir homeDir;
    Q_ASSERT(homeDir.isValid());
    QByteArray homePath = QFile::encodeName(homeDir.path());
    qputenv("USERPROFILE", homePath);
    qputenv("HOME", homePath);
    qputenv("XDG_DATA_HOME", QByteArray(homePath + "/.local"));
    qputenv("XDG_CONFIG_HOME", QByteArray(homePath + "/.kde-unit-test/xdg/config"));
}

void AnnotationToolBarTest::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    // Don't pollute people's okular settings
    Okular::Settings::instance(QStringLiteral("annotationtoolbartest"));
}

void AnnotationToolBarTest::init()
{
    // Default settings for every test
    Okular::Settings::self()->setDefaults();
}

void AnnotationToolBarTest::cleanup()
{
    Shell *s;
    while ((s = findShell())) {
        delete s;
    }
}

bool AnnotationToolBarTest::simulateAddPopupAnnotation(Okular::Part *part, int mouseX, int mouseY)
{
    int annotationCount = partDocument(part)->page(0)->annotations().size();
    QTest::mouseMove(pageView(part)->viewport(), QPoint(mouseX, mouseY));
    QTest::mouseClick(pageView(part)->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(mouseX, mouseY));
    bool annotationAdded = partDocument(part)->page(0)->annotations().size() == annotationCount + 1;
    return annotationAdded;
}

void AnnotationToolBarTest::testFreehandLiveMatchesRelease_data()
{
    QTest::addColumn<QList<QPointF>>("samples");

    QTest::newRow("straight-line") << QList<QPointF> {QPointF(30, 128), QPointF(226, 128)};
    QTest::newRow("tight-curve") << QList<QPointF> {QPointF(35, 190), QPointF(65, 150), QPointF(95, 190), QPointF(125, 150), QPointF(155, 190)};
    QTest::newRow("circle") << QList<QPointF> {QPointF(128, 44), QPointF(167, 55), QPointF(193, 84), QPointF(202, 123), QPointF(190, 163), QPointF(160, 192), QPointF(120, 201),
                                               QPointF(81, 188), QPointF(55, 158), QPointF(46, 118), QPointF(59, 79), QPointF(88, 53), QPointF(128, 44)};
    QTest::newRow("loop") << QList<QPointF> {QPointF(34, 132), QPointF(70, 84), QPointF(123, 72), QPointF(174, 98), QPointF(208, 139), QPointF(171, 174), QPointF(122, 155), QPointF(91, 118),
                                             QPointF(133, 93), QPointF(181, 115), QPointF(216, 156)};
    QTest::newRow("letter-m") << QList<QPointF> {QPointF(36, 206), QPointF(36, 52), QPointF(92, 135), QPointF(148, 52), QPointF(148, 206)};
    QTest::newRow("handwriting") << QList<QPointF> {QPointF(22, 132), QPointF(43, 110), QPointF(63, 153), QPointF(84, 91), QPointF(108, 141), QPointF(132, 110), QPointF(156, 156), QPointF(181, 105), QPointF(211, 132)};
}

void AnnotationToolBarTest::testFreehandLiveMatchesRelease()
{
    QFETCH(QList<QPointF>, samples);

    const QPen pen(QColor(Qt::magenta), 9.0);
    LiveStroke liveStroke;
    QList<Okular::NormalizedPoint> normalizedPoints;
    QList<qreal> segmentWidths;
    QList<QPainterPath> outlines;
    normalizedPoints.reserve(samples.size());
    segmentWidths.reserve(samples.size() - 1);
    outlines.reserve(samples.size() - 1);

    for (const QPointF &sample : samples) {
        normalizedPoints.append(Okular::NormalizedPoint(sample.x(), sample.y()));
    }
    for (int index = 1; index < samples.size(); ++index) {
        liveStroke.addSegment(samples[index - 1], samples[index], pen);
        segmentWidths.append(pen.widthF());
        outlines.append(FreehandStrokeGeometry::segmentOutline(samples[index - 1], samples[index], pen.widthF()));
    }

    const SmoothPath releasePath(normalizedPoints, segmentWidths, 1.0, pen);
    QImage liveImage(256, 256, QImage::Format_ARGB32_Premultiplied);
    QImage releaseImage(256, 256, QImage::Format_ARGB32_Premultiplied);
    liveImage.fill(Qt::transparent);
    releaseImage.fill(Qt::transparent);

    QPainter livePainter(&liveImage);
    liveStroke.paint(&livePainter, liveImage.rect());
    livePainter.end();
    QPainter releasePainter(&releaseImage);
    releasePath.paint(&releasePainter, 1.0, 1.0);
    releasePainter.end();

    QCOMPARE(liveImage, releaseImage);

    const QByteArray pdfAppearance = FreehandStrokeGeometry::pdfAppearance(outlines, pen.color());
    QVERIFY(pdfAppearance.contains(" rg\n"));
    QVERIFY(pdfAppearance.contains(" m\n"));
    QVERIFY(pdfAppearance.contains(" l\n"));
    QVERIFY(pdfAppearance.contains(" c\n"));
    QVERIFY(pdfAppearance.contains("h\nf\n"));
    QVERIFY(!pdfAppearance.contains(" S\n"));
}

void AnnotationToolBarTest::testAnnotationToolBar()
{
    // Using tabs we test that the annotation toolbar works on each Okular::Part
    Okular::Settings::self()->setShellOpenFileInTabs(true);

    const QStringList paths = {QStringLiteral(KDESRCDIR "data/file1.pdf"), QStringLiteral(KDESRCDIR "data/file2.pdf")};
    QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());

    Okular::Status status = Okular::main(paths, serializedOptions);
    QCOMPARE(status, Okular::Success);
    Shell *s = findShell();
    QVERIFY(s);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create a window on this platform, skipping some gui tests");
    }

    QVERIFY(QTest::qWaitForWindowExposed(s));
    QFETCH(int, tabIndex);
    s->m_tabWidget->tabBar()->setCurrentIndex(tabIndex);
    Okular::Part *part = dynamic_cast<Okular::Part *>(s->m_tabs[tabIndex].part);
    QVERIFY(part);

    QToolBar *annToolBar = s->findChild<QToolBar *>(QStringLiteral("annotationToolBar"));
    QVERIFY(annToolBar);

    // Check config action default enabled states
    QAction *aQuickTools = part->actionCollection()->action(QStringLiteral("annotation_favorites"));
    QAction *aAddToQuickTools = part->actionCollection()->action(QStringLiteral("annotation_bookmark"));
    QAction *aAdvancedSettings = part->actionCollection()->action(QStringLiteral("annotation_settings_advanced"));
    QAction *aContinuousMode = part->actionCollection()->action(QStringLiteral("annotation_settings_pin"));
    QVERIFY(aQuickTools->isEnabled());
    QVERIFY(!aAddToQuickTools->isEnabled());
    QVERIFY(!aAdvancedSettings->isEnabled());
    QVERIFY(aContinuousMode->isEnabled());

    // Ensure that the 'Quick Annotations' action is correctly populated
    // (at least the 'Configure Annotations...' action must be present)
    QVERIFY(!aQuickTools->menu()->actions().isEmpty());

    // Test annotation toolbar visibility triggers
    QAction *toggleAnnotationToolBar = part->actionCollection()->action(QStringLiteral("mouse_toggle_annotate"));
    QAction *aHideToolBar = part->actionCollection()->action(QStringLiteral("hide_annotation_toolbar"));
    QVERIFY(toggleAnnotationToolBar);
    QVERIFY(aHideToolBar);
    toggleAnnotationToolBar->setChecked(false);
    QTRY_VERIFY(!annToolBar->isVisible());
    toggleAnnotationToolBar->trigger();
    QTRY_VERIFY2(annToolBar->isVisible(), "Annotation action failed to show.");
    toggleAnnotationToolBar->trigger();
    QTRY_VERIFY2(!annToolBar->isVisible(), "Annotation action failed to hide.");

    toggleAnnotationToolBar->setChecked(true);
    QTRY_VERIFY(annToolBar->isVisible());
    aHideToolBar->trigger();
    QTRY_VERIFY2(!annToolBar->isVisible(), "Hide toolbar action failed to hide.");

    toggleAnnotationToolBar->setChecked(false);
    QTRY_VERIFY(!annToolBar->isVisible());
    QTest::keyClick(part->widget(), Qt::Key_1, Qt::AltModifier);
    QTRY_VERIFY2(annToolBar->isVisible(), "ToolBar not shown when triggering annotation using shortcut.");
    toggleAnnotationToolBar->setChecked(false);
    QTRY_VERIFY(!annToolBar->isVisible());
    QTest::keyClick(part->widget(), Qt::Key_3);
    QTRY_VERIFY2(!annToolBar->isVisible(), "ToolBar shown when triggering quick annotation using shortcut.");

    // set mouse mode to browse before starting the tests on the annotation actions
    QAction *aMouseNormal = part->actionCollection()->action(QStringLiteral("mouse_drag"));
    QVERIFY(aMouseNormal);
    aMouseNormal->trigger();
    QTRY_COMPARE(Okular::Settings::mouseMode(), static_cast<int>(Okular::Settings::EnumMouseMode::Browse));

    // Click an annotation action to enable it
    QAction *aPopupNote = part->actionCollection()->action(QStringLiteral("annotation_popup_note"));
    QVERIFY(aPopupNote);
    aPopupNote->trigger();
    int mouseX = 350;
    int mouseY = 100;
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    QTRY_COMPARE(aMouseNormal->isChecked(), false);

    // Click again the same annotation action to disable it
    aPopupNote->trigger();
    mouseY = 150;
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), false);
    QTRY_COMPARE(aMouseNormal->isChecked(), true);

    // Trigger the action using a shortcut
    QTest::keyClick(part->widget(), Qt::Key_7, Qt::AltModifier);
    mouseY = 200;
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    QTRY_COMPARE(aMouseNormal->isChecked(), false);

    // Click Esc to disable all annotations
    QTest::keyClick(pageView(part), Qt::Key_Escape);
    mouseY = 250;
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), false);
    QTRY_COMPARE(aMouseNormal->isChecked(), true);

    // Trigger the action using a quick annotation shortcut
    QTest::keyClick(part->widget(), Qt::Key_6);
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    QTRY_COMPARE(aMouseNormal->isChecked(), false);

    // Test pin/continuous mode action
    QVERIFY(aContinuousMode->isEnabled());
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    aContinuousMode->trigger();
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), false);

    // Test adding a tool to the quick tool list using the bookmark action
    QScopedPointer<TestingUtils::CloseDialogHelper> closeDialogHelper;
    closeDialogHelper.reset(new TestingUtils::CloseDialogHelper(QDialogButtonBox::Ok));
    aPopupNote->trigger();
    QVERIFY(aPopupNote->isChecked());
    int quickActionCount = aQuickTools->menu()->actions().size();
    aAddToQuickTools->trigger();
    QTRY_COMPARE(aQuickTools->menu()->actions().size(), quickActionCount + 1);
    // Trigger the quick tool that was just added
    aQuickTools->menu()->actions().at(6)->trigger();
    QCOMPARE(simulateAddPopupAnnotation(part, mouseX, mouseY), true);
}

void AnnotationToolBarTest::testAnnotationToolBar_data()
{
    QTest::addColumn<int>("tabIndex");
    QTest::addRow("first tab") << 0;
    QTest::addRow("second tab") << 1;
}

void AnnotationToolBarTest::testSelectionToolMenu()
{
    const QStringList paths = {QStringLiteral(KDESRCDIR "data/file1.pdf")};
    const QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());
    QCOMPARE(Okular::main(paths, serializedOptions), Okular::Success);

    Shell *shell = findShell();
    QVERIFY(shell);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create a window on this platform, skipping some gui tests");
    }
    QVERIFY(QTest::qWaitForWindowExposed(shell));

    auto *part = dynamic_cast<Okular::Part *>(shell->m_tabs.constFirst().part);
    QVERIFY(part);
    PageView *view = pageView(part);
    QToolBar *drawingToolBar = view->findChild<QToolBar *>(QStringLiteral("drawingToolBar"));
    QVERIFY(drawingToolBar);

    KActionCollection *actions = part->actionCollection();
    QAction *select = actions->action(QStringLiteral("drawing_select"));
    QAction *annotationOnlySelect = actions->action(QStringLiteral("drawing_annotation_select"));
    QVERIFY(select);
    QVERIFY(annotationOnlySelect);

    QMenu *selectionMenu = nullptr;
    for (QToolButton *button : drawingToolBar->findChildren<QToolButton *>()) {
        if (button->menu() && button->menu()->actions().contains(select)) {
            selectionMenu = button->menu();
            break;
        }
    }
    QVERIFY(selectionMenu);
    QVERIFY(selectionMenu->actions().contains(annotationOnlySelect));

    bool menuShown = false;
    connect(selectionMenu, &QMenu::aboutToShow, selectionMenu, [&] {
        menuShown = true;
        QTimer::singleShot(0, selectionMenu, &QMenu::close);
    });
    select->trigger();
    select->trigger();
    QVERIFY(menuShown);

    annotationOnlySelect->trigger();
    QVERIFY(annotationOnlySelect->isChecked());
}

void AnnotationToolBarTest::testCompactToolbarTabletClick()
{
    const QStringList paths = {QStringLiteral(KDESRCDIR "data/file1.pdf")};
    const QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());
    QCOMPARE(Okular::main(paths, serializedOptions), Okular::Success);

    Shell *shell = findShell();
    QVERIFY(shell);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create windows on this platform, skipping some gui tests");
    }
    QVERIFY(QTest::qWaitForWindowExposed(shell));

    auto *part = dynamic_cast<Okular::Part *>(shell->m_tabs.constFirst().part);
    QVERIFY(part);
    PageView *view = pageView(part);
    QVERIFY(view);

    auto *drawingToolBar = view->findChild<QToolBar *>(QStringLiteral("drawingToolBar"));
    QVERIFY(drawingToolBar);
    auto *compactView = view->findChild<QWidget *>(QStringLiteral("drawingToolBarCompactView"));
    auto *compactModeButton = view->findChild<QToolButton *>(QStringLiteral("drawingToolBarCompactModeToggle"));
    QVERIFY(compactView);
    QVERIFY(compactModeButton);

    QAction *compactMode = drawingToolBar->actions().constLast();
    QVERIFY(compactMode);
    compactMode->setChecked(true);
    QTRY_VERIFY(compactView->isVisible());

    QPointingDevice pointingDevice(QStringLiteral("test stylus"),
                                   42,
                                   QInputDevice::DeviceType::Stylus,
                                   QPointingDevice::PointerType::Pen,
                                   QInputDevice::Capability::All,
                                   3,
                                   3);
    const auto tabletClick = [&pointingDevice](QToolButton *button) {
        const QPointF localPosition(button->rect().center());
        const QPointF globalPosition(button->mapToGlobal(button->rect().center()));
        QTabletEvent press(QEvent::TabletPress,
                           &pointingDevice,
                           localPosition,
                           globalPosition,
                           1.0,
                           0,
                           0,
                           1.0,
                           1.0,
                           0,
                           Qt::NoModifier,
                           Qt::LeftButton,
                           Qt::LeftButton);
        QApplication::sendEvent(button, &press);
        QVERIFY(button->isDown());
        QTabletEvent release(QEvent::TabletRelease,
                             &pointingDevice,
                             localPosition,
                             globalPosition,
                             0.0,
                             0,
                             0,
                             1.0,
                             1.0,
                             0,
                             Qt::NoModifier,
                             Qt::LeftButton,
                             Qt::NoButton);
        QApplication::sendEvent(button, &release);
    };

    tabletClick(compactModeButton);
    QTRY_VERIFY(!compactMode->isChecked());
    QTRY_VERIFY(!compactView->isVisible());
}

void AnnotationToolBarTest::testMomentaryToolSwitching()
{
    const QStringList paths = {QStringLiteral(KDESRCDIR "data/file1.pdf")};
    const QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());
    QCOMPARE(Okular::main(paths, serializedOptions), Okular::Success);

    Shell *shell = findShell();
    QVERIFY(shell);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create a window on this platform, skipping some gui tests");
    }
    QVERIFY(QTest::qWaitForWindowExposed(shell));

    auto *part = dynamic_cast<Okular::Part *>(shell->m_tabs.constFirst().part);
    QVERIFY(part);
    PageView *view = pageView(part);
    QVERIFY(view);
    view->setFocus();
    QTRY_VERIFY(view->hasFocus());

    KActionCollection *actions = part->actionCollection();
    QAction *pen = actions->action(QStringLiteral("annotation_freehand_line"));
    QAction *highlighter = actions->action(QStringLiteral("annotation_highlighter"));
    QAction *eraser = actions->action(QStringLiteral("drawing_eraser"));
    QAction *pan = actions->action(QStringLiteral("drawing_browse"));
    QToolBar *drawingToolBar = view->findChild<QToolBar *>(QStringLiteral("drawingToolBar"));
    QVERIFY(pen);
    QVERIFY(highlighter);
    QVERIFY(eraser);
    QVERIFY(pan);
    QVERIFY(drawingToolBar);
    QAction *compactMode = drawingToolBar->actions().constLast();

    pen->trigger();
    QTest::keyClick(view->viewport(), Qt::Key_Space);
    QVERIFY(pan->isChecked());
    QVERIFY(!pen->isChecked());

    pen->trigger();
    QTest::keyPress(view->viewport(), Qt::Key_Space);
    QTest::qWait(250);
    QVERIFY(pan->isChecked());
    QTest::keyPress(view->viewport(), Qt::Key_Space);
    QTest::keyRelease(view->viewport(), Qt::Key_Space);
    QVERIFY(pen->isChecked());

    QTest::keyPress(view->viewport(), Qt::Key_Space);
    QTest::qWait(250);
    QVERIFY(pan->isChecked());
    highlighter->trigger();
    QTest::keyRelease(view->viewport(), Qt::Key_Space);
    QVERIFY(highlighter->isChecked());

    compactMode->trigger();
    QVERIFY(compactMode->isChecked());
    highlighter->trigger();
    QTest::keyClick(view->viewport(), Qt::Key_Space);
    QVERIFY(pan->isChecked());
    QVERIFY(!highlighter->isChecked());

    highlighter->trigger();
    QTest::keyPress(view->viewport(), Qt::Key_Space);
    QTest::qWait(250);
    QVERIFY(pan->isChecked());
    QTest::keyRelease(view->viewport(), Qt::Key_Space);
    QVERIFY(highlighter->isChecked());

    QTest::keyClick(view->viewport(), Qt::Key_E);
    QVERIFY(eraser->isChecked());
    QVERIFY(!highlighter->isChecked());

    highlighter->trigger();
    QTest::keyPress(view->viewport(), Qt::Key_E);
    QTest::qWait(250);
    QVERIFY(eraser->isChecked());
    QTest::keyRelease(view->viewport(), Qt::Key_E);
    QVERIFY(highlighter->isChecked());

    compactMode->trigger();
    QVERIFY(!compactMode->isChecked());
    pen->trigger();
    QTest::keyPress(view->viewport(), Qt::Key_Space);
    QTest::keyPress(view->viewport(), Qt::Key_E);
    QVERIFY(eraser->isChecked());
    QKeyEvent repeatPress(QEvent::KeyPress, Qt::Key_E, Qt::NoModifier, QString(), true, 1);
    QApplication::sendEvent(view->viewport(), &repeatPress);
    QVERIFY(eraser->isChecked());
    QTest::keyRelease(view->viewport(), Qt::Key_E);
    QVERIFY(pan->isChecked());
    QTest::keyRelease(view->viewport(), Qt::Key_Space);
    QVERIFY(pen->isChecked());
    QTest::keyClick(shell, Qt::Key_E);
    QVERIFY(eraser->isChecked());
}

void AnnotationToolBarTest::testAnnotationToolBarActionsEnabledState()
{
    QFETCH(QString, document);

    const QStringList paths = {document};
    QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());

    Okular::Status status = Okular::main(paths, serializedOptions);
    QCOMPARE(status, Okular::Success);
    Shell *s = findShell();
    QVERIFY(s);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create a window on this platform, skipping some gui tests");
    }

    QVERIFY(QTest::qWaitForWindowExposed(s));

    Okular::Part *part = s->findChild<Okular::Part *>();
    QVERIFY(part);

    KActionCollection *ac = part->actionCollection();
    QAction *aQuickTools = ac->action(QStringLiteral("annotation_favorites"));
    QAction *aHighlighter = ac->action(QStringLiteral("annotation_highlighter"));
    QAction *aUnderline = ac->action(QStringLiteral("annotation_underline"));
    QAction *aSquiggle = ac->action(QStringLiteral("annotation_squiggle"));
    QAction *aStrikeout = ac->action(QStringLiteral("annotation_strike_out"));
    QAction *aTypewriter = ac->action(QStringLiteral("annotation_typewriter"));
    QAction *aInlineNote = ac->action(QStringLiteral("annotation_inline_note"));
    QAction *aPopupNote = ac->action(QStringLiteral("annotation_popup_note"));
    QAction *aFreehandLine = ac->action(QStringLiteral("annotation_freehand_line"));
    QAction *aGeomShapes = ac->action(QStringLiteral("annotation_geometrical_shape"));
    QAction *aStamp = ac->action(QStringLiteral("annotation_stamp"));

    QFETCH(bool, aQuickToolsEnabled);
    QFETCH(bool, aHighlighterEnabled);
    QFETCH(bool, aUnderlineEnabled);
    QFETCH(bool, aSquiggleEnabled);
    QFETCH(bool, aStrikeoutEnabled);
    QFETCH(bool, aTypewriterEnabled);
    QFETCH(bool, aInlineNoteEnabled);
    QFETCH(bool, aPopupNoteEnabled);
    QFETCH(bool, aFreehandLineEnabled);
    QFETCH(bool, aGeomShapesEnabled);
    QFETCH(bool, aStampEnabled);

    QCOMPARE(aQuickTools->isEnabled(), aQuickToolsEnabled);
    QCOMPARE(aHighlighter->isEnabled(), aHighlighterEnabled);
    QCOMPARE(aUnderline->isEnabled(), aUnderlineEnabled);
    QCOMPARE(aSquiggle->isEnabled(), aSquiggleEnabled);
    QCOMPARE(aStrikeout->isEnabled(), aStrikeoutEnabled);
    QCOMPARE(aTypewriter->isEnabled(), aTypewriterEnabled);
    QCOMPARE(aInlineNote->isEnabled(), aInlineNoteEnabled);
    QCOMPARE(aPopupNote->isEnabled(), aPopupNoteEnabled);
    QCOMPARE(aFreehandLine->isEnabled(), aFreehandLineEnabled);
    QCOMPARE(aGeomShapes->isEnabled(), aGeomShapesEnabled);
    QCOMPARE(aStamp->isEnabled(), aStampEnabled);

    // trigger a reparsing of the tools to ensure that the enabled/disabled state is not changed (bug: 424296)
    QAction *aMouseTextSelect = ac->action(QStringLiteral("mouse_textselect"));
    QAction *aMouseNormal = ac->action(QStringLiteral("mouse_drag"));
    aMouseTextSelect->trigger();
    aMouseNormal->trigger();

    QCOMPARE(aQuickTools->isEnabled(), aQuickToolsEnabled);
    QCOMPARE(aHighlighter->isEnabled(), aHighlighterEnabled);
    QCOMPARE(aUnderline->isEnabled(), aUnderlineEnabled);
    QCOMPARE(aSquiggle->isEnabled(), aSquiggleEnabled);
    QCOMPARE(aStrikeout->isEnabled(), aStrikeoutEnabled);
    QCOMPARE(aTypewriter->isEnabled(), aTypewriterEnabled);
    QCOMPARE(aInlineNote->isEnabled(), aInlineNoteEnabled);
    QCOMPARE(aPopupNote->isEnabled(), aPopupNoteEnabled);
    QCOMPARE(aFreehandLine->isEnabled(), aFreehandLineEnabled);
    QCOMPARE(aGeomShapes->isEnabled(), aGeomShapesEnabled);
    QCOMPARE(aStamp->isEnabled(), aStampEnabled);
}

void AnnotationToolBarTest::testAnnotationToolBarActionsEnabledState_data()
{
    QTest::addColumn<QString>("document");
    QTest::addColumn<bool>("aQuickToolsEnabled");
    QTest::addColumn<bool>("aHighlighterEnabled");
    QTest::addColumn<bool>("aUnderlineEnabled");
    QTest::addColumn<bool>("aSquiggleEnabled");
    QTest::addColumn<bool>("aStrikeoutEnabled");
    QTest::addColumn<bool>("aTypewriterEnabled");
    QTest::addColumn<bool>("aInlineNoteEnabled");
    QTest::addColumn<bool>("aPopupNoteEnabled");
    QTest::addColumn<bool>("aFreehandLineEnabled");
    QTest::addColumn<bool>("aGeomShapesEnabled");
    QTest::addColumn<bool>("aStampEnabled");

    QTest::addRow("pdf") << QStringLiteral(KDESRCDIR "data/file1.pdf") << true << true << true << true << true << true << true << true << true << true << true;
    QTest::addRow("protected-pdf") << QStringLiteral(KDESRCDIR "data/protected.pdf") << false << false << false << false << false << false << false << false << false << false << false;
    QTest::addRow("image") << QStringLiteral(KDESRCDIR "data/potato.jpg") << true << false << false << false << false << true << true << true << true << true << true;
}

void AnnotationToolBarTest::testAnnotationToolBarConfigActionsEnabledState()
{
    const QStringList paths = {QStringLiteral(KDESRCDIR "data/file1.pdf")};
    QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());

    Okular::Status status = Okular::main(paths, serializedOptions);
    QCOMPARE(status, Okular::Success);
    Shell *s = findShell();
    QVERIFY(s);
    if (qgetenv("KDECI_CANNOT_CREATE_WINDOWS") == "1") {
        QSKIP("KDE CI can't create a window on this platform, skipping some gui tests");
    }

    QVERIFY(QTest::qWaitForWindowExposed(s));

    Okular::Part *part = s->findChild<Okular::Part *>();
    QVERIFY(part);

    KActionCollection *ac = part->actionCollection();
    QAction *aWidth = ac->action(QStringLiteral("annotation_settings_width"));
    QAction *aColor = ac->action(QStringLiteral("annotation_settings_color"));
    QAction *aInnerColor = ac->action(QStringLiteral("annotation_settings_inner_color"));
    QAction *aOpacity = ac->action(QStringLiteral("annotation_settings_opacity"));
    QAction *aFont = ac->action(QStringLiteral("annotation_settings_font"));

    QFETCH(QString, annotationActionName);
    QFETCH(bool, widthEnabled);
    QFETCH(bool, colorEnabled);
    QFETCH(bool, innerColorEnabled);
    QFETCH(bool, opacityEnabled);
    QFETCH(bool, fontEnabled);

    QAction *annotationAction = ac->action(annotationActionName);
    annotationAction->trigger();

    QCOMPARE(aWidth->isEnabled(), widthEnabled);
    QCOMPARE(aColor->isEnabled(), colorEnabled);
    QCOMPARE(aInnerColor->isEnabled(), innerColorEnabled);
    QCOMPARE(aOpacity->isEnabled(), opacityEnabled);
    QCOMPARE(aFont->isEnabled(), fontEnabled);
}

void AnnotationToolBarTest::testAnnotationToolBarConfigActionsEnabledState_data()
{
    QTest::addColumn<QString>("annotationActionName");
    QTest::addColumn<bool>("widthEnabled");
    QTest::addColumn<bool>("colorEnabled");
    QTest::addColumn<bool>("innerColorEnabled");
    QTest::addColumn<bool>("opacityEnabled");
    QTest::addColumn<bool>("fontEnabled");

    QTest::addRow("annotation_highlighter") << QStringLiteral("annotation_highlighter") << false << true << false << true << false;
    QTest::addRow("annotation_underline") << QStringLiteral("annotation_underline") << false << true << false << true << false;
    QTest::addRow("annotation_squiggle") << QStringLiteral("annotation_squiggle") << false << true << false << true << false;
    QTest::addRow("annotation_strike_out") << QStringLiteral("annotation_strike_out") << false << true << false << true << false;
    QTest::addRow("annotation_typewriter") << QStringLiteral("annotation_typewriter") << false << true << false << true << true;
    QTest::addRow("annotation_inline_note") << QStringLiteral("annotation_inline_note") << false << true << false << true << true;
    QTest::addRow("annotation_popup_note") << QStringLiteral("annotation_popup_note") << false << true << false << true << false;
    QTest::addRow("annotation_freehand_line") << QStringLiteral("annotation_freehand_line") << true << true << false << true << false;
    QTest::addRow("annotation_line") << QStringLiteral("annotation_straight_line") << true << true << false << true << false;
    QTest::addRow("annotation_rectangle") << QStringLiteral("annotation_rectangle") << true << true << true << true << false;
}

QTEST_MAIN(AnnotationToolBarTest)
#include "annotationtoolbartest.moc"
