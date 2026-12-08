/*
    SPDX-FileCopyrightText: 2017 Tobias Deiminger <haxtibal@t-online.de>
    SPDX-FileCopyrightText: 2004-2005 Enrico Ros <eros.kde@email.it>
    SPDX-FileCopyrightText: 2004-2006 Albert Astals Cid <aacid@kde.org>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    With portions of code from kpdf/kpdf_pagewidget.cc by:
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2003 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2003 Dirk Mueller <mueller@kde.org>
    SPDX-FileCopyrightText: 2004 James Ots <kde@jamesots.com>
    SPDX-FileCopyrightText: 2011 Jiri Baum - NICTA <jiri@baum.com.au>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef _OKULAR_PAGEVIEWMOUSEANNOTATION_H_
#define _OKULAR_PAGEVIEWMOUSEANNOTATION_H_

#include <QCursor>
#include <QObject>
#include <QPolygonF>
#include <QTimer>
#include <QTransform>

#include "core/annotations.h"
#include "core/document.h"
#include "pageviewutils.h"

class QHelpEvent;
class QPainter;
class QPoint;
class PageView;
class PageViewItem;
class AnnotationDescription;

namespace Okular
{
class Document;
}

/* This class shall help to keep data for one annotation consistent. */
class AnnotationDescription
{
public:
    AnnotationDescription()
        : annotation(nullptr)
        , pageViewItem(nullptr)
        , pageNumber(-1)
    {
    }
    AnnotationDescription(PageViewItem *newPageViewItem, const QPoint eventPos);
    bool isValid() const;
    bool isContainedInPage(const Okular::Document *document, int pageNumber) const;
    void invalidate();
    bool operator==(const AnnotationDescription &rhs) const
    {
        return (annotation == rhs.annotation);
    }
    Okular::Annotation *annotation;
    PageViewItem *pageViewItem;
    int pageNumber;
};

/**
 * @short Handle UI for annotation interactions, like moving, resizing and triggering actions.
 *
 * An object of this class tracks which annotation is currently under the mouse cursor.
 * Some annotation types can be focused in order to move or resize them.
 * State is determined from mouse and keyboard events, which are forwarded from the parent PageView object.
 * Move and resize actions are dispatched to the Document object.
 */
class MouseAnnotation : public QObject
{
    Q_OBJECT

public:
    MouseAnnotation(PageView *parent, Okular::Document *document);
    ~MouseAnnotation() override;

    /* Process a mouse press event. eventPos: Mouse position in content area coordinates. */
    void routeMousePressEvent(PageViewItem *pageViewItem, const QPoint eventPos, bool selectOnHit = false);
    void selectAnnotation(PageViewItem *pageViewItem, Okular::Annotation *annotation);
    void selectAnnotations(const QList<AnnotationDescription> &annotations);

    /* Process a mouse release event. */
    void routeMouseReleaseEvent(PageViewItem *pageViewItem, const QPoint eventPos);

    /* Process a mouse move event. eventPos: Mouse position in content area coordinates. */
    void routeMouseMoveEvent(PageViewItem *pageViewItem, const QPoint eventPos, bool leftButtonPressed, Qt::KeyboardModifiers modifiers = Qt::NoModifier);
    void selectAnnotationsInRect(PageViewItem *pageViewItem, const QRect &selectionRect);
    void selectAnnotationsInLasso(PageViewItem *pageViewItem, const QPolygonF &selectionPath);
    void setAnnotationOnlySelection(bool enabled);
    void setSelectionLayerName(const QString &name);

    /* Process a key event. */
    void routeKeyPressEvent(const QKeyEvent *e);
    void deleteSelectedAnnotations();
    QList<AnnotationDescription> selectedAnnotations() const;

    /* Process a tooltip event. eventPos: Mouse position in content area coordinates. */
    void routeTooltipEvent(const QHelpEvent *helpEvent);

    /* Process a paint event. */
    void routePaint(QPainter *painter, const QRect paintRect);

    /* Cancel the current selection or action, if any. */
    void cancel();

    /* Cancel an active interaction while preserving the selected annotations. */
    void toolChanged();

    /* Reset to initial state. Cancel current action and relinquish references to PageViewItem widgets. */
    void reset();

    Okular::Annotation *annotation() const;
    int pageNumber() const;

    /* Return true, if MouseAnnotation demands control for a mouse click on the current cursor position. */
    bool isMouseOver() const;

    bool isActive() const;

    /* True if the point (content area coordinates) is on one of the selected annotations. */
    bool containsPoint(const PageViewItem *pageViewItem, const QPoint eventPos) const;

    bool isFocused() const;

    bool isMoved() const;

    bool isResized() const;
    bool isRotating() const;

    bool isModified() const;
    bool isDragInProgress() const;

    QCursor cursor() const;

    /* Forward DocumentObserver::notifyPageChanged to this method. */
    void notifyAnnotationChanged(int pageNumber);

    /* Forward DocumentObserver::notifySetup to this method. */
    void updateAnnotationPointers();

    enum MouseAnnotationState { StateInactive, StateFocused, StateMoving, StateResizing, StateRotating };

