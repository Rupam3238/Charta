/*
    SPDX-FileCopyrightText: 2005 Enrico Ros <eros.kde@email.it>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef _OKULAR_PAGEVIEWANNOTATOR_H_
#define _OKULAR_PAGEVIEWANNOTATOR_H_

#include <QObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QColor>
#include <qdom.h>

#include <memory>
#include <vector>

#include <KActionCollection>

#include "annotationtools.h"
#include "core/annotations.h"
#include "pageviewutils.h"
#include "signaturepartutils.h"

class QKeyEvent;
class QMouseEvent;
class QPainter;
class AnnotationActionHandler;

namespace Okular
{
class Document;
}

// engines are defined and implemented in the cpp
class AnnotatorEngine;
class AnnotationTools;
class PageView;

/**
 * @short PageView object devoted to annotation creation/handling.
 *
 * PageViewAnnotator is the okular class used for visually creating annotations.
 * It uses internal 'engines' for interacting with user events and attaches
 * the newly created annotation to the document when the creation is complete.
 * In the meanwhile all PageView events (actually mouse/paint ones) are routed
 * to this class that performs a rough visual representation of what the
 * annotation will become when finished.
 *
 * m_builtinToolsDefinition is a AnnotationTools object that wraps a DOM object that
 * contains Annotations/Engine association for the items placed in the toolbar.
 * The XML is parsed after selecting a toolbar item, in which case an Ann is
 * initialized with the values in the XML and an engine is created to handle
 * that annotation. m_builtinToolsDefinition is created in reparseConfig according to
 * user configuration. m_builtinToolsDefinition is updated (and saved to disk) (1) each
 * time a property of an annotation (color, font, etc) is changed by the user,
 * and (2) each time a "quick annotation" is selected, in which case the properties
 * of the selected quick annotation are written over those of the corresponding
 * builtin tool
 */
class PageViewAnnotator : public QObject
{
    Q_OBJECT
public:
    static const int STAMP_TOOL_ID;

    PageViewAnnotator(PageView *parent, Okular::Document *storage);
    ~PageViewAnnotator() override;

    // methods used when creating the annotation
    // @return Is a tool currently selected?
    bool active() const;
    void setEraserMode(bool enabled);
    bool eraserMode() const;
    void setEraserWidth(double width);
    double eraserWidth() const;
    void setAnnotationSelectionMode(bool enabled);
    void setAnnotationSelectionMode(bool enabled, bool lassoMode, bool annotationOnly = false);
    bool beginTemporarySelectionTool();
    bool beginTemporaryEraserTool();
    void endTemporaryTool();
    bool usesRightButtonForTemporaryEraser() const;
    // @return Are we currently annotating (using the selected tool)?
    bool annotating() const;

    void setSignatureMode(bool enabled);
    bool signatureMode() const;

    void startSigning(SignaturePartUtils::SigningInformation *info);

    // returns the preferred cursor for the current tool. call this only
    // if active() == true
    QCursor cursor() const;

    QRect routeMouseEvent(QMouseEvent *event, PageViewItem *item);
    QRect routeTabletEvent(QTabletEvent *event, PageViewItem *item, const QPoint localOriginInGlobal);
    QRect performRouteMouseOrTabletEvent(const AnnotatorEngine::EventType eventType, const AnnotatorEngine::Button button, const AnnotatorEngine::Modifiers modifiers, const QPointF pos, PageViewItem *item);
    bool routeKeyEvent(QKeyEvent *event);
    bool routePaints(const QRect wantedRect) const;
    void routePaint(QPainter *painter, const QRect paintRect);
    void cancelPendingFreehandHandoff();
    void pendingFreehandPixmapChanged(int pageNumber, quint64 revision);
    void resetPageViewItems();

    void reparseConfig();

    static QString defaultToolName(const QDomElement &toolElement);
    static QPixmap makeToolPixmap(const QDomElement &toolElement);

    // methods related to the annotation actions
    void setupActions(KActionCollection *ac);
    // setup those actions that first require the GUI is fully created
    void setupActionsPostGUIActivated();
    // @return Is continuous mode active (pin annotation)?
    bool continuousMode();
    /**
     * State of constrain ratio and angle action.
     * While annotating, this value is XOR-ed with the Shift modifier.
     */
    bool constrainRatioAndAngleActive();
    // enable/disable the annotation actions
    void setToolsEnabled(bool enabled);
    // enable/disable the text-selection annotation actions
    void setTextToolsEnabled(bool enabled);