    enum ResizeHandleFlag {
        RH_None = 0,
        RH_Top = 1,
        RH_Right = 2,
        RH_Bottom = 4,
        RH_Left = 8,
        RH_TopLeft = RH_Top | RH_Left,
        RH_BottomLeft = RH_Bottom | RH_Left,
        RH_TopRight = RH_Top | RH_Right,
        RH_BottomRight = RH_Bottom | RH_Right,
        RH_Content = 16,
        RH_Rotate = 32,
        RH_AllHandles = RH_Top | RH_Right | RH_Bottom | RH_Left
    };
    Q_DECLARE_FLAGS(ResizeHandle, ResizeHandleFlag)

Q_SIGNALS:
    void selectionChanged();

private:
    bool isSelectable(const Okular::Annotation *annotation) const;
    void setState(MouseAnnotationState state, const AnnotationDescription &ad);
    QRect selectedBoundingRect() const;
    void updateHover(PageViewItem *pageViewItem, const QPoint eventPos);
    QRect getFullBoundingRect(const AnnotationDescription &ad) const;
    void performCommand(const QPoint newPos, Qt::KeyboardModifiers modifiers);
    void applyMoveStep(const QPoint eventPos, Qt::KeyboardModifiers modifiers);
    void flushPendingMove();
    void finishCommand();
    void updateViewport(const AnnotationDescription &ad) const;
    /** Invalidate everything that moves with the current selection: each annotation, plus the group frame and handles. */
    void updateViewportForSelection() const;
    QList<Okular::Document::AnnotationMoveItem> moveItems() const;
    ResizeHandle getHandleAt(const QPoint eventPos, const AnnotationDescription &ad) const;
    ResizeHandle getSelectionHandleAt(const QPoint eventPos) const;
    QRect getHandleRect(ResizeHandle handle, const AnnotationDescription &ad) const;
    QRect getHandleRect(ResizeHandle handle, const QRect &boundingRect) const;
    QRect getHandleHitRect(ResizeHandle handle, const AnnotationDescription &ad) const;
    QRect getHandleHitRect(ResizeHandle handle, const QRect &boundingRect) const;
    QPolygonF focusedAnnotationOutline() const;
    QRect getRotateHandleRect(const AnnotationDescription &ad) const;
    QRect getRotateHandleHitRect(const AnnotationDescription &ad) const;
    QList<Okular::Document::AnnotationRotationItem> rotationItems() const;
    void applyLiveRotation(double totalDelta);
    Okular::AnnotationFrame frameAfterResize(const QPointF &localMouse, bool preserveAspectRatio) const;
    Okular::NormalizedRect resizedRect(const Okular::NormalizedRect &startRect, const QPointF &delta1, const QPointF &delta2, bool preserveAspectRatio) const;
    bool selectionCanBeResized() const;
    bool selectionCanBeRotated() const;
    QRect getGroupRotateHandleRect() const;
    QRect getGroupRotateHandleHitRect() const;
    Okular::NormalizedPoint displayPointToFramePoint(const QPointF &pageItemPoint) const;
    static void handleToAdjust(const QPointF dIn, QPointF &dOut1, QPointF &dOut2, MouseAnnotation::ResizeHandle handle, Okular::Rotation rotation);
    static QPointF rotateInRect(const QPointF rotated, Okular::Rotation rotation);
    static ResizeHandle rotateHandle(ResizeHandle handle, Okular::Rotation rotation);
    void processAction(const AnnotationDescription &ad);

    /* We often have to delegate to the document model and our parent widget. */
    Okular::Document *m_document;
    PageView *m_pageView;

    /* Remember which annotation is currently focused/modified. */
    MouseAnnotationState m_state;
    MouseAnnotation::ResizeHandle m_handle;
    AnnotationDescription m_focusedAnnotation;

    /* Mouse tracking, always kept up to date with the latest mouse position and annotation under mouse cursor. */
    AnnotationDescription m_mouseOverAnnotation;
    QPoint m_mousePosition; // in page view item coordinates
    QList<AnnotationDescription> m_areaSelectedAnnotations;
    Okular::NormalizedRect m_resizeStartBoundingRect;
    QList<Okular::NormalizedRect> m_resizeStartRects;
    QPoint m_resizeStartMousePosition;
    bool m_selectionMoveUndoMacroOpen = false;
    bool m_selectionMoveChanged = false;
    bool m_selectionResizeUndoMacroOpen = false;
    bool m_annotationOnlySelection = false;
    QString m_selectionLayerName;
    QTimer m_moveTimer;
    QPoint m_pendingMovePos;
    Qt::KeyboardModifiers m_pendingMoveModifiers = Qt::NoModifier;
    bool m_hasPendingMove = false;
    bool m_finishing = false;
    bool m_liveMoveStarted = false;
    bool m_liveResizeStarted = false;
    QList<Okular::Document::AnnotationAdjustItem> m_resizeTotals;
    void applyLiveResize(const QList<Okular::Document::AnnotationAdjustItem> &steps);
    void applyLiveFrameResize(const AnnotationDescription &description, const Okular::AnnotationFrame &targetFrame);
    Okular::NormalizedPoint m_moveTotalDelta;

    /* Rotation gesture state. */
    QPointF m_rotationCenterDisplay;
    double m_rotationStartMouseAngle = 0.0;
    double m_rotationApplied = 0.0;
    double m_rotationDisplayAngle = 0.0;
    bool m_rotationCancelRequested = false;

    /* Rotated frame resize state. */
    bool m_frameResizeActive = false;
    bool m_liveFrameResizeStarted = false;
    Okular::AnnotationFrame m_resizeStartFrame;
    QTransform m_resizeStartTransform;
    QPointF m_resizeStartLocalMouse;

    /* Group frame resize state. */
    bool m_groupFrameResizeActive = false;
    bool m_liveGroupFrameResizeStarted = false;
    QList<Okular::AnnotationFrame> m_groupResizeStartFrames;
    QList<QPointF> m_groupResizeStartCenters;
    Okular::NormalizedPoint m_groupCenter;
    void applyLiveGroupFrameResize(const QRectF &targetGroupRect, bool uniform);

    QList<ResizeHandle> m_resizeHandleList;
};

#endif