    // selects the active tool
    void selectBuiltinTool(int toolId);
    // selects a stamp tool and sets the stamp symbol
    void selectStampTool(const QString &stampSymbol);
    // selects the active quick tool
    void selectQuickTool(int toolId);
    // selects the last used tool
    void selectLastTool();
    // deselects the tool and uncheck all the annotation actions
    void detachAnnotation();

    // returns the builtin annotation tool with the given Id
    QDomElement builtinTool(int toolId);
    // returns the quick annotation tool with the given Id
    QDomElement quickTool(int toolId);
    // returns the annotation element of the currently active tool
    QDomElement currentAnnotationElement();
    // Returns true if the currently active annotation tool supports color cycling
    bool annotationToolSupportsColor() const;

    // methods that write the properties
    void setAnnotationWidth(double width);
    void setDrawingToolWidthPixels(double width);
    void setAnnotationColor(const QColor &color);
    void setAnnotationInnerColor(const QColor &color);
    void setAnnotationOpacity(double opacity);
    void setAnnotationLineStyle(bool dashed);
    void setAnnotationFont(const QFont &font);
    bool showAnnotationSettings(const QList<Okular::Annotation *> &annotations, int pageNumber, QWidget *anchorWidget);

public Q_SLOTS:
    void setContinuousMode(bool enabled);
    /**
     * State of constrain ratio and angle action.
     * While annotating, this value is XOR-ed with the Shift modifier.
     */
    void setConstrainRatioAndAngle(bool enabled);
    void addToQuickAnnotations();
    void slotAdvancedSettings();

Q_SIGNALS:
    /**
     * This signal is emitted whenever an annotation tool is activated or all the tools get deactivated
     */
    void toolActive(bool active);
    /**
     * Emitted when the current annotation color changes (e.g. via color-cycle shortcut)
     */
    void annotationColorChanged(const QColor &color);
    /**
     * Requests opening of a newly signed file
     * \param filePath path to signed file
     * \param pageNumber page to show (1-indexed)
     */
    void requestOpenNewlySignedFile(const QString &filePath, int pageNumber);

private:
    struct PendingFreehandHandoff {
        std::unique_ptr<SmoothPath> path;
        PageViewItem *item = nullptr;
        QRect rect;
        int pageNumber = -1;
        quint64 annotationGeneration = 0;
        quint64 id = 0;
        QTimer *timeout = nullptr;
    };

    bool eventFilter(QObject *watched, QEvent *event) override;
    void startTypewriterTextEdit(Okular::TextAnnotation *annotation, PageViewItem *pageViewItem);
    void finishTypewriterTextEdit();
    void endTemporaryEraser(bool cancel);
    void reparseBuiltinToolsConfig();
    void reparseQuickToolsConfig();
    // save the builtin annotation tools to Okular settings
    void saveBuiltinAnnotationTools();
    // selects the active tool
    void selectTool(AnnotationTools *toolsDefinition, int toolId);
    // returns the engine QDomElement of the the currently active tool
    QDomElement currentEngineElement();

    // global class pointers
    Okular::Document *m_document;
    PageView *m_pageView;
    AnnotationActionHandler *m_actionHandler;
    AnnotatorEngine *m_engine;
    AnnotationTools *m_builtinToolsDefinition;
    AnnotationTools *m_quickToolsDefinition;
    bool m_continuousMode;
    bool m_constrainRatioAndAngle;
    bool m_signatureMode;
    double m_eraserWidth = 20.0;

    // creation related variables
    AnnotationTools *m_lastToolsDefinition;
    int m_lastToolId;
    QRect m_lastDrawnRect;
    PageViewItem *m_lockedItem;
    std::vector<PendingFreehandHandoff> m_pendingFreehandHandoffs;
    quint64 m_nextPendingFreehandHandoffId = 0;
    std::unique_ptr<AnnotatorEngine> m_temporaryPreviousEngine;
    PageViewItem *m_temporaryPreviousLockedItem = nullptr;
    QRect m_temporaryPreviousDrawnRect;
    bool m_temporaryRightButtonHeld = false;
    QPointer<QPlainTextEdit> m_typewriterEditor;
    Okular::TextAnnotation *m_typewriterAnnotation = nullptr;
    int m_typewriterPageNumber = -1;
    // selected annotation name
    // QString m_selectedAnnotationName;

    // Color-cycle indicator overlay (small circle, top-right of viewport)
    QWidget *m_colorIndicator = nullptr;
    QTimer *m_colorIndicatorTimer = nullptr;

    void showColorIndicator(const QColor &color);
};

#endif
