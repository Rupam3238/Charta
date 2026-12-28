/*
    SPDX-FileCopyrightText: 2005 Enrico Ros <eros.kde@email.it>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "pageviewannotator.h"

// qt / kde includes
#include <KLocalizedString>
#include <KMessageBox>
#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFocusEvent>
#include <QHash>
#include <QInputDialog>
#include "annotationcolorhistory.h"
#include <QKeyEvent>
#include <QList>
#include <QLoggingCategory>
#include <QPainter>
#include <QPainterPath>
#include <QPainterPathStroker>
#include <QPixmap>
#include <QSet>
#include <QVariant>

#include <KUser>
#include <QDebug>
#include <QMenu>

// system includes
#include <QKeyEvent>
#include <QStandardPaths>
#include <QTabletEvent>
#include <math.h>
#include <memory>
#include <optional>

// local includes
#include "annotationactionhandler.h"
#include "core/annotations.h"
#include "core/area.h"
#include "core/document.h"
#include "core/latencylog.h"
#include "core/page.h"
#include "core/signatureutils.h"
#include "editannottooldialog.h"
#include "gui/debug_ui.h"
#include "gui/guiutils.h"
#include "pageview.h"
#include "settings.h"
#include "signaturepartutils.h"

namespace
{
class ScopedAnnotationViewportMovementBlock
{
public:
    explicit ScopedAnnotationViewportMovementBlock(Okular::Document *document)
        : m_document(document)
    {
        m_document->beginAnnotationViewportMovementBlock();
    }

    ~ScopedAnnotationViewportMovementBlock()
    {
        m_document->endAnnotationViewportMovementBlock();
    }

private:
    Okular::Document *m_document;
};
}

static QCursor penToolCursor()
{
    QPixmap pixmap(24, 24);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QLineF arms[] = {
        QLineF(12, 2, 12, 8),
        QLineF(12, 16, 12, 22),
        QLineF(2, 12, 8, 12),
        QLineF(16, 12, 22, 12),
    };
    painter.setPen(QPen(Qt::white, 5, Qt::SolidLine, Qt::RoundCap));
    for (const QLineF &arm : arms) {
        painter.drawLine(arm);
    }
    painter.setPen(QPen(Qt::black, 3, Qt::SolidLine, Qt::RoundCap));
    for (const QLineF &arm : arms) {
        painter.drawLine(arm);
    }
    painter.setPen(QPen(Qt::white, 1));
    painter.setBrush(Qt::black);
    painter.drawEllipse(QPointF(12, 12), 2, 2);
    return QCursor(pixmap, 12, 12);
}

class EraserEngine : public AnnotatorEngine
{
public:
    EraserEngine(Okular::Document *document, double width)
        : AnnotatorEngine({})
        , m_document(document)
        , m_width(width)
    {
    }

    QRect event(EventType type, Button button, Modifiers, double nX, double nY, double xScale, double yScale, const Okular::Page *page) override
    {
        const QRect oldRect = m_bounds;
        if (!page) {
            m_bounds = {};
            m_previousCenter.reset();
            m_previousPage = nullptr;
            if (type == Release) {
                m_down = false;
                commitPendingDeletions();
                retireLiveStrokes();
            }
            return oldRect;
        }

        m_center = QPointF(nX * xScale, nY * yScale);
        if (type == Press && button == Left) {
            if (m_down) {
                // the release of the previous stroke was lost: finish it first
                commitPendingDeletions();
                retireLiveStrokes();
            }
            m_previousCenter.reset();
            m_down = true;
        }
        if (m_previousPage != page) {
            m_previousCenter.reset();
            m_previousPage = page;
        }
        m_visualBounds = QRectF(m_center.x() - m_width / 2.0, m_center.y() - m_width / 2.0, m_width, m_width).toAlignedRect();
        m_bounds = m_visualBounds.adjusted(-2, -2, 2, 2);
        const int pageNumber = page->number();
        PageViewItem *pageItem = item();
        QRect strokeDirtyRect;

        if (m_down && button == Left && page) {
            const QPointF start = m_previousCenter.value_or(m_center);
            QPen previewPen(QApplication::palette().color(QPalette::Active, QPalette::Highlight), qMax<qreal>(2.0, m_width * 0.65), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            QColor previewColor = previewPen.color();
            previewColor.setAlpha(110);
            previewPen.setColor(previewColor);
            if (pageItem) {
                strokeDirtyRect = m_liveStrokes[pageNumber].addSegment(start, m_center, previewPen);
                m_strokeItems.insert(pageNumber, pageItem);
            }

            const QPainterPath sweptCircle = makeSweptCircle(start, m_center);
            const QLineF sweep(start, m_center);
            const QList<Okular::Annotation *> annotations = page->annotations();
            QSet<Okular::Annotation *> &pendingOnPage = m_pendingAnnotations[pageNumber];
            const QRectF sweptBounds = sweptCircle.boundingRect();
            for (Okular::Annotation *annotation : annotations) {
                if (pendingOnPage.contains(annotation) || isEraseProtected(annotation) || !m_document->canRemovePageAnnotation(annotation)) {
                    continue;
                }
                const qreal pageScale = ((xScale / page->width()) + (yScale / page->height())) / 2.0;
                const qreal margin = m_width / 2.0 + annotation->style().width() * pageScale;
                const QRect candidateBounds = Okular::AnnotationUtils::annotationGeometry(annotation, qRound(xScale), qRound(yScale))
                                                  .adjusted(-qCeil(margin), -qCeil(margin), qCeil(margin), qCeil(margin));
                if (!sweptBounds.intersects(candidateBounds)) {
                    continue;
                }
                if (sweptCircleIntersectsAnnotation(sweptCircle, sweep, m_width / 2.0, annotation, xScale, yScale, page)) {
                    pendingOnPage.insert(annotation);
                }
            }
        }
        if (m_down) {
            m_previousCenter = m_center;
        }
        if (type == Release) {
            m_down = false;
            m_previousCenter.reset();
            m_previousPage = nullptr;
            commitPendingDeletions();
            retireLiveStrokes();
        }
        return oldRect | m_bounds | strokeDirtyRect;
    }

    void resetSweep()
    {
        m_previousCenter.reset();
        m_previousPage = nullptr;
    }

    bool isDown() const
    {
        return m_down;
    }

    bool hasLiveStrokes(const QRect &contentRect) const
    {
        for (auto it = m_liveStrokes.cbegin(); it != m_liveStrokes.cend(); ++it) {
            PageViewItem *pageItem = m_strokeItems.value(it.key(), nullptr);
            if (pageItem && contentRect.intersects(it.value().bounds().translated(pageItem->uncroppedGeometry().topLeft()))) {
                return true;
            }
        }
        return false;
    }

    void paintLiveStrokes(QPainter *painter, const QRect &contentRect) const
    {
        for (auto it = m_liveStrokes.cbegin(); it != m_liveStrokes.cend(); ++it) {
            PageViewItem *pageItem = m_strokeItems.value(it.key(), nullptr);
            if (!pageItem) {
                continue;
            }
            const QPoint origin = pageItem->uncroppedGeometry().topLeft();
            const QRect pageRect = contentRect.translated(-origin);
            if (!it.value().bounds().intersects(pageRect)) {
                continue;
            }
            painter->save();
            painter->translate(origin);
            it.value().paint(painter, pageRect);
            painter->restore();
        }
    }

    QList<QPair<PageViewItem *, QRect>> takeClearedOverlayRegions()
    {
        return std::exchange(m_clearedOverlayRegions, {});
    }

    QList<QPair<PageViewItem *, QRect>> cancelGesture()
    {
        m_down = false;
        m_previousCenter.reset();
        m_previousPage = nullptr;
        m_pendingAnnotations.clear();
        retireLiveStrokes();
        return takeClearedOverlayRegions();
    }

    void paint(QPainter *painter, double, double, const QRect &) override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->setPen(QPen(QApplication::palette().color(QPalette::Active, QPalette::Highlight), 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(QRectF(m_center.x() - m_width / 2.0 + 0.5, m_center.y() - m_width / 2.0 + 0.5, qMax(0.0, m_width - 1.0), qMax(0.0, m_width - 1.0)));
        painter->restore();
    }

    QCursor cursor() const override
    {
        const int diameter = qMax(1, qCeil(m_width));
        QPixmap pixmap(diameter, diameter);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF circle(0.5, 0.5, qMax<qreal>(0.0, m_width - 1.0), qMax<qreal>(0.0, m_width - 1.0));
        painter.setPen(QPen(Qt::black, 1));
        painter.drawEllipse(circle);
        painter.setPen(QPen(Qt::white, 1, Qt::DashLine));
        painter.drawEllipse(circle);
        return QCursor(pixmap, diameter / 2, diameter / 2);
    }

    QList<Okular::Annotation *> end() override
    {
        return {};
    }

private:
    QPainterPath makeSweptCircle(const QPointF &start, const QPointF &end) const
    {
        QPainterPath path;
        path.moveTo(start);
        path.lineTo(end);

        QPainterPathStroker stroker;
        stroker.setWidth(m_width);
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        QPainterPath swept = stroker.createStroke(path);
        if (start == end) {
            swept.addEllipse(start, m_width / 2.0, m_width / 2.0);
        }
        return swept;
    }

    // Shape annotations that the eraser must never remove:
    // rectangle/ellipse are AGeom; line, arrow and polygon are ALine.
    static bool isEraseProtected(const Okular::Annotation *annotation)
    {
        switch (annotation->subType()) {
        case Okular::Annotation::AGeom:
        case Okular::Annotation::ALine:
            return true;
        default:
            return false;
        }
    }

    static QPointF toPagePixels(const Okular::NormalizedPoint &point, double xScale, double yScale)
    {
        return QPointF(point.x * xScale, point.y * yScale);
    }

    static QPainterPath annotationPath(const Okular::Annotation *annotation, double xScale, double yScale, const Okular::Page *page)
    {
        const Okular::NormalizedRect bounds = annotation->transformedBoundingRectangle();
        const QRectF rect(bounds.left * xScale, bounds.top * yScale, bounds.width() * xScale, bounds.height() * yScale);
        QPainterPath path;

        switch (annotation->subType()) {
        case Okular::Annotation::AInk: {
            const auto *ink = static_cast<const Okular::InkAnnotation *>(annotation);
            for (const auto &inkPath : ink->transformedInkPaths()) {
                if (inkPath.isEmpty()) {
                    continue;
                }
                path.moveTo(toPagePixels(inkPath.first(), xScale, yScale));
                for (qsizetype i = 1; i < inkPath.size(); ++i) {
                    path.lineTo(toPagePixels(inkPath.at(i), xScale, yScale));
                }
            }
            return path;
        }
        case Okular::Annotation::ALine: {
            const auto *line = static_cast<const Okular::LineAnnotation *>(annotation);
            const auto points = line->transformedLinePoints();
            if (points.isEmpty()) {
                return path;
            }
            const QPointF start = toPagePixels(points.first(), xScale, yScale);
            path.moveTo(start);
            for (qsizetype i = 1; i < points.size(); ++i) {
                path.lineTo(toPagePixels(points.at(i), xScale, yScale));
            }
            if (line->lineClosed()) {
                path.closeSubpath();
            }

            if (points.size() == 2) {
                const QPointF end = toPagePixels(points.last(), xScale, yScale);
                const QPointF delta = end - start;
                const qreal length = std::hypot(delta.x(), delta.y());
                if (length > 0.0) {
                    const QPointF direction = delta / length;
                    const QPointF perpendicular(-direction.y(), direction.x());
                    const qreal pageScale = xScale / page->width();
                    const qreal size = qMin<qreal>(6.0 * line->style().width() * pageScale, length / 2.0);
                    const auto addEndStyle = [&path, &direction, &perpendicular, size](QPointF tip, Okular::LineAnnotation::TermStyle style, qreal insideDirection) {
                        const QPointF along = direction * insideDirection;
                        switch (style) {
                        case Okular::LineAnnotation::Square: {
                            const QPointF base = tip + along * size;
                            path.moveTo(tip + perpendicular * (size / 2.0));
                            path.lineTo(base + perpendicular * (size / 2.0));
                            path.lineTo(base - perpendicular * (size / 2.0));
                            path.lineTo(tip - perpendicular * (size / 2.0));
                            path.closeSubpath();
                            break;
                        }
                        case Okular::LineAnnotation::Circle:
                            path.addEllipse(tip + along * (size / 2.0), size / 2.0, size / 2.0);
                            break;
                        case Okular::LineAnnotation::Diamond: {
                            const QPointF middle = tip + along * (size / 2.0);
                            const QPointF far = tip + along * size;
                            path.moveTo(tip);
                            path.lineTo(middle + perpendicular * (size / 2.0));
                            path.lineTo(far);
                            path.lineTo(middle - perpendicular * (size / 2.0));
                            path.closeSubpath();
                            break;
                        }
                        case Okular::LineAnnotation::OpenArrow:
                        case Okular::LineAnnotation::ROpenArrow:
                        case Okular::LineAnnotation::ClosedArrow:
                        case Okular::LineAnnotation::RClosedArrow: {
                            const QPointF base = tip + along * size;
                            path.moveTo(base + perpendicular * (size / 2.0));
                            path.lineTo(tip);
                            path.lineTo(base - perpendicular * (size / 2.0));
                            if (style == Okular::LineAnnotation::ClosedArrow || style == Okular::LineAnnotation::RClosedArrow) {
                                path.closeSubpath();
                            }
                            break;
                        }
                        case Okular::LineAnnotation::Butt:
                            path.moveTo(tip + perpendicular * (size / 2.0));
                            path.lineTo(tip - perpendicular * (size / 2.0));
                            break;
                        case Okular::LineAnnotation::Slash: {
                            const QPointF offset = along * (std::cos(M_PI / 3.0) * size / 2.0);
                            path.moveTo(tip + offset + perpendicular * (size / 2.0));
                            path.lineTo(tip - offset - perpendicular * (size / 2.0));
                            break;
                        }
                        case Okular::LineAnnotation::None:
                            break;
                        }
                    };
                    addEndStyle(start, line->lineStartStyle(), 1.0);
                    const qreal endDirection = line->lineEndStyle() == Okular::LineAnnotation::ROpenArrow || line->lineEndStyle() == Okular::LineAnnotation::RClosedArrow ? 1.0 : -1.0;
                    addEndStyle(end, line->lineEndStyle(), endDirection);
                }
            }
            return path;
        }
        case Okular::Annotation::AGeom: {
            const auto *geom = static_cast<const Okular::GeomAnnotation *>(annotation);
            if (geom->geometricalType() == Okular::GeomAnnotation::InscribedCircle) {
                path.addEllipse(rect);
            } else {
                path.addRect(rect);
            }
            return path;
        }
        case Okular::Annotation::AHighlight: {
            const auto *highlight = static_cast<const Okular::HighlightAnnotation *>(annotation);
            for (const auto &quad : highlight->highlightQuads()) {
                QPointF points[4];
                for (int i = 0; i < 4; ++i) {
                    points[i] = toPagePixels(quad.transformedPoint(i), xScale, yScale);
                }
                switch (highlight->highlightType()) {
                case Okular::HighlightAnnotation::Highlight:
                    path.moveTo(points[0]);
                    path.lineTo(points[1]);
                    path.lineTo(points[2]);
                    path.lineTo(points[3]);
                    path.closeSubpath();
                    break;
                case Okular::HighlightAnnotation::Squiggly:
                    path.moveTo(points[0]);
                    path.lineTo(points[1]);
                    path.lineTo((points[1] + points[2]) / 2.0);
                    path.lineTo((points[0] + points[3]) / 2.0);
                    path.closeSubpath();
                    break;
                case Okular::HighlightAnnotation::Underline:
                    path.moveTo((3.0 * points[0] + points[3]) / 4.0);
                    path.lineTo((3.0 * points[1] + points[2]) / 4.0);
                    break;
                case Okular::HighlightAnnotation::StrikeOut:
                    path.moveTo((points[0] + points[3]) / 2.0);
                    path.lineTo((points[1] + points[2]) / 2.0);
                    break;
                }
            }
            return path;
        }
        default:
            path.addRect(rect);
            return path;
        }
    }

    // --- plain geometry for ink hit testing: no QPainterPath / QPainterPathStroker allocations per segment ---
    static qreal crossProduct(const QPointF &a, const QPointF &b, const QPointF &c)
    {
        return (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
    }

    static qreal pointSegmentDistanceSq(const QPointF &p, const QPointF &a, const QPointF &b)
    {
        const QPointF ab = b - a;
        const qreal lengthSq = ab.x() * ab.x() + ab.y() * ab.y();
        const qreal t = lengthSq > 0.0 ? qBound<qreal>(0.0, ((p.x() - a.x()) * ab.x() + (p.y() - a.y()) * ab.y()) / lengthSq, 1.0) : 0.0;
        const QPointF d = p - (a + ab * t);
        return d.x() * d.x() + d.y() * d.y();
    }

    static qreal segmentDistanceSq(const QPointF &a, const QPointF &b, const QPointF &c, const QPointF &d)
    {
        const qreal d1 = crossProduct(a, b, c);
        const qreal d2 = crossProduct(a, b, d);
        const qreal d3 = crossProduct(c, d, a);
        const qreal d4 = crossProduct(c, d, b);
        if (((d1 > 0.0 && d2 < 0.0) || (d1 < 0.0 && d2 > 0.0)) && ((d3 > 0.0 && d4 < 0.0) || (d3 < 0.0 && d4 > 0.0))) {
            return 0.0; // the segments cross
        }
        return qMin(qMin(pointSegmentDistanceSq(a, c, d), pointSegmentDistanceSq(b, c, d)), qMin(pointSegmentDistanceSq(c, a, b), pointSegmentDistanceSq(d, a, b)));
    }

    static bool sweptCircleIntersectsAnnotation(const QPainterPath &sweptCircle,
                                                const QLineF &sweep,
                                                qreal sweepRadius,
                                                const Okular::Annotation *annotation,
                                                double xScale,
                                                double yScale,
                                                const Okular::Page *page)
    {
        switch (annotation->subType()) {
        case Okular::Annotation::AInk: {
            const auto *ink = static_cast<const Okular::InkAnnotation *>(annotation);
            const auto paths = ink->transformedInkPaths();
            const auto pressures = ink->sessionPressures();
            const qreal pageScale = xScale / page->width();
            const qreal baseWidth = qMax<qreal>(1.0, annotation->style().width() * pageScale);
            const qreal storedPressureWidth = ink->sessionPressureStrokeWidth() > 0.0 ? ink->sessionPressureStrokeWidth() : annotation->style().width();
            const qreal pressureWidth = storedPressureWidth * pageScale;
            // The eraser is a round brush: a stroke is hit when the distance between the brush sweep and the
            // stroke's centre line is at most (brush radius + half the stroke width at that point).

            for (qsizetype pathIndex = 0; pathIndex < paths.size(); ++pathIndex) {
                const auto &points = paths.at(pathIndex);
                if (points.size() < 2) {
                    continue;
                }
                const auto pressurePath = pressures.value(pathIndex);
                const bool hasPressure = pressurePath.size() == points.size() && pressurePath.size() > 1;
                QPointF previous = toPagePixels(points.first(), xScale, yScale);
                for (qsizetype i = 1; i < points.size(); ++i) {
                    const QPointF current = toPagePixels(points.at(i), xScale, yScale);
                    const qreal halfWidth = (hasPressure ? qBound<qreal>(0.5, pressurePath.at(i) * pressureWidth, 100.0) : baseWidth) / 2.0;
                    const qreal reach = sweepRadius + halfWidth;
                    if (segmentDistanceSq(sweep.p1(), sweep.p2(), previous, current) <= reach * reach) {
                        return true;
                    }
                    previous = current;
                }
            }
            return false;
        }
        case Okular::Annotation::ALine: {
            const QPainterPath geometry = annotationPath(annotation, xScale, yScale, page);
            if (geometry.isEmpty()) {
                return false;
            }
            const auto *line = static_cast<const Okular::LineAnnotation *>(annotation);
            if (line->lineInnerColor().isValid() && sweptCircle.intersects(geometry)) {
                return true;
            }
            const qreal pageScale = ((xScale / page->width()) + (yScale / page->height())) / 2.0;
            const qreal annotationWidth = qMax<qreal>(1.0, annotation->style().width() * pageScale);
            QPainterPathStroker stroker;
            stroker.setWidth(annotationWidth);
            stroker.setCapStyle(Qt::SquareCap);
            stroker.setJoinStyle(Qt::MiterJoin);
            return sweptCircle.intersects(stroker.createStroke(geometry));
        }
        case Okular::Annotation::AHighlight: {
            const QPainterPath geometry = annotationPath(annotation, xScale, yScale, page);
            if (geometry.isEmpty()) {
                return false;
            }
            const auto *highlight = static_cast<const Okular::HighlightAnnotation *>(annotation);
            if (highlight->highlightType() == Okular::HighlightAnnotation::Underline || highlight->highlightType() == Okular::HighlightAnnotation::StrikeOut) {
                const qreal pageScale = ((xScale / page->width()) + (yScale / page->height())) / 2.0;
                QPainterPathStroker stroker;
                stroker.setWidth(2.0 * pageScale);
                return sweptCircle.intersects(stroker.createStroke(geometry));
            }
            return sweptCircle.intersects(geometry);
        }
        case Okular::Annotation::AGeom: {
            const QPainterPath geometry = annotationPath(annotation, xScale, yScale, page);
            if (geometry.isEmpty()) {
                return false;
            }
            const auto *geom = static_cast<const Okular::GeomAnnotation *>(annotation);
            if (!geom->geometricalInnerColor().isValid()) {
                if (annotation->style().width() <= 0.0) {
                    return false;
                }
                const qreal pageScale = ((xScale / page->width()) + (yScale / page->height())) / 2.0;
                QPainterPathStroker stroker;
                stroker.setWidth(annotation->style().width() * pageScale);
                return sweptCircle.intersects(stroker.createStroke(geometry));
            }
            return sweptCircle.intersects(geometry);
        }
        default:
            const QPainterPath geometry = annotationPath(annotation, xScale, yScale, page);
            if (geometry.isEmpty()) {
                return false;
            }
            return sweptCircle.intersects(geometry);
        }
    }

    void commitPendingDeletions()
    {
        bool hasPending = false;
        for (auto it = m_pendingAnnotations.cbegin(); it != m_pendingAnnotations.cend(); ++it) {
            hasPending = hasPending || !it.value().isEmpty();
        }
        if (!hasPending) {
            return;
        }

        m_document->beginUndoMacro(i18n("erase annotations"));
        for (auto it = m_pendingAnnotations.cbegin(); it != m_pendingAnnotations.cend(); ++it) {
            QList<Okular::Annotation *> annotations;
            annotations.reserve(it.value().size());
            for (Okular::Annotation *annotation : it.value()) {
                if (m_document->canRemovePageAnnotation(annotation)) {
                    annotations.append(annotation);
                }
            }
            if (!annotations.isEmpty()) {
                m_document->removePageAnnotations(it.key(), annotations);
            }
        }
        m_document->endUndoMacro();
        m_pendingAnnotations.clear();
    }

    void retireLiveStrokes()
    {
        for (auto it = m_liveStrokes.cbegin(); it != m_liveStrokes.cend(); ++it) {
            PageViewItem *pageItem = m_strokeItems.value(it.key(), nullptr);
            if (pageItem && !it.value().bounds().isNull()) {
                m_clearedOverlayRegions.append(qMakePair(pageItem, it.value().bounds()));
            }
        }
        m_liveStrokes.clear();
        m_strokeItems.clear();
    }

    Okular::Document *m_document;
    QPointF m_center;
    QRect m_bounds;
    QRect m_visualBounds;
    std::optional<QPointF> m_previousCenter;
    const Okular::Page *m_previousPage = nullptr;
    bool m_down = false;
    double m_width;
    QHash<int, LiveStroke> m_liveStrokes;
    QHash<int, PageViewItem *> m_strokeItems;
    QHash<int, QSet<Okular::Annotation *>> m_pendingAnnotations;
    QList<QPair<PageViewItem *, QRect>> m_clearedOverlayRegions;
};

/** @short PickPointEngine */
class PickPointEngine : public AnnotatorEngine
{
public:
    explicit PickPointEngine(PageView *pageView, const QDomElement &engineElement)
        : AnnotatorEngine(engineElement)
        , clicked(false)
        , xscale(1.0)
        , yscale(1.0)
        , hoverIconName {engineElement.attribute(QStringLiteral("hoverIcon"))}
        , iconName {m_annotElement.attribute(QStringLiteral("icon"))}
        , pagewidth(1.0)
        , pageheight(1.0)
        , pageView(pageView)
    {
        // parse engine specific attributes
        if (m_annotElement.attribute(QStringLiteral("type")) == QLatin1String("Stamp") && !iconName.simplified().isEmpty()) {
            hoverIconName = iconName;
        }
        center = QVariant(engineElement.attribute(QStringLiteral("center"))).toBool();
        bool ok = true;
        size = engineElement.attribute(QStringLiteral("size"), QStringLiteral("32")).toInt(&ok);
        if (!ok) {
            size = 32;
        }
        m_block = QVariant(engineElement.attribute(QStringLiteral("block"))).toBool();

        // create engine objects
        if (!hoverIconName.simplified().isEmpty()) {
            pixmap = Okular::AnnotationUtils::loadStamp(hoverIconName, QSize(size, size));
        }
    }

    QRect event(EventType type, Button button, Modifiers modifiers, double nX, double nY, double xScale, double yScale, const Okular::Page *page) override
    {
        xscale = xScale;
        yscale = yScale;
        pagewidth = page->width();
        pageheight = page->height();
        // only proceed if pressing left button
        if (button != Left) {
            return QRect();
        }

        // start operation on click
        if (type == Press && clicked == false) {
            clicked = true;
            startpoint.x = nX;
            startpoint.y = nY;
        }
        // repaint if moving while pressing
        else if (type == Move && clicked == true) {
        }
        // operation finished on release
        else if (type == Release && clicked == true) {
            m_creationCompleted = true;
        } else {
            return QRect();
        }

        // Constrain to 1:1 form factor (e.g. circle or square)
        if (modifiers.constrainRatioAndAngle) {
            double side = qMin(qAbs(nX - startpoint.x) * xScale, qAbs(nY - startpoint.y) * yScale);
            nX = qBound(startpoint.x - side / xScale, nX, startpoint.x + side / xScale);
            nY = qBound(startpoint.y - side / yScale, nY, startpoint.y + side / yScale);
        }
        // update variables and extents (zoom invariant rect)
        point.x = nX;
        point.y = nY;
        if (center) {
            rect.left = nX - (size / (xScale * 2.0));
            rect.top = nY - (size / (yScale * 2.0));
        } else {
            rect.left = nX;
            rect.top = nY;
        }
        rect.right = rect.left + size;
        rect.bottom = rect.top + size;
        // Dirty rect of the live preview, in item pixels. Two requirements:
        //  - It must cover everything paint() can touch, including half the pen width and the antialiasing
        //    bleed on every side. A rect that is too tight leaves the previous frame's outline behind as residue.
        //  - It must not be larger than needed: every pixel in it is repainted (page + all annotations below)
        //    on each mouse move. `rect` above mixes normalized coordinates with `size` (pixels), so using it
        //    here would invalidate everything right of / below the cursor.
        const QString annotationType = m_annotElement.attribute(QStringLiteral("type"));
        const bool isGeometry = annotationType == QLatin1String("GeomSquare") || annotationType == QLatin1String("GeomCircle");
        const qreal penWidth = isGeometry ? qMax<qreal>(1.0, m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("1")).toDouble() * xScale / pagewidth) : 1.0;
        const int margin = qMax(3, qCeil(penWidth / 2.0) + 2);

        QRect boundrect;
        if (!pixmap.isNull()) {
            // hover icon, drawn with its top-left at `rect` and `size` pixels wide
            boundrect = QRect(qFloor(rect.left * xScale), qFloor(rect.top * yScale), size, size).adjusted(-2, -2, 2, 2);
        }
        if (m_block) {
            const Okular::NormalizedRect tmprect(qMin(startpoint.x, point.x), qMin(startpoint.y, point.y), qMax(startpoint.x, point.x), qMax(startpoint.y, point.y));
            const QRect dragRect = tmprect.geometry((int)xScale, (int)yScale).normalized().adjusted(-margin, -margin, margin + 1, margin + 1);
            boundrect = boundrect.isNull() ? dragRect : (boundrect | dragRect);
        }
        if (boundrect.isNull()) {
            // nothing is painted for this tool; just report the pointer position
            boundrect = QRect(qFloor(point.x * xScale), qFloor(point.y * yScale), 1, 1);
        }
        return boundrect;
    }

    void paint(QPainter *painter, double xScale, double yScale, const QRect & /*clipRect*/) override
    {
        if (clicked) {
            const QString annotationType = m_annotElement.attribute(QStringLiteral("type"));
            const bool isGeometry = annotationType == QLatin1String("GeomSquare") || annotationType == QLatin1String("GeomCircle");
            if (m_block && !isGeometry) {
                const Okular::NormalizedRect tmprect(qMin(startpoint.x, point.x), qMin(startpoint.y, point.y), qMax(startpoint.x, point.x), qMax(startpoint.y, point.y));
                const QRect realrect = tmprect.geometry((int)xScale, (int)yScale);
                const QPen origpen = painter->pen();
                QPen pen = painter->pen();
                // Draw rectangle in 3 colored dashed line
                const QColor baseColor = QApplication::palette().base().color();
                const QColor textColor = QApplication::palette().text().color();
                const QColor highlightColor = QApplication::palette().highlight().color();
                const qreal penWidth = pen.widthF();
                pen.setDashPattern({penWidth * 5, penWidth * 10} /* { dash, empty space } */);
                pen.setColor(baseColor);
                painter->setPen(pen);
                // Use drawLine instead of drawRect to avoid shimering on resize
                painter->drawLine(realrect.topLeft(), realrect.topRight());
                painter->drawLine(realrect.topLeft(), realrect.bottomLeft());
                painter->drawLine(realrect.topRight(), realrect.bottomRight());
                painter->drawLine(realrect.bottomLeft(), realrect.bottomRight());

                pen.setDashOffset(penWidth * 5);
                pen.setColor(textColor);
                painter->setPen(pen);
                painter->drawLine(realrect.topLeft(), realrect.topRight());
                painter->drawLine(realrect.topLeft(), realrect.bottomLeft());
                painter->drawLine(realrect.topRight(), realrect.bottomRight());
                painter->drawLine(realrect.bottomLeft(), realrect.bottomRight());

                pen.setDashOffset(penWidth * 10);
                pen.setColor(highlightColor);
                painter->setPen(pen);
                painter->drawLine(realrect.topLeft(), realrect.topRight());
                painter->drawLine(realrect.topLeft(), realrect.bottomLeft());
                painter->drawLine(realrect.topRight(), realrect.bottomRight());
                painter->drawLine(realrect.bottomLeft(), realrect.bottomRight());

                // and draw the internal 3x3 grid
                pen.setStyle(Qt::DashLine);
                pen.setColor(highlightColor);
                painter->setPen(pen);
                const QPoint rectTopLeft = realrect.topLeft();
                const QPoint rectBottomRight = realrect.bottomRight();
                const int yHorizontal1 = rectTopLeft.y() + (realrect.height() + 2) / 3;
                const int yHorizontal2 = rectTopLeft.y() + (realrect.height() + 2) / 3 * 2;
                painter->drawLine(rectTopLeft.x(), yHorizontal1, rectBottomRight.x(), yHorizontal1);
                painter->drawLine(rectTopLeft.x(), yHorizontal2, rectBottomRight.x(), yHorizontal2);
                const int xVertical1 = rectTopLeft.x() + (realrect.width() + 2) / 3;
                const int xVertical2 = rectTopLeft.x() + (realrect.width() + 2) / 3 * 2;
                painter->drawLine(xVertical1, rectTopLeft.y(), xVertical1, rectBottomRight.y());
                painter->drawLine(xVertical2, rectTopLeft.y(), xVertical2, rectBottomRight.y());
                painter->setPen(origpen);
            }
            if (m_block && isGeometry) {
                const Okular::NormalizedRect tmprect(qMin(startpoint.x, point.x), qMin(startpoint.y, point.y), qMax(startpoint.x, point.x), qMax(startpoint.y, point.y));
                const QRect realrect = tmprect.geometry((int)xScale, (int)yScale).normalized();
                const QColor color = m_annotElement.hasAttribute(QStringLiteral("color")) ? QColor(m_annotElement.attribute(QStringLiteral("color"))) : m_engineColor;
                const qreal width = m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("1")).toDouble() * xScale / pagewidth;
                const bool dashed = m_annotElement.attribute(QStringLiteral("lineStyle")) == QLatin1String("dashed");
                QPen shapePen(color, qMax<qreal>(1.0, width), dashed ? Qt::CustomDashLine : Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin);
                if (dashed) {
                    shapePen.setDashPattern({2.5, 1.5});
                }
                painter->setPen(shapePen);
                painter->setBrush(m_annotElement.hasAttribute(QStringLiteral("innerColor")) ? QBrush(QColor(m_annotElement.attribute(QStringLiteral("innerColor")))) : Qt::NoBrush);
                if (annotationType == QLatin1String("GeomCircle")) {
                    painter->drawEllipse(realrect);
                } else {
                    painter->drawRect(realrect);
                }
            }
            if (!pixmap.isNull()) {
                painter->drawPixmap(QPointF(rect.left * xScale, rect.top * yScale), pixmap);
            }
        }
    }

    void addInPlaceTextAnnotation(Okular::Annotation *&ann, const QString &summary, const QString &content, Okular::TextAnnotation::InplaceIntent inplaceIntent)
    {
        Okular::TextAnnotation *ta = new Okular::TextAnnotation();
        ann = ta;
        ta->setFlags(ta->flags() | Okular::Annotation::FixedRotation);
        ta->setContents(content);
        ta->setTextType(Okular::TextAnnotation::InPlace);
        ta->setInplaceIntent(inplaceIntent);
        // set alignment
        if (m_annotElement.hasAttribute(QStringLiteral("align"))) {
            ta->setInplaceAlignment(m_annotElement.attribute(QStringLiteral("align")).toInt());
        }
        // set font
        if (m_annotElement.hasAttribute(QStringLiteral("font"))) {
            QFont f;
            // Workaround broken old code that saved fonts incorrectly with extra backslashes
            QString fontString = m_annotElement.attribute(QStringLiteral("font"));
            if (fontString.count(QStringLiteral("\\\\,")) > 9) {
                fontString.replace(QStringLiteral("\\\\,"), QStringLiteral(","));
            }
            f.fromString(fontString);
            ta->setTextFont(f);
        }
        // set font color
        if (m_annotElement.hasAttribute(QStringLiteral("textColor"))) {
            if (inplaceIntent == Okular::TextAnnotation::TypeWriter) {
                ta->setTextColor(m_annotElement.attribute(QStringLiteral("textColor")));
            } else {
                ta->setTextColor(Qt::black);
            }
        }
        // set width
        if (m_annotElement.hasAttribute(QStringLiteral("width"))) {
            ta->style().setWidth(m_annotElement.attribute(QStringLiteral("width")).toDouble());
        }
        // set boundary
        rect.left = qMin(startpoint.x, point.x);
        rect.top = qMin(startpoint.y, point.y);
        rect.right = qMax(startpoint.x, point.x);
        rect.bottom = qMax(startpoint.y, point.y);
        qCDebug(OkularUiDebug).nospace() << "xyScale=" << xscale << "," << yscale;
        static const int padding = 2;
        const QFontMetricsF mf(ta->textFont());
        const QRectF rcf =
            mf.boundingRect(Okular::NormalizedRect(rect.left, rect.top, 1.0, 1.0).geometry((int)pagewidth, (int)pageheight).adjusted(padding, padding, -padding, -padding), Qt::AlignTop | Qt::AlignLeft | Qt::TextWordWrap, ta->contents());
        rect.right = qMax(rect.right, rect.left + (rcf.width() + padding * 2) / pagewidth);
        rect.bottom = qMax(rect.bottom, rect.top + (rcf.height() + padding * 2) / pageheight);
        ta->window().setSummary(summary);
    }

    QList<Okular::Annotation *> end() override
    {
        // find out annotation's description node
        if (m_annotElement.isNull()) {
            m_creationCompleted = false;
            clicked = false;
            return QList<Okular::Annotation *>();
        }

        // find out annotation's type
        Okular::Annotation *ann = nullptr;
        const QString typeString = m_annotElement.attribute(QStringLiteral("type"));
        // create InPlace TextAnnotation from path
        if (typeString == QLatin1String("FreeText")) {
            addInPlaceTextAnnotation(ann, i18n("Inline Note"), QString(), Okular::TextAnnotation::Unknown);
        } else if (typeString == QLatin1String("Typewriter")) {
            addInPlaceTextAnnotation(ann, i18n("Text"), QString(), Okular::TextAnnotation::TypeWriter);
            rect.right = qMin(1.0, qMax(rect.right, rect.left + 220.0 / xscale));
            rect.bottom = qMin(1.0, qMax(rect.bottom, rect.top + 72.0 / yscale));
        } else if (typeString == QLatin1String("Text")) {
            Okular::TextAnnotation *ta = new Okular::TextAnnotation();
            ann = ta;
            ta->setTextType(Okular::TextAnnotation::Linked);
            ta->setTextIcon(iconName);
            // ta->window.flags &= ~(Okular::Annotation::Hidden);
            const double iconhei = 0.03;
            rect.left = point.x;
            rect.top = point.y;
            rect.right = rect.left + iconhei;
            rect.bottom = rect.top + iconhei * xscale / yscale;
            ta->window().setSummary(i18n("Pop-up Note"));
        }
        // create StampAnnotation from path
        else if (typeString == QLatin1String("Stamp")) {
            Okular::StampAnnotation *sa = new Okular::StampAnnotation();
            ann = sa;
            sa->setStampIconName(iconName);
            // set boundary
            rect.left = qMin(startpoint.x, point.x);
            rect.top = qMin(startpoint.y, point.y);
            rect.right = qMax(startpoint.x, point.x);
            rect.bottom = qMax(startpoint.y, point.y);
            const QRectF rcf = rect.geometry((int)xscale, (int)yscale);
            const int ml = (rcf.bottomRight() - rcf.topLeft()).toPoint().manhattanLength();
            if (ml <= QApplication::startDragDistance()) {
                const double stampxscale = pixmap.width() / xscale;
                const double stampyscale = pixmap.height() / yscale;
                if (center) {
                    rect.left = point.x - stampxscale / 2;
                    rect.top = point.y - stampyscale / 2;
                } else {
                    rect.left = point.x;
                    rect.top = point.y;
                }
                rect.right = rect.left + stampxscale;
                rect.bottom = rect.top + stampyscale;
            }
        }
        // create GeomAnnotation
        else if (typeString == QLatin1String("GeomSquare") || typeString == QLatin1String("GeomCircle")) {
            Okular::GeomAnnotation *ga = new Okular::GeomAnnotation();
            ann = ga;
            // set the type
            if (typeString == QLatin1String("GeomSquare")) {
                ga->setGeometricalType(Okular::GeomAnnotation::InscribedSquare);
            } else {
                ga->setGeometricalType(Okular::GeomAnnotation::InscribedCircle);
            }
            if (m_annotElement.hasAttribute(QStringLiteral("width"))) {
                ann->style().setWidth(m_annotElement.attribute(QStringLiteral("width")).toDouble());
            }
            if (m_annotElement.attribute(QStringLiteral("lineStyle")) == QLatin1String("dashed")) {
                ann->style().setLineStyle(Okular::Annotation::Dashed);
            }
            if (m_annotElement.hasAttribute(QStringLiteral("innerColor"))) {
                ga->setGeometricalInnerColor(QColor(m_annotElement.attribute(QStringLiteral("innerColor"))));
            }
            // set boundary
            rect.left = qMin(startpoint.x, point.x);
            rect.top = qMin(startpoint.y, point.y);
            rect.right = qMax(startpoint.x, point.x);
            rect.bottom = qMax(startpoint.y, point.y);
        }

        m_creationCompleted = false;
        clicked = false;

        // safety check
        if (!ann) {
            return QList<Okular::Annotation *>();
        }

        // set common attributes
        ann->style().setColor(m_annotElement.hasAttribute(QStringLiteral("color")) ? m_annotElement.attribute(QStringLiteral("color")) : m_engineColor);
        if (m_annotElement.hasAttribute(QStringLiteral("opacity"))) {
            ann->style().setOpacity(m_annotElement.attribute(QStringLiteral("opacity"), QStringLiteral("1.0")).toDouble());
        }

        // set the bounding rectangle, and make sure that the newly created
        // annotation lies within the page by translating it if necessary
        if (rect.right > 1) {
            rect.left -= rect.right - 1;
            rect.right = 1;
        }
        if (rect.bottom > 1) {
            rect.top -= rect.bottom - 1;
            rect.bottom = 1;
        }
        ann->setBoundingRectangle(rect);

        // return annotation
        return {ann};
    }

protected:
    bool clicked;
    bool m_block;
    double xscale, yscale;
    Okular::NormalizedRect rect;
    Okular::NormalizedPoint startpoint;
    Okular::NormalizedPoint point;

private:
    QPixmap pixmap;
    QString hoverIconName, iconName;
    int size;
    double pagewidth, pageheight;
    bool center;
    PageView *pageView = nullptr;
};

class PickPointEngineSignature : public PickPointEngine
{
#if HAVE_NEW_SIGNATURE_API
public:
    explicit PickPointEngineSignature(SignaturePartUtils::SigningInformation *info)
        : PickPointEngine(nullptr, {})
        , m_page(nullptr)
        , m_aborted(false)
        , m_signingInformation(info)
    {
        m_block = true;
    }

    QRect event(EventType type, Button button, Modifiers modifiers, double nX, double nY, double xScale, double yScale, const Okular::Page *page) override
    {
        m_page = page;
        return PickPointEngine::event(type, button, modifiers, nX, nY, xScale, yScale, page);
    }

    QList<Okular::Annotation *> end() override
    {
        rect.left = qMin(startpoint.x, point.x);
        rect.top = qMin(startpoint.y, point.y);
        rect.right = qMax(startpoint.x, point.x);
        rect.bottom = qMax(startpoint.y, point.y);

        clicked = false;

        // find out annotation's type
        Okular::SignatureAnnotation *ann = new Okular::SignatureAnnotation();
        ann->setFlags(ann->flags() | Okular::Annotation::FixedRotation);

        const QString nameToShow = m_signingInformation->certificate->subjectInfo(Okular::CertificateInfo::CommonNameOrEmail, Okular::CertificateInfo::EmptyString::TranslatedNotAvailable);
        const QString datetime = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm:ss t"));
        const QString signatureText = i18n("Signed by: %1\n\nDate: %2", nameToShow, datetime);

        m_creationCompleted = false;
        clicked = false;

        ann->setLeftText(nameToShow);
        ann->setText(signatureText);
        ann->setImagePath(m_signingInformation->backgroundImagePath);

#if HAVE_AUTOMATIC_SIGNATURE_FONT_SIZE
        // 0 means "Chose an appropriate size"
        ann->setLeftFontSize(0);
        ann->setFontSize(0);
#endif

        // set the bounding rectangle, and make sure that the newly created
        // annotation lies within the page by translating it if necessary
        if (rect.right > 1) {
            rect.left -= rect.right - 1;
            rect.right = 1;
        }
        if (rect.bottom > 1) {
            rect.top -= rect.bottom - 1;
            rect.bottom = 1;
        }
        ann->setBoundingRectangle(rect);

        return {ann};
    }

    bool isAccepted() const
    {
        return !m_aborted && !m_signingInformation->certificate->nickName().isEmpty();
    }

    bool isAborted() const
    {
        return m_aborted;
    }

private:
    const Okular::Page *m_page;

    bool m_aborted;
    SignaturePartUtils::SigningInformation *m_signingInformation;
#else
public:
    PickPointEngineSignature(Okular::Document *document, PageView *pageView, SignaturePartUtils::SigningInformation *info)
        : PickPointEngine(pageView, {})
        , m_document(document)
        , m_page(nullptr)
        , m_pageView(pageView)
        , m_startOver(false)
        , m_aborted(false)
        , m_signingInformation(info)
    {
        m_block = true;
    }

    QRect event(EventType type, Button button, Modifiers modifiers, double nX, double nY, double xScale, double yScale, const Okular::Page *page) override
    {
        m_page = page;
        return PickPointEngine::event(type, button, modifiers, nX, nY, xScale, yScale, page);
    }

    QList<Okular::Annotation *> end() override
    {
        m_startOver = false;
        rect.left = qMin(startpoint.x, point.x);
        rect.top = qMin(startpoint.y, point.y);
        rect.right = qMax(startpoint.x, point.x);
        rect.bottom = qMax(startpoint.y, point.y);

        // FIXME this is a bit arbitrary, try to figure out a better rule, potentially based in cm and not pixels?
        if (rect.width() * m_page->width() < 100 || rect.height() * m_page->height() < 100) {
            const KMessageBox::ButtonCode answer = KMessageBox::questionTwoActions(
                m_pageView,
                xi18nc("@info", "A signature of this size may be too small to read. If you would like to create a potentially more readable signature, press <interface>Start over</interface> and draw a bigger rectangle."),
                QString(),
                KGuiItem(i18nc("@action:button", "Start Over")),
                KGuiItem(i18nc("@action:button", "Sign")),
                QStringLiteral("TooSmallDigitalSignatureQuestion"));
            if (answer == KMessageBox::PrimaryAction) {
                m_startOver = true;
                return {};
            }
        }
        m_creationCompleted = false;
        clicked = false;

        return {};
    }

    bool isAccepted() const
    {
        return !m_aborted && !m_signingInformation->certificate->nickName().isEmpty();
    }

    bool userWantsToStartOver() const
    {
        return m_startOver;
    }

    bool isAborted() const
    {
        return m_aborted;
    }

    std::pair<Okular::SigningResult, QString> sign(const QString &newFilePath)
    {
        Okular::NewSignatureData data;
        data.setCertNickname(m_signingInformation->certificate->nickName());
        data.setCertSubjectCommonName(m_signingInformation->certificate->subjectInfo(Okular::CertificateInfo::CommonNameOrEmail, Okular::CertificateInfo::EmptyString::TranslatedNotAvailable));
        data.setPassword(m_signingInformation->certificatePassword);
        data.setDocumentPassword(m_signingInformation->documentPassword);
        data.setPage(m_page->number());
        data.setBoundingRectangle(rect);
        data.setReason(m_signingInformation->reason);
        data.setLocation(m_signingInformation->location);
        data.setBackgroundImagePath(m_signingInformation->backgroundImagePath);
        return m_document->sign(data, newFilePath);
    }

    SignaturePartUtils::SigningInformation *signingInformation() const
    {
        return m_signingInformation;
    }

private:
    Okular::Document *m_document;
    const Okular::Page *m_page;
    PageView *m_pageView;

    bool m_startOver;
    bool m_aborted;
    SignaturePartUtils::SigningInformation *m_signingInformation;
#endif
};

/** @short PolyLineEngine */
class PolyLineEngine : public AnnotatorEngine
{
public:
    explicit PolyLineEngine(const QDomElement &engineElement)
        : AnnotatorEngine(engineElement)
        , last(false)
        , hasMovingPoint(false)
    {
        // parse engine specific attributes
        m_block = engineElement.attribute(QStringLiteral("block")) == QLatin1String("true");
        bool ok = true;
        // numofpoints represents the max number of points for the current
        // polygon/polyline, with a pair of exceptions:
        // -1 means: the polyline must close on the first point (polygon)
        // 0 means: construct as many points as you want, right-click
        //   to construct the last point
        numofpoints = engineElement.attribute(QStringLiteral("points")).toInt(&ok);
        if (!ok) {
            numofpoints = -1;
        }
    }

    static Okular::NormalizedPoint constrainAngle(const Okular::NormalizedPoint &p1, double x, double y, double xScale, double yScale, double angleIncrement)
    {
        // given the normalized point (x, y), return the closest point such that the line segment from p1 forms an angle
        // with the horizontal axis which is an integer multiple of angleIncrement on a reference area of size xScale x yScale
        double dist = sqrt(p1.distanceSqr(x, y, xScale, yScale));
        double angle = atan2((y - p1.y) * yScale, (x - p1.x) * xScale);
        double constrainedAngle = round(angle / angleIncrement) * angleIncrement;
        double offset = dist * sin(angle - constrainedAngle);
        x += offset * sin(constrainedAngle) / xScale;
        y -= offset * cos(constrainedAngle) / yScale;
        return Okular::NormalizedPoint(x, y);
    }

    QRect event(EventType type, Button button, Modifiers modifiers, double nX, double nY, double xScale, double yScale, const Okular::Page *page) override
    {
        if (page) {
            pagewidth = page->width();
        }

        const bool isStraightLine = numofpoints == 2 && m_annotElement.attribute(QStringLiteral("type")) == QLatin1String("Line");
        if (isStraightLine) {
            const auto updateEndpointAndPreview = [&] {
                if (modifiers.constrainRatioAndAngle) {
                    movingpoint = constrainAngle(newPoint, nX, nY, xScale, yScale, M_PI / 12.);
                } else {
                    movingpoint = Okular::NormalizedPoint(nX, nY);
                }
                const qreal width = qMax<qreal>(0.5, m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("2")).toDouble() * xScale / pagewidth);
                const int margin = qMax(3, qCeil(width * 6.0) + 2);
                return QRect(QPoint(qFloor(qMin(newPoint.x, movingpoint.x) * xScale), qFloor(qMin(newPoint.y, movingpoint.y) * yScale)),
                             QPoint(qCeil(qMax(newPoint.x, movingpoint.x) * xScale), qCeil(qMax(newPoint.y, movingpoint.y) * yScale)))
                    .adjusted(-margin, -margin, margin, margin);
            };

            if (type == Press && button == Left) {
                newPoint = Okular::NormalizedPoint(nX, nY);
                movingpoint = newPoint;
                m_isDragging = true;
                hasMovingPoint = true;
                movingrect = updateEndpointAndPreview();
                return movingrect;
            }
            if (type == Move && m_isDragging) {
                const QRect oldMovingRect = movingrect;
                movingrect = updateEndpointAndPreview();
                return oldMovingRect | movingrect;
            }
            if (type == Release && button == Left && m_isDragging) {
                const QRect oldMovingRect = movingrect;
                movingrect = updateEndpointAndPreview();
                points = {newPoint, movingpoint};
                rect = QRect(QPoint(qFloor(qMin(newPoint.x, movingpoint.x) * xScale), qFloor(qMin(newPoint.y, movingpoint.y) * yScale)),
                             QPoint(qCeil(qMax(newPoint.x, movingpoint.x) * xScale), qCeil(qMax(newPoint.y, movingpoint.y) * yScale)))
                            .adjusted(0, 0, 1, 1);
                normRect = Okular::NormalizedRect(rect, xScale, yScale);
                m_isDragging = false;
                hasMovingPoint = false;
                m_creationCompleted = true;
                return oldMovingRect | movingrect | rect;
            }
            return QRect();
        }

        // only proceed if pressing left button
        //            if ( button != Left )
        //                return rect;

        // Constrain to 15° steps, except first point of course.
        if (modifiers.constrainRatioAndAngle && !points.isEmpty()) {
            const Okular::NormalizedPoint constrainedPoint = constrainAngle(points.constLast(), nX, nY, xScale, yScale, M_PI / 12.);
            nX = constrainedPoint.x;
            nY = constrainedPoint.y;
        }
        // process button press
        if (type == Press) {
            newPoint.x = nX;
            newPoint.y = nY;
            movingpoint = newPoint;
            hasMovingPoint = true;
            if (button == Right) {
                last = true;
            }
        }
        // move the second point
        else if (type == Move) {
            movingpoint.x = nX;
            movingpoint.y = nY;
            const QRect oldmovingrect = movingrect;
            const Okular::NormalizedPoint anchor = points.isEmpty() ? newPoint : points.constLast();
            movingrect = QRect(QPoint(qFloor(qMin(anchor.x, movingpoint.x) * xScale), qFloor(qMin(anchor.y, movingpoint.y) * yScale)),
                               QPoint(qCeil(qMax(anchor.x, movingpoint.x) * xScale), qCeil(qMax(anchor.y, movingpoint.y) * yScale)))
                                  .adjusted(-3, -3, 3, 3);
            movingrect |= rect;
            hasMovingPoint = true;
            return oldmovingrect | movingrect;
        } else if (type == Release) {
            const Okular::NormalizedPoint tmppoint(nX, nY);
            if (fabs(tmppoint.x - newPoint.x) + fabs(tmppoint.y - newPoint.y) > 1e-2) {
                return rect;
            }

            if (numofpoints == -1 && points.count() > 1 && (fabs(points[0].x - newPoint.x) + fabs(points[0].y - newPoint.y) < 1e-2)) {
                last = true;
            } else {
                points.append(newPoint);
                rect |= QRect((int)(newPoint.x * xScale), (int)(newPoint.y * yScale), 1, 1);
            }
            movingpoint = newPoint;
            hasMovingPoint = true;
            // end creation if we have constructed the last point of enough points
            if (last || points.count() == numofpoints) {
                m_creationCompleted = true;
                last = false;
                normRect = Okular::NormalizedRect(rect, xScale, yScale);
            }
        }

        return rect;
    }

    void paint(QPainter *painter, double xScale, double yScale, const QRect & /*clipRect*/) override
    {
        if (points.count() < 1 && !hasMovingPoint) {
            return;
        }

        const bool isStraightLine = numofpoints == 2 && m_annotElement.attribute(QStringLiteral("type")) == QLatin1String("Line");
        const auto makeLinePen = [this, xScale] {
            const QColor color = m_annotElement.hasAttribute(QStringLiteral("color")) ? QColor(m_annotElement.attribute(QStringLiteral("color"))) : m_engineColor;
            const qreal width = m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("2")).toDouble() * xScale / pagewidth;
            const bool dashed = m_annotElement.attribute(QStringLiteral("lineStyle")) == QLatin1String("dashed");
            QPen pen(color, qMax<qreal>(0.5, width), dashed ? Qt::CustomDashLine : Qt::SolidLine, dashed ? Qt::FlatCap : Qt::SquareCap, Qt::MiterJoin);
            if (dashed) {
                // Qt dash lengths are in pen widths: same 2.5 / 1.5 ratio as the dashes written to the PDF
                pen.setDashPattern({2.5, 1.5});
            }
            return pen;
        };

        if (m_block && points.count() == 2) {
            const Okular::NormalizedPoint first = points[0];
            const Okular::NormalizedPoint second = points[1];
            // draw a semitransparent block around the 2 points
            painter->setPen(m_engineColor);
            painter->setBrush(QBrush(m_engineColor.lighter(), Qt::Dense4Pattern));
            painter->drawRect((int)(first.x * (double)xScale), (int)(first.y * (double)yScale), (int)((second.x - first.x) * (double)xScale), (int)((second.y - first.y) * (double)yScale));
        } else if (!points.isEmpty()) {
            // draw a polyline that connects the constructed points
            QPen pen(m_engineColor, 2);
            if (numofpoints == -1) {
                const QColor color = m_annotElement.hasAttribute(QStringLiteral("color")) ? QColor(m_annotElement.attribute(QStringLiteral("color"))) : m_engineColor;
                const qreal width = m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("2")).toDouble() * xScale / pagewidth;
                pen = QPen(color, qMax<qreal>(0.5, width));
            } else if (isStraightLine) {
                pen = makeLinePen();
            }
            painter->setPen(pen);
            for (int i = 1; i < points.count(); ++i) {
                painter->drawLine((int)(points[i - 1].x * (double)xScale), (int)(points[i - 1].y * (double)yScale), (int)(points[i].x * (double)xScale), (int)(points[i].y * (double)yScale));
            }
            painter->drawLine((int)(points.last().x * (double)xScale), (int)(points.last().y * (double)yScale), (int)(movingpoint.x * (double)xScale), (int)(movingpoint.y * (double)yScale));
        } else {
            QPen pen(m_engineColor, 2);
            if (numofpoints == -1) {
                const QColor color = m_annotElement.hasAttribute(QStringLiteral("color")) ? QColor(m_annotElement.attribute(QStringLiteral("color"))) : m_engineColor;
                const qreal width = m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("2")).toDouble() * xScale / pagewidth;
                pen = QPen(color, qMax<qreal>(0.5, width));
            } else if (isStraightLine) {
                pen = makeLinePen();
            }
            painter->setPen(pen);
            const QPointF start(newPoint.x * xScale, newPoint.y * yScale);
            const QPointF end(movingpoint.x * xScale, movingpoint.y * yScale);
            painter->drawLine(start, end);
            const int endStyle = m_annotElement.attribute(QStringLiteral("endStyle"), QStringLiteral("5")).toInt();
            const QLineF line(start, end);
            if (isStraightLine && line.length() > 0.0 && (endStyle == 3 || endStyle == 4 || endStyle == 7 || endStyle == 8)) {
                const QPointF direction = (end - start) / line.length();
                const QPointF perpendicular(-direction.y(), direction.x());
                const qreal size = qMin<qreal>(6.0 * m_annotElement.attribute(QStringLiteral("width"), QStringLiteral("2")).toDouble() * xScale / pagewidth, line.length() / 2.0);
                const qreal endDirection = endStyle == 7 || endStyle == 8 ? 1.0 : -1.0;
                const QPointF base = end + direction * (endDirection * size);
                painter->drawLine(base + perpendicular * (size / 2.0), end);
                painter->drawLine(end, base - perpendicular * (size / 2.0));
            }
        }
    }

    QList<Okular::Annotation *> end() override
    {
        m_creationCompleted = false;

        // find out annotation's description node
        if (m_annotElement.isNull()) {
            return QList<Okular::Annotation *>();
        }

        // find out annotation's type
        Okular::Annotation *ann = nullptr;
        const QString typeString = m_annotElement.attribute(QStringLiteral("type"));

        // create LineAnnotation from path.  GeomPolygon is the polygon tool's
        // historical XML name; it is the same closed LineAnnotation as Polygon.
        if (typeString == QLatin1String("Line") || typeString == QLatin1String("Polyline") || typeString == QLatin1String("Polygon") || typeString == QLatin1String("GeomPolygon")) {
            if (points.count() < 2) {
                return QList<Okular::Annotation *>();
            }

            // add note
            Okular::LineAnnotation *la = new Okular::LineAnnotation();
            ann = la;

            la->setLinePoints(points);

            if (numofpoints == -1) {
                la->setLineClosed(true);
                if (m_annotElement.hasAttribute(QStringLiteral("innerColor"))) {
                    la->setLineInnerColor(QColor(m_annotElement.attribute(QStringLiteral("innerColor"))));
                }
            } else if (numofpoints == 2) {
                if (m_annotElement.hasAttribute(QStringLiteral("leadFwd"))) {
                    la->setLineLeadingForwardPoint(m_annotElement.attribute(QStringLiteral("leadFwd")).toDouble());
                }
                if (m_annotElement.hasAttribute(QStringLiteral("leadBack"))) {
                    la->setLineLeadingBackwardPoint(m_annotElement.attribute(QStringLiteral("leadBack")).toDouble());
                }
            }
            if (m_annotElement.hasAttribute(QStringLiteral("startStyle"))) {
                la->setLineStartStyle((Okular::LineAnnotation::TermStyle)m_annotElement.attribute(QStringLiteral("startStyle")).toInt());
            }
            if (m_annotElement.hasAttribute(QStringLiteral("endStyle"))) {
                la->setLineEndStyle((Okular::LineAnnotation::TermStyle)m_annotElement.attribute(QStringLiteral("endStyle")).toInt());
            }

            la->setBoundingRectangle(normRect);
        }

        // safety check
        if (!ann) {
            return QList<Okular::Annotation *>();
        }

        if (m_annotElement.hasAttribute(QStringLiteral("width"))) {
            ann->style().setWidth(m_annotElement.attribute(QStringLiteral("width")).toDouble());
        }
        if (m_annotElement.attribute(QStringLiteral("lineStyle")) == QLatin1String("dashed")) {
            ann->style().setLineStyle(Okular::Annotation::Dashed);
        }

        // set common attributes
        ann->style().setColor(m_annotElement.hasAttribute(QStringLiteral("color")) ? m_annotElement.attribute(QStringLiteral("color")) : m_engineColor);
        if (m_annotElement.hasAttribute(QStringLiteral("opacity"))) {
            ann->style().setOpacity(m_annotElement.attribute(QStringLiteral("opacity"), QStringLiteral("1.0")).toDouble());
        }
        // return annotation

        return {ann};
    }

private:
    QList<Okular::NormalizedPoint> points;
    Okular::NormalizedPoint newPoint;
    Okular::NormalizedPoint movingpoint;
    QRect rect;
    QRect movingrect;
    Okular::NormalizedRect normRect;
    bool m_block;
    bool last;
    int numofpoints;
    bool hasMovingPoint;
    bool m_isDragging = false;
    double pagewidth = 1.0;
};

/** @short TextSelectorEngine */
class TextSelectorEngine : public AnnotatorEngine
{
public:
    TextSelectorEngine(const QDomElement &engineElement, PageView *pageView)
        : AnnotatorEngine(engineElement)
        , m_pageView(pageView)
    {
        // parse engine specific attributes
    }

    QRect event(EventType type, Button button, Modifiers /*modifiers*/, double nX, double nY, double xScale, double yScale, const Okular::Page * /*page*/) override
    {
        // only proceed if pressing left button
        if (button != Left) {
            return QRect();
        }

        if (type == Press) {
            lastPoint.x = nX;
            lastPoint.y = nY;
            const QRect oldrect = rect;
            rect = QRect();
            return oldrect;
        } else if (type == Move) {
            if (item()) {
                const QPoint selectionStart((int)(lastPoint.x * item()->uncroppedWidth()), (int)(lastPoint.y * item()->uncroppedHeight()));
                const QPoint selectionEnd((int)(nX * item()->uncroppedWidth()), (int)(nY * item()->uncroppedHeight()));
                selection.reset();
                std::unique_ptr<Okular::RegularAreaRect> newselection = m_pageView->textSelectionForItem(item(), selectionStart, selectionEnd);
                if (newselection && !newselection->isEmpty()) {
                    const QList<QRect> geom = newselection->geometry((int)xScale, (int)yScale);
                    QRect newrect;
                    for (const QRect &r : geom) {
                        if (newrect.isNull()) {
                            newrect = r;
                        } else {
                            newrect |= r;
                        }
                    }
                    rect = newrect;
                    selection = std::move(newselection);
                }
            }
        } else if (type == Release) {
            m_creationCompleted = true;
        }
        return rect;
    }

    void paint(QPainter *painter, double xScale, double yScale, const QRect & /*clipRect*/) override
    {
        if (selection) {
            painter->setPen(Qt::NoPen);
            QColor col = m_engineColor;
            col.setAlphaF(0.5);
            painter->setBrush(col);
            for (const Okular::NormalizedRect &r : std::as_const(*selection)) {
                painter->drawRect(r.geometry((int)xScale, (int)yScale));
            }
        }
    }

    QList<Okular::Annotation *> end() override
    {
        m_creationCompleted = false;

        // safety checks
        if (m_annotElement.isNull() || !selection) {
            return QList<Okular::Annotation *>();
        }

        // find out annotation's type
        Okular::Annotation *ann = nullptr;
        const QString typeString = m_annotElement.attribute(QStringLiteral("type"));

        Okular::HighlightAnnotation::HighlightType type = Okular::HighlightAnnotation::Highlight;
        bool typevalid = false;
        // create HighlightAnnotation's from the selected area
        if (typeString == QLatin1String("Highlight")) {
            type = Okular::HighlightAnnotation::Highlight;
            typevalid = true;
        } else if (typeString == QLatin1String("Squiggly")) {
            type = Okular::HighlightAnnotation::Squiggly;
            typevalid = true;
        } else if (typeString == QLatin1String("Underline")) {
            type = Okular::HighlightAnnotation::Underline;
            typevalid = true;
        } else if (typeString == QLatin1String("StrikeOut")) {
            type = Okular::HighlightAnnotation::StrikeOut;
            typevalid = true;
        }
        if (typevalid) {
            Okular::HighlightAnnotation *ha = new Okular::HighlightAnnotation();
            ha->setHighlightType(type);
            ha->setBoundingRectangle(Okular::NormalizedRect(rect, item()->uncroppedWidth(), item()->uncroppedHeight()));

            const Okular::Page *pg = item()->page();
            QString selectedText = pg->text(selection.get(), Okular::TextPage::CentralPixelTextAreaInclusionBehaviour);
            selectedText = selectedText.replace(QStringLiteral("-\n"), QString());
            selectedText = selectedText.replace(QLatin1Char('\n'), QLatin1Char(' '));
            selectedText = selectedText.simplified();
            ha->setContents(selectedText);

            for (const Okular::NormalizedRect &r : std::as_const(*selection)) {
                Okular::HighlightAnnotation::Quad q;
                q.setCapStart(false);
                q.setCapEnd(false);
                q.setFeather(1.0);
                q.setPoint(Okular::NormalizedPoint(r.left, r.bottom), 0);
                q.setPoint(Okular::NormalizedPoint(r.right, r.bottom), 1);
                q.setPoint(Okular::NormalizedPoint(r.right, r.top), 2);
                q.setPoint(Okular::NormalizedPoint(r.left, r.top), 3);
                ha->highlightQuads().append(q);
            }
            ann = ha;
        }

        selection.reset();

        // safety check
        if (!ann) {
            return QList<Okular::Annotation *>();
        }

        // set common attributes
        ann->style().setColor(m_annotElement.hasAttribute(QStringLiteral("color")) ? m_annotElement.attribute(QStringLiteral("color")) : m_engineColor);
        if (m_annotElement.hasAttribute(QStringLiteral("opacity"))) {
            ann->style().setOpacity(m_annotElement.attribute(QStringLiteral("opacity"), QStringLiteral("1.0")).toDouble());
        }

        // return annotations
        return {ann};
    }

    QCursor cursor() const override
    {
        return Qt::IBeamCursor;
    }

private:
    // data
    PageView *m_pageView;
    // TODO: support more pages
    std::unique_ptr<Okular::RegularAreaRect> selection;
    Okular::NormalizedPoint lastPoint;
    QRect rect;
};

/** @short AnnotationTools*/
class AnnotationTools
{
public:
    AnnotationTools()
        : m_toolsCount(0)
    {
    }

    void setTools(const QStringList &tools)
    {
        // Populate m_toolsDefinition
        m_toolsCount = 0;
        m_toolsDefinition.clear();
        QDomElement root = m_toolsDefinition.createElement(QStringLiteral("root"));
        m_toolsDefinition.appendChild(root);
        for (const QString &toolXml : tools) {
            QDomDocument entryParser;
            if (entryParser.setContent(toolXml)) {
                root.appendChild(m_toolsDefinition.importNode(entryParser.documentElement(), true));
                m_toolsCount++;
            } else {
                qCWarning(OkularUiDebug) << "Skipping malformed tool XML in AnnotationTools setting";
            }
        }
    }

    QStringList toStringList()
    {
        QStringList tools;
        QDomElement toolElement = m_toolsDefinition.documentElement().firstChildElement();
        QString str;
        QTextStream stream(&str);
        while (!toolElement.isNull()) {
            str.clear();
            toolElement.save(stream, -1 /* indent disabled */);
            tools << str;
            toolElement = toolElement.nextSiblingElement();
        }
        return tools;
    }

    QDomElement tool(int toolId)
    {
        QDomElement toolElement = m_toolsDefinition.documentElement().firstChildElement();
        while (!toolElement.isNull() && toolElement.attribute(QStringLiteral("id")).toInt() != toolId) {
            toolElement = toolElement.nextSiblingElement();
        }
        return toolElement; // can return a null element
    }

    void appendTool(QDomElement toolElement)
    {
        toolElement = toolElement.cloneNode().toElement();
        toolElement.setAttribute(QStringLiteral("id"), ++m_toolsCount);
        m_toolsDefinition.documentElement().appendChild(toolElement);
    }

    bool updateTool(QDomElement newToolElement, int toolId)
    {
        QDomElement toolElement = tool(toolId);
        if (toolElement.isNull()) {
            return false;
        }
        newToolElement = newToolElement.cloneNode().toElement();
        newToolElement.setAttribute(QStringLiteral("id"), toolId);
        QDomNode oldTool = m_toolsDefinition.documentElement().replaceChild(newToolElement, toolElement);
        return !oldTool.isNull();
    }

    int findToolId(const QString &type)
    {
        int toolId = -1;
        if (type.isEmpty()) {
            return -1;
        }
        // FIXME: search from left. currently searching from right side as a workaround to avoid matching
        // straight line tools to the arrow tool, which is also of type straight-line
        QDomElement toolElement = m_toolsDefinition.documentElement().lastChildElement();
        while (!toolElement.isNull() && toolElement.attribute(QStringLiteral("type")) != type) {
            toolElement = toolElement.previousSiblingElement();
        }
        if (!toolElement.isNull() && toolElement.hasAttribute(QStringLiteral("id"))) {
            bool ok;
            toolId = toolElement.attribute(QStringLiteral("id")).toInt(&ok);
            if (!ok) {
                return -1;
            }
        }
        return toolId;
    }

private:
    QDomDocument m_toolsDefinition;
    int m_toolsCount;
};

/** PageViewAnnotator **/
const int PageViewAnnotator::STAMP_TOOL_ID = 14;

PageViewAnnotator::PageViewAnnotator(PageView *parent, Okular::Document *storage)
    : QObject(parent)
    , m_document(storage)
    , m_pageView(parent)
    , m_actionHandler(nullptr)
    , m_engine(nullptr)
    , m_builtinToolsDefinition(nullptr)
    , m_quickToolsDefinition(nullptr)
    , m_continuousMode(true)
    , m_constrainRatioAndAngle(false)
    , m_signatureMode(false)
    , m_lastToolsDefinition(nullptr)
    , m_lastToolId(-1)
    , m_lockedItem(nullptr)
{
    reparseConfig();
    reparseBuiltinToolsConfig();
    reparseQuickToolsConfig();
    connect(Okular::Settings::self(), &Okular::Settings::builtinAnnotationToolsChanged, this, &PageViewAnnotator::reparseBuiltinToolsConfig);
    connect(Okular::Settings::self(), &Okular::Settings::quickAnnotationToolsChanged, this, &PageViewAnnotator::reparseQuickToolsConfig, Qt::QueuedConnection);

    // Color indicator overlay (small circle, top-right of viewport)
    m_colorIndicator = new QWidget(m_pageView->viewport());
    m_colorIndicator->setFixedSize(24, 24);
    m_colorIndicator->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_colorIndicator->hide();

    m_colorIndicatorTimer = new QTimer(this);
    m_colorIndicatorTimer->setSingleShot(true);
    m_colorIndicatorTimer->setInterval(1500);
    connect(m_colorIndicatorTimer, &QTimer::timeout, m_colorIndicator, &QWidget::hide);
}

void PageViewAnnotator::reparseConfig()
{
    m_continuousMode = Okular::Settings::annotationContinuousMode();

    if (Okular::Settings::identityAuthor().isEmpty()) {
        detachAnnotation();
    }
}

void PageViewAnnotator::reparseBuiltinToolsConfig()
{
    // Read tool list from configuration. It's a list of XML <tool></tool> elements
    if (!m_builtinToolsDefinition) {
        m_builtinToolsDefinition = new AnnotationTools();
    }
    m_builtinToolsDefinition->setTools(Okular::Settings::builtinAnnotationTools());
    if (m_builtinToolsDefinition->tool(15).isNull()) {
        QDomDocument toolDocument;
        toolDocument.setContent(QStringLiteral("<tool type=\"ink\" name=\"Freeform Highlighter\"><engine type=\"SmoothLine\" color=\"#ffff00\"><annotation type=\"Ink\" color=\"#ffff00\" opacity=\"0.35\" width=\"16\"/></engine></tool>"));
        m_builtinToolsDefinition->appendTool(toolDocument.documentElement());
    }

    if (m_actionHandler) {
        m_actionHandler->reparseBuiltinToolsConfig();
    }
}

void PageViewAnnotator::reparseQuickToolsConfig()
{
    // Read tool list from configuration. It's a list of XML <tool></tool> elements
    if (!m_quickToolsDefinition) {
        m_quickToolsDefinition = new AnnotationTools();
    }
    m_quickToolsDefinition->setTools(Okular::Settings::quickAnnotationTools());

    if (m_actionHandler) {
        m_actionHandler->reparseQuickToolsConfig();
    }
}

PageViewAnnotator::~PageViewAnnotator()
{
    if (m_typewriterEditor) {
        m_typewriterEditor->removeEventFilter(this);
        m_typewriterEditor->deleteLater();
        m_typewriterEditor = nullptr;
        m_typewriterAnnotation = nullptr;
    }
    delete m_engine;
    delete m_builtinToolsDefinition;
    delete m_quickToolsDefinition;
}

bool PageViewAnnotator::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_typewriterEditor) {
        if (event->type() == QEvent::FocusOut) {
            finishTypewriterTextEdit();
        } else if (event->type() == QEvent::KeyPress) {
            const auto *keyEvent = static_cast<QKeyEvent *>(event);
            if (keyEvent->key() == Qt::Key_Escape || (keyEvent->key() == Qt::Key_Return && keyEvent->modifiers().testFlag(Qt::ControlModifier))) {
                finishTypewriterTextEdit();
                return true;
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void PageViewAnnotator::startTypewriterTextEdit(Okular::TextAnnotation *annotation, PageViewItem *pageViewItem)
{
    finishTypewriterTextEdit();
    if (!annotation || !pageViewItem) {
        return;
    }

    // v1: the in-place editor is axis aligned.  Editing a rotated annotation
    // through it would call setBoundingRectangle() and erase the angle.
    if (!qFuzzyIsNull(annotation->frame().rotation)) {
        return;
    }

    const double pageWidth = pageViewItem->uncroppedWidth();
    const double pageHeight = pageViewItem->uncroppedHeight();
    const QRect initialEditorRect = Okular::AnnotationUtils::annotationGeometry(annotation, pageWidth, pageHeight);
    const QPoint pageOrigin = pageViewItem->uncroppedGeometry().topLeft() - m_pageView->contentAreaPosition();
    const QRect editorRect = QRect(pageOrigin.x() + initialEditorRect.left(), pageOrigin.y() + initialEditorRect.top(), initialEditorRect.width(), initialEditorRect.height());

    auto *editor = new QPlainTextEdit(m_pageView->viewport());
    editor->setObjectName(QStringLiteral("typewriterTextEditor"));
    editor->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    editor->setFont(annotation->textFont());
    editor->setPlainText(annotation->contents());
    editor->setFrameStyle(QFrame::NoFrame);
    editor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    editor->document()->setDocumentMargin(0);
    editor->setAutoFillBackground(false);
    editor->setAttribute(Qt::WA_TranslucentBackground);

    const QColor textColor = annotation->textColor().isValid() ? annotation->textColor() : annotation->style().color();
    QPalette palette = editor->palette();
    palette.setColor(QPalette::Text, textColor);
    palette.setColor(QPalette::Base, Qt::transparent);
    palette.setColor(QPalette::Window, Qt::transparent);
    palette.setColor(QPalette::WindowText, textColor);
    editor->setPalette(palette);
    editor->setStyleSheet(QStringLiteral("QPlainTextEdit#typewriterTextEditor { color: %1; background: transparent; border: 1px solid rgba(39, 191, 214, 170); padding: 0px; margin: 0px; selection-background-color: rgba(39, 191, 214, 120); }").arg(textColor.name(QColor::HexRgb)));

    auto syncEditorToAnnotationGeometry = [this, annotation, pageViewItem, editor]() {
        if (!annotation || !pageViewItem || !editor || m_typewriterEditor != editor) {
            return;
        }

        const double pageWidth = pageViewItem->uncroppedWidth();
        const double pageHeight = pageViewItem->uncroppedHeight();
        const int padding = 4;
        const int minSize = 24;

        // Measure the unwrapped width of the content so the occupying box grows
        // with the amount of text (two words -> narrow box, ten words -> wider
        // box). documentSize().width() cannot be used directly because WidgetWidth
        // wrapping clamps it to the editor's current width.
        const QFontMetricsF mf(editor->font());
        int contentWidth = 0;
        const QString text = editor->document()->toPlainText();
        for (const QString &line : text.split(QLatin1Char('\n'))) {
            contentWidth = qMax(contentWidth, qCeil(mf.horizontalAdvance(line)));
        }

        // Never let the box leave the page horizontally: clamp the width to the
        // page width so the text wraps within the page instead of overflowing it.
        const int maxTextWidth = qMax<int>(minSize, static_cast<int>(pageWidth) - 2 * padding);
        const int desiredWidth = qBound(minSize, contentWidth + padding * 2, maxTextWidth);

        editor->setLineWrapMode(QPlainTextEdit::WidgetWidth);

        // Set the wrap width first so the document layout height reflects wrapping
        // at this width (clamped to the page so text never overflows horizontally).
        const QPoint contentTopLeft = pageViewItem->uncroppedGeometry().topLeft() - m_pageView->contentAreaPosition();
        const Okular::NormalizedRect currentBounds = annotation->boundingRectangle();
        double left = qBound(0.0, currentBounds.left, 1.0);
        double top = qBound(0.0, currentBounds.top, 1.0);
        editor->setGeometry(QRect(contentTopLeft.x() + qRound(left * pageWidth), contentTopLeft.y() + qRound(top * pageHeight), desiredWidth, editor->height()));

        // Height grows with the number of lines (pressing Enter adds a row).
        const QSizeF docSize = editor->document()->documentLayout()->documentSize();
        const int desiredHeight = qMax(minSize, qCeil(docSize.height()) + padding * 2);

        // Clamp to the page so the text never leaves the page area, nudging the
        // anchor back if the box would exceed the right or bottom edge.
        double right = qMin(1.0, left + desiredWidth / pageWidth);
        double bottom = qMin(1.0, top + desiredHeight / pageHeight);
        if (right > 1.0 - 1e-6) {
            left = qMax(0.0, 1.0 - desiredWidth / pageWidth);
            right = 1.0;
        }
        if (bottom > 1.0 - 1e-6) {
            top = qMax(0.0, 1.0 - desiredHeight / pageHeight);
            bottom = 1.0;
        }
        const Okular::NormalizedRect updatedBounds(left, top, right, bottom);
        annotation->setBoundingRectangle(updatedBounds);

        const QRect newEditorRect(QPoint(contentTopLeft.x() + qRound(left * pageWidth), contentTopLeft.y() + qRound(top * pageHeight)), QSize(desiredWidth, desiredHeight));
        editor->setGeometry(newEditorRect);
    };

    connect(editor, &QPlainTextEdit::textChanged, editor, syncEditorToAnnotationGeometry);
    editor->setGeometry(editorRect);
    syncEditorToAnnotationGeometry();

    m_typewriterEditor = editor;
    m_typewriterAnnotation = annotation;
    m_typewriterPageNumber = pageViewItem->pageNumber();
    editor->installEventFilter(this);
    editor->show();
    editor->setFocus(Qt::OtherFocusReason);
}

void PageViewAnnotator::finishTypewriterTextEdit()
{
    if (!m_typewriterEditor) {
        m_typewriterAnnotation = nullptr;
        m_typewriterPageNumber = -1;
        return;
    }

    QPlainTextEdit *editor = m_typewriterEditor.data();
    editor->removeEventFilter(this);
    m_typewriterEditor = nullptr;

    Okular::TextAnnotation *annotation = m_typewriterAnnotation;
    const int pageNumber = m_typewriterPageNumber;
    m_typewriterAnnotation = nullptr;
    m_typewriterPageNumber = -1;

    if (annotation && pageNumber >= 0 && m_document->canModifyPageAnnotation(annotation)) {
        const QString text = editor->toPlainText();
        const bool isEmpty = text.trimmed().isEmpty();
        const bool annotationWasEmpty = annotation->contents().trimmed().isEmpty();

        if (isEmpty && annotationWasEmpty) {
            // Newly created empty typewriter annotation: canceling the edit should remove it.
            m_document->removePageAnnotation(pageNumber, annotation);
        } else {
            if (text != annotation->contents()) {
                // Preserve the annotation when the temporary editor closes: only the editor is transient.
                m_document->editPageAnnotationContents(pageNumber, annotation, text, editor->textCursor().position(), 0, 0);
            }
            const QColor color = annotation->textColor().isValid() ? annotation->textColor() : annotation->style().color();
            if (color.isValid()) {
                Okular::AnnotationColorHistory::addRecentColor(color);
            }
        }
    }

    editor->hide();
    editor->deleteLater();
    m_pageView->updateCursor();
}

void PageViewAnnotator::setSignatureMode(bool enabled)
{
    m_signatureMode = enabled;
}

bool PageViewAnnotator::signatureMode() const
{
    return m_signatureMode;
}

void PageViewAnnotator::startSigning(SignaturePartUtils::SigningInformation *info)
{
    m_signatureMode = true;
#if HAVE_NEW_SIGNATURE_API
    m_engine = new PickPointEngineSignature(info);
#else
    m_engine = new PickPointEngineSignature(m_document, m_pageView, info);
#endif
}

bool PageViewAnnotator::active() const
{
    return (m_engine != nullptr) || m_signatureMode;
}

void PageViewAnnotator::setEraserMode(bool enabled)
{
    if (enabled && m_temporaryPreviousEngine && m_temporaryRightButtonHeld && eraserMode()) {
        Q_EMIT toolActive(true);
        m_pageView->updateCursor();
        return;
    }
    if (m_temporaryPreviousEngine) {
        endTemporaryEraser(true);
    }
    if (eraserMode() == enabled) {
        return;
    }
    if (auto *oldEraser = dynamic_cast<EraserEngine *>(m_engine)) {
        for (const auto &[pageItem, rect] : oldEraser->cancelGesture()) {
            if (pageItem) {
                m_pageView->viewport()->update(rect.translated(pageItem->uncroppedGeometry().topLeft()).translated(-m_pageView->contentAreaPosition()));
            }
        }
    }
    if (m_engine) {
        delete m_engine;
        m_engine = nullptr;
    }
    m_lockedItem = nullptr;
    if (m_lastDrawnRect.isValid()) {
        m_pageView->viewport()->update(m_lastDrawnRect.translated(-m_pageView->contentAreaPosition()));
        m_lastDrawnRect = {};
    }
    if (enabled) {
        m_engine = new EraserEngine(m_document, m_eraserWidth);
    }
    Q_EMIT toolActive(enabled || m_signatureMode);
    m_pageView->updateCursor();
}

bool PageViewAnnotator::eraserMode() const
{
    return dynamic_cast<EraserEngine *>(m_engine) != nullptr;
}

void PageViewAnnotator::setEraserWidth(double width)
{
    m_eraserWidth = qBound(1.0, width, 64.0);
    if (!eraserMode()) {
        return;
    }

    if (auto *oldEraser = dynamic_cast<EraserEngine *>(m_engine)) {
        for (const auto &[pageItem, rect] : oldEraser->cancelGesture()) {
            if (pageItem) {
                m_pageView->viewport()->update(rect.translated(pageItem->uncroppedGeometry().topLeft()).translated(-m_pageView->contentAreaPosition()));
            }
        }
    }
    if (m_engine) {
        delete m_engine;
    }
    m_engine = new EraserEngine(m_document, m_eraserWidth);
    m_lockedItem = nullptr;
    if (m_lastDrawnRect.isValid()) {
        m_pageView->viewport()->update(m_lastDrawnRect.translated(-m_pageView->contentAreaPosition()));
        m_lastDrawnRect = {};
    }
    m_pageView->updateCursor();
}

double PageViewAnnotator::eraserWidth() const
{
    return m_eraserWidth;
}

void PageViewAnnotator::setAnnotationSelectionMode(bool enabled)
{
    m_pageView->setAnnotationSelectionMode(enabled);
}

void PageViewAnnotator::setAnnotationSelectionMode(bool enabled, bool lassoMode, bool annotationOnly)
{
    m_pageView->setAnnotationSelectionMode(enabled, lassoMode, annotationOnly);
}

bool PageViewAnnotator::beginTemporarySelectionTool()
{
    return m_actionHandler && m_actionHandler->beginTemporaryTool(AnnotationActionHandler::TemporaryTool::Select);
}

bool PageViewAnnotator::beginTemporaryEraserTool()
{
    return m_actionHandler && m_actionHandler->beginTemporaryTool(AnnotationActionHandler::TemporaryTool::Eraser);
}

void PageViewAnnotator::endTemporaryTool()
{
    if (m_actionHandler) {
        m_actionHandler->endTemporaryTool();
    }
}

bool PageViewAnnotator::usesRightButtonForTemporaryEraser() const
{
    return m_temporaryPreviousEngine || dynamic_cast<const SmoothPathEngine *>(m_engine);
}

bool PageViewAnnotator::annotating() const
{
    return active() && m_lockedItem;
}

QCursor PageViewAnnotator::cursor() const
{
    return m_engine ? m_engine->cursor() : Qt::CrossCursor;
}

QRect PageViewAnnotator::performRouteMouseOrTabletEvent(const AnnotatorEngine::EventType eventType, const AnnotatorEngine::Button button, const AnnotatorEngine::Modifiers modifiers, const QPointF pos, PageViewItem *item)
{
    const ScopedAnnotationViewportMovementBlock viewportMovementBlock(m_document);

    // creationCompleted is intended to be set by event(), handled subsequently by end(), and cleared within end().
    // If it's set here, we recursed for some reason (e.g., stacked event loop).
    // Just bail out, all we want to do is already on stack.
    if (m_engine && m_engine->creationCompleted()) {
        return QRect();
    }

    if (button == AnnotatorEngine::Right && eventType == AnnotatorEngine::Press && !m_temporaryRightButtonHeld && dynamic_cast<SmoothPathEngine *>(m_engine)) {
        bool activateEraserAction = false;
        if (!m_lockedItem) {
            m_temporaryPreviousEngine.reset(m_engine);
            m_temporaryPreviousLockedItem = m_lockedItem;
            m_temporaryPreviousDrawnRect = m_lastDrawnRect;
            m_engine = new EraserEngine(m_document, m_eraserWidth);
            m_lockedItem = nullptr;
            m_lastDrawnRect = {};
            m_pageView->updateCursor();
            activateEraserAction = true;
        }
        m_temporaryRightButtonHeld = true;
        if (activateEraserAction) {
            beginTemporaryEraserTool();
        }
    }

    if (m_temporaryRightButtonHeld && !m_temporaryPreviousEngine && button == AnnotatorEngine::Right) {
        if (eventType == AnnotatorEngine::Release) {
            m_temporaryRightButtonHeld = false;
        }
        return QRect();
    }

    const bool temporaryEraserRelease = m_temporaryPreviousEngine && button == AnnotatorEngine::Right && eventType == AnnotatorEngine::Release;
    const AnnotatorEngine::Button routedButton = m_temporaryPreviousEngine && button == AnnotatorEngine::Right ? AnnotatorEngine::Left : button;

    // if the right mouse button was pressed, we simply do nothing. In this way, we are still editing the annotation
    // and so this function will receive and process the right mouse button release event too. If we detach now the annotation tool,
    // the release event will be processed by the PageView class which would create the annotation property widget, and we do not want this.
    if (button == AnnotatorEngine::Right && eventType == AnnotatorEngine::Press && !m_temporaryPreviousEngine) {
        return QRect();
    } else if (button == AnnotatorEngine::Right && eventType == AnnotatorEngine::Release && !m_temporaryPreviousEngine) {
        detachAnnotation();
        return QRect();
    }

    const bool isEraser = eraserMode();
    const auto repaintClearedEraser = [this] {
        auto *eraser = dynamic_cast<EraserEngine *>(m_engine);
        if (!eraser) {
            return;
        }
        for (const auto &[pageItem, rect] : eraser->takeClearedOverlayRegions()) {
            if (pageItem) {
                m_pageView->viewport()->update(rect.translated(pageItem->uncroppedGeometry().topLeft()).translated(-m_pageView->contentAreaPosition()));
            }
        }
    };
    if (isEraser && m_lockedItem != item) {
        m_lockedItem = item;
        m_engine->setItem(item);
        static_cast<EraserEngine *>(m_engine)->resetSweep();
    }
    if (isEraser && !item) {
        const QRect oldRect = m_lastDrawnRect;
        m_engine->event(eventType, routedButton, modifiers, 0.0, 0.0, 0.0, 0.0, nullptr);
        repaintClearedEraser();
        m_lastDrawnRect = {};
        if (oldRect.isValid()) {
            m_pageView->viewport()->update(oldRect.translated(-m_pageView->contentAreaPosition()));
        }
        if (temporaryEraserRelease) {
            endTemporaryEraser(false);
            m_temporaryRightButtonHeld = false;
        }
        return oldRect;
    }

    // 1. lock engine to current item
    if (!m_lockedItem && eventType == AnnotatorEngine::Press) {
        m_lockedItem = item;
        m_engine->setItem(m_lockedItem);
    }
    if (!m_lockedItem) {
        if (temporaryEraserRelease) {
            endTemporaryEraser(false);
            m_temporaryRightButtonHeld = false;
        }
        return QRect();
    }

    // find out normalized mouse coords inside current item
    const QRect &itemRect = m_lockedItem->uncroppedGeometry();
    const QPointF eventPos = m_pageView->contentAreaPoint(pos);
    const double nX = qBound(0.0, m_lockedItem->absToPageX(eventPos.x()), 1.0);
    const double nY = qBound(0.0, m_lockedItem->absToPageY(eventPos.y()), 1.0);

    QRect modifiedRect;

    // 2. use engine to perform operations
    const QRect paintRect = m_engine->event(eventType, routedButton, modifiers, nX, nY, itemRect.width(), itemRect.height(), m_lockedItem->page());
    if (isEraser && eventType == AnnotatorEngine::Release) {
        repaintClearedEraser();
    }

    // 3. update absolute extents rect and send paint event(s)
    if (paintRect.isValid()) {
        // 3.1. unite old and new painting regions
        QRegion compoundRegion(m_lastDrawnRect);
        m_lastDrawnRect = paintRect;
        m_lastDrawnRect.translate(itemRect.left(), itemRect.top());
        // 3.2. decompose paint region in rects and send paint events
        const QRegion rgn = compoundRegion.united(m_lastDrawnRect);
        const QPoint areaPos = m_pageView->contentAreaPosition();
        for (const QRect &r : rgn) {
            m_pageView->viewport()->update(r.translated(-areaPos));
        }
        modifiedRect = compoundRegion.boundingRect() | m_lastDrawnRect;
    }

    // 4. if engine has finished, apply Annotation to the page
    if (m_engine->creationCompleted()) {
        const QList<Okular::Annotation *> annotations = m_engine->end();

        QString pendingFreehandAnnotationName;
        // attach the newly filled annotations to the page
        for (Okular::Annotation *annotation : annotations) {
            if (!annotation) {
                continue;
            }

            annotation->setCreationDate(QDateTime::currentDateTime());
            annotation->setModificationDate(QDateTime::currentDateTime());
            annotation->setAuthor(Okular::Settings::identityAuthor());
            m_document->addPageAnnotation(m_lockedItem->pageNumber(), annotation);
            if (dynamic_cast<Okular::InkAnnotation *>(annotation)) {
                pendingFreehandAnnotationName = annotation->uniqueName();
                Okular::LatencyLog::strokeCommitted(m_lockedItem->pageNumber(), m_document->page(m_lockedItem->pageNumber())->annotationGeneration());
            }

            if (auto *textAnnotation = dynamic_cast<Okular::TextAnnotation *>(annotation);
                textAnnotation && textAnnotation->textType() == Okular::TextAnnotation::InPlace && textAnnotation->inplaceIntent() == Okular::TextAnnotation::TypeWriter) {
                startTypewriterTextEdit(textAnnotation, m_lockedItem);
            } else if (annotation->subType() != Okular::Annotation::AStamp) {
                const QColor color = annotation->style().color();
                if (color.isValid()) {
                    Okular::AnnotationColorHistory::addRecentColor(color);
                }
            }

#if HAVE_NEW_SIGNATURE_API
            if (auto signatureAnnotation = dynamic_cast<Okular::SignatureAnnotation *>(annotation)) {
                m_pageView->startSigning(signatureAnnotation);
                // We cannot undo adding a signature annotation
                // clear the undo stack so we don't offer it to the user
                m_document->clearHistory();
            }
#endif

            if (annotation->openDialogAfterCreation()) {
                m_pageView->openAnnotationWindow(annotation, m_lockedItem->pageNumber());
            }
        }

        if (signatureMode()) {
            const auto signEngine = static_cast<PickPointEngineSignature *>(m_engine);

#if !HAVE_NEW_SIGNATURE_API
            if (signEngine->userWantsToStartOver()) {
                auto singingInfo = signEngine->signingInformation();
                delete m_engine;
                m_engine = new PickPointEngineSignature(m_document, m_pageView, singingInfo);
                return {};
            } else if (signEngine->isAccepted()) {
                const QString newFilePath = SignaturePartUtils::getFileNameForNewSignedFile(m_pageView, m_document);

                if (!newFilePath.isEmpty()) {
                    const std::pair<Okular::SigningResult, QString> result = static_cast<PickPointEngineSignature *>(m_engine)->sign(newFilePath);
                    switch (result.first) {
                    case Okular::SigningSuccess: {
                        Q_EMIT m_pageView->requestOpenNewlySignedFile(newFilePath, m_lockedItem->pageNumber() + 1);
                        break;
                    }
                    case Okular::FieldAlreadySigned: // We should not end up here
                    case Okular::KeyMissing:
                    case Okular::InternalSigningError:
                        KMessageBox::detailedError(m_pageView, errorString(result.first, static_cast<int>(result.first)), result.second);
                        break;
                    case Okular::GenericSigningError:
                        KMessageBox::detailedError(m_pageView, errorString(result.first, newFilePath), result.second);
                        break;
                    case Okular::UserCancelled:
                        break;
                    case Okular::BadPassphrase:
                        KMessageBox::detailedError(m_pageView, errorString(result.first, {}), result.second);
                        break;
                    case Okular::SignatureWriteFailed:
                        KMessageBox::detailedError(m_pageView, errorString(result.first, newFilePath), result.second);
                        break;
                    }
                }
                // Exit the signature mode.
                setSignatureMode(false);
                selectBuiltinTool(-1);
            }
#else
            if (signEngine->isAccepted()) {
                // Exit the signature mode.
                setSignatureMode(false);
                selectBuiltinTool(-1);
            }
#endif

            else if (signEngine->isAborted()) {
                // Exit the signature mode.
                setSignatureMode(false);
                selectBuiltinTool(-1);
            }
            m_continuousMode = false;
        }

        if (auto *smoothEngine = dynamic_cast<SmoothPathEngine *>(m_engine); smoothEngine && !pendingFreehandAnnotationName.isEmpty()) {
            PendingFreehandHandoff handoff;
            handoff.path = std::make_unique<SmoothPath>(smoothEngine->endSmoothPath());
            handoff.item = m_lockedItem;
            handoff.rect = smoothEngine->liveBounds().translated(m_lockedItem->uncroppedGeometry().topLeft());
            handoff.pageNumber = m_lockedItem->pageNumber();
            handoff.annotationGeneration = m_document->page(handoff.pageNumber)->annotationGeneration();
            handoff.id = ++m_nextPendingFreehandHandoffId;
            handoff.timeout = new QTimer(this);
            handoff.timeout->setSingleShot(true);
            connect(handoff.timeout, &QTimer::timeout, this, [this, id = handoff.id, timeout = handoff.timeout] {
                auto it = std::find_if(m_pendingFreehandHandoffs.begin(), m_pendingFreehandHandoffs.end(), [id](const PendingFreehandHandoff &entry) { return entry.id == id; });
                if (it == m_pendingFreehandHandoffs.end()) {
                    timeout->deleteLater();
                    return;
                }
                const QRect repaintRect = it->rect;
                Okular::LatencyLog::write("LATE", QStringLiteral("page %1: no page image 5s after a stroke, removing its preview").arg(it->pageNumber));
                m_pendingFreehandHandoffs.erase(it);
                timeout->deleteLater();
                m_pageView->viewport()->update(repaintRect.translated(-m_pageView->contentAreaPosition()));
            });
            handoff.timeout->start(5000);
            // Self-healing: the stroke is only painted here until the page render that contains it arrives. If that render
            // was dropped, ask for a fresh one. While one is still queued or running, asking again would only make a
            // slow machine render the page twice. The timer goes away together with the timeout above.
            auto *retry = new QTimer(handoff.timeout);
            connect(retry, &QTimer::timeout, this, [this, id = handoff.id] {
                const auto it = std::find_if(m_pendingFreehandHandoffs.cbegin(), m_pendingFreehandHandoffs.cend(), [id](const PendingFreehandHandoff &entry) { return entry.id == id; });
                if (it != m_pendingFreehandHandoffs.cend() && !m_document->hasPendingPixmapRequest(m_pageView, it->pageNumber)) {
                    Okular::LatencyLog::write("RETRY", QStringLiteral("page %1: render was dropped, asking again").arg(it->pageNumber));
                    m_document->refreshPixmaps(it->pageNumber);
                }
            });
            retry->start(1500);
            m_pendingFreehandHandoffs.push_back(std::move(handoff));
        }

        if (m_continuousMode) {
            selectLastTool();
        } else {
            detachAnnotation();
        }
    }

    if (temporaryEraserRelease) {
        endTemporaryEraser(false);
        m_temporaryRightButtonHeld = false;
    }
    return modifiedRect;
}

QRect PageViewAnnotator::routeMouseEvent(QMouseEvent *e, PageViewItem *item)
{
    AnnotatorEngine::EventType eventType;
    AnnotatorEngine::Button button;
    AnnotatorEngine::Modifiers modifiers;
    qreal pressure = 1.0;

    // figure out the event type and button
    AnnotatorEngine::decodeEvent(e, &eventType, &button);
    modifiers.pressure = pressure;
    Okular::LatencyLog::penEvent("mouse", e->type(), e->timestamp());

    // Constrain angle if action checked XOR shift button pressed.
    modifiers.constrainRatioAndAngle = (bool(constrainRatioAndAngleActive()) != bool(e->modifiers() & Qt::ShiftModifier));

    // a move without any button while the eraser is still "down" means its release was lost
    if (eventType == AnnotatorEngine::Move && e->buttons() == Qt::NoButton) {
        auto *eraser = dynamic_cast<EraserEngine *>(m_engine);
        if (eraser && eraser->isDown()) {
            performRouteMouseOrTabletEvent(AnnotatorEngine::Release, AnnotatorEngine::Left, modifiers, e->position(), item);
        }
    }

    return performRouteMouseOrTabletEvent(eventType, button, modifiers, e->position(), item);
}

QRect PageViewAnnotator::routeTabletEvent(QTabletEvent *e, PageViewItem *item, const QPoint localOriginInGlobal)
{
    // Unlike routeMouseEvent, routeTabletEvent must explicitly ignore events it doesn't care about so that
    // the corresponding mouse event will later be delivered.
    // a release over no page must still reach the engine, or the stroke is never finished
    if (!item && e->type() != QEvent::TabletRelease) {
        e->ignore();
        return QRect();
    }

    AnnotatorEngine::EventType eventType;
    AnnotatorEngine::Button button;
    AnnotatorEngine::Modifiers modifiers;
    qreal pressure = 1.0;

    AnnotatorEngine::decodeEvent(e, &eventType, &button, &pressure);
    modifiers.pressure = pressure;
    Okular::LatencyLog::penEvent("tablet", e->type(), e->timestamp());
    modifiers.constrainRatioAndAngle = (bool(constrainRatioAndAngleActive()) != bool(e->modifiers() & Qt::ShiftModifier));

    const QPointF globalPosF = e->globalPosition();
    const QPointF localPosF = globalPosF - localOriginInGlobal;
    return performRouteMouseOrTabletEvent(eventType, button, modifiers, localPosF, item);
}

bool PageViewAnnotator::annotationToolSupportsColor() const
{
    if (!m_actionHandler) {
        return false;
    }
    return m_actionHandler->annotationToolSupportsColor(m_actionHandler->checkedAnnotationTool());
}

bool PageViewAnnotator::routeKeyEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (m_temporaryPreviousEngine) {
            endTemporaryEraser(true);
            return true;
        }
        detachAnnotation();
        return true;
    }

    // Consume color-cycle shortcut when a non-color tool is active,
    // so it doesn't fall through to the page-view scroll handler.
    if (event->key() == Qt::Key_C) {
        if (!m_actionHandler) {
            return true;
        }
        if (!m_actionHandler->annotationToolSupportsColor(m_actionHandler->checkedAnnotationTool())) {
            return true;  // Pan / Select / Eraser / Stamp: do nothing
        }
    }

    return false;
}

bool PageViewAnnotator::routePaints(const QRect wantedRect) const
{
    bool paintsLive = m_engine && m_lockedItem && wantedRect.intersects(m_lastDrawnRect);
    if (const auto *smoothEngine = dynamic_cast<const SmoothPathEngine *>(m_engine); smoothEngine && m_lockedItem) {
        paintsLive = paintsLive || wantedRect.intersects(smoothEngine->liveBounds().translated(m_lockedItem->uncroppedGeometry().topLeft()));
    }
    const bool paintsPending = std::any_of(m_pendingFreehandHandoffs.cbegin(), m_pendingFreehandHandoffs.cend(), [&wantedRect](const PendingFreehandHandoff &handoff) {
        return handoff.path && handoff.item && wantedRect.intersects(handoff.rect);
    });
    const auto *eraser = dynamic_cast<const EraserEngine *>(m_engine);
    return paintsLive || paintsPending || (eraser && eraser->hasLiveStrokes(wantedRect));
}

void PageViewAnnotator::routePaint(QPainter *painter, const QRect paintRect)
{
    auto *eraser = dynamic_cast<EraserEngine *>(m_engine);
    if (eraser) {
        eraser->paintLiveStrokes(painter, paintRect);
    }
    if (!m_lockedItem && m_pendingFreehandHandoffs.empty()) {
        return;
    }

#ifndef NDEBUG
    // [DEBUG] draw the paint region if enabled
    if (Okular::Settings::debugDrawAnnotationRect()) {
        painter->drawRect(paintRect);
    }
#endif
    if (auto *smoothEngine = dynamic_cast<SmoothPathEngine *>(m_engine); smoothEngine && m_lockedItem) {
        const QPoint origin = m_lockedItem->uncroppedGeometry().topLeft();
        const QRect liveBounds = smoothEngine->liveBounds().translated(origin);
        const QRect clip = paintRect.intersected(liveBounds);
        if (clip.isValid()) {
            painter->save();
            painter->translate(origin);
            smoothEngine->paint(painter, m_lockedItem->uncroppedWidth(), m_lockedItem->uncroppedHeight(), clip.translated(-origin));
            painter->restore();
        }
    } else if (m_engine && m_lockedItem && paintRect.intersects(m_lastDrawnRect)) {
        const QRect &itemRect = m_lockedItem->uncroppedGeometry();
        painter->save();
        painter->translate(itemRect.topLeft());
        QRect annotRect = paintRect.intersected(m_lastDrawnRect);
        annotRect.translate(-itemRect.topLeft());
        m_engine->paint(painter, m_lockedItem->uncroppedWidth(), m_lockedItem->uncroppedHeight(), annotRect);
        painter->restore();
    }

    for (const PendingFreehandHandoff &handoff : m_pendingFreehandHandoffs) {
        if (!handoff.path || !handoff.item || !paintRect.intersects(handoff.rect)) {
            continue;
        }
        const QRect &itemRect = handoff.item->uncroppedGeometry();
        painter->save();
        painter->translate(itemRect.topLeft());
        handoff.path->paint(painter, handoff.item->uncroppedWidth(), handoff.item->uncroppedHeight());
        painter->restore();
    }
}

void PageViewAnnotator::cancelPendingFreehandHandoff()
{
    QRect repaintRect;
    for (PendingFreehandHandoff &handoff : m_pendingFreehandHandoffs) {
        repaintRect |= handoff.rect;
        if (handoff.timeout) {
            handoff.timeout->stop();
            handoff.timeout->deleteLater();
        }
    }
    m_pendingFreehandHandoffs.clear();
    if (repaintRect.isValid() && m_pageView->viewport()) {
        m_pageView->viewport()->update(repaintRect.translated(-m_pageView->contentAreaPosition()));
    }
}

void PageViewAnnotator::pendingFreehandPixmapChanged(int pageNumber, quint64 revision)
{
    QRect repaintRect;
    auto it = m_pendingFreehandHandoffs.begin();
    while (it != m_pendingFreehandHandoffs.end()) {
        if (it->pageNumber == pageNumber && it->annotationGeneration <= revision) {
            repaintRect |= it->rect;
            if (it->timeout) {
                it->timeout->stop();
                it->timeout->deleteLater();
            }
            it = m_pendingFreehandHandoffs.erase(it);
        } else {
            ++it;
        }
    }
    if (repaintRect.isValid()) {
        m_pageView->viewport()->update(repaintRect.translated(-m_pageView->contentAreaPosition()));
    }
}

void PageViewAnnotator::resetPageViewItems()
{
    if (m_engine) {
        m_engine->setItem(nullptr);
        if (auto *eraser = dynamic_cast<EraserEngine *>(m_engine)) {
            eraser->cancelGesture();
        }
    }
    m_lockedItem = nullptr;
    m_lastDrawnRect = {};
    cancelPendingFreehandHandoff();
}

void PageViewAnnotator::selectBuiltinTool(int toolId)
{
    selectTool(m_builtinToolsDefinition, toolId);
}

void PageViewAnnotator::selectQuickTool(int toolId)
{
    selectTool(m_quickToolsDefinition, toolId);
}

void PageViewAnnotator::selectTool(AnnotationTools *toolsDefinition, int toolId)
{
    Okular::LatencyLog::write("TOOL", QStringLiteral("selected tool %1 (-1 is none)").arg(toolId));
    if (m_temporaryPreviousEngine) {
        endTemporaryEraser(true);
    }

    const bool keepingTypewriterEditor = m_typewriterEditor
        && (toolId == -1 || (toolsDefinition && toolsDefinition->tool(toolId).attribute(QStringLiteral("type")) == QLatin1String("typewriter")));
    if (!keepingTypewriterEditor) {
        finishTypewriterTextEdit();
    }
    if (toolId > 0 && Okular::Settings::identityAuthor().isEmpty()) {
        // get default username from the kdelibs/kdecore/KUser
        KUser currentUser;
        QString userName = currentUser.property(KUser::FullName).toString();
        // ask the user for confirmation/change
        if (userName.isEmpty()) {
            bool ok = false;
            userName = QInputDialog::getText(m_pageView, i18n("Author name"), i18n("Author name for the annotation:"), QLineEdit::Normal, QString(), &ok);

            if (!ok) {
                return;
            }
        }
        // save the name
        Okular::Settings::setIdentityAuthor(userName);
        Okular::Settings::self()->save();
    }

    // terminate any previous operation
    QRect previousOverlayRect = m_lastDrawnRect;
    if (m_engine) {
        if (auto *smoothEngine = dynamic_cast<SmoothPathEngine *>(m_engine); smoothEngine && m_lockedItem) {
            previousOverlayRect |= smoothEngine->liveBounds().translated(m_lockedItem->uncroppedGeometry().topLeft());
        }
        if (auto *eraser = dynamic_cast<EraserEngine *>(m_engine)) {
            for (const auto &[pageItem, rect] : eraser->cancelGesture()) {
                if (pageItem) {
                    m_pageView->viewport()->update(rect.translated(pageItem->uncroppedGeometry().topLeft()).translated(-m_pageView->contentAreaPosition()));
                }
            }
        }
        delete m_engine;
        m_engine = nullptr;
    }
    m_lockedItem = nullptr;
    if (previousOverlayRect.isValid()) {
        m_pageView->viewport()->update(previousOverlayRect.translated(-m_pageView->contentAreaPosition()));
        m_lastDrawnRect = QRect();
    }

    // store current tool for later usage
    m_lastToolId = toolId;
    m_lastToolsDefinition = toolsDefinition;

    // handle tool deselection
    if (toolId == -1) {
        m_pageView->displayMessage(QString());
        m_pageView->updateCursor();
        Q_EMIT toolActive(false);
        return;
    }

    // for the selected tool create the Engine
    QDomElement toolElement = toolsDefinition->tool(toolId);
    if (!toolElement.isNull()) {
        // parse tool properties
        QDomElement engineElement = toolElement.firstChildElement(QStringLiteral("engine"));
        if (!engineElement.isNull()) {
            // create the AnnotatorEngine
            QString type = engineElement.attribute(QStringLiteral("type"));
            if (type == QLatin1String("SmoothLine")) {
                m_engine = new SmoothPathEngine(engineElement);
            } else if (type == QLatin1String("PickPoint")) {
                m_engine = new PickPointEngine(m_pageView, engineElement);
            } else if (type == QLatin1String("PolyLine")) {
                m_engine = new PolyLineEngine(engineElement);
            } else if (type == QLatin1String("TextSelector")) {
                m_engine = new TextSelectorEngine(engineElement, m_pageView);
            } else {
                qCWarning(OkularUiDebug).nospace() << "tools.xml: engine type:'" << type << "' is not defined!";
            }

            if (m_engine) {
                const QString annotationType = toolElement.attribute(QStringLiteral("type"));
                if (annotationType == QLatin1String("ink")) {
                    m_engine->setCursor(penToolCursor());
                } else if (annotationType == QLatin1String("typewriter")) {
                    m_engine->setCursor(Qt::IBeamCursor);
                }
            }

        }

        // consistency warning
        if (!m_engine) {
            qCWarning(OkularUiDebug) << "tools.xml: couldn't find good engine description. check xml.";
        }

        m_pageView->updateCursor();
    }

    Q_EMIT toolActive(true);
}

void PageViewAnnotator::endTemporaryEraser(bool cancel)
{
    if (!m_temporaryPreviousEngine) {
        return;
    }

    const QRect eraserRect = m_lastDrawnRect;
    if (cancel) {
        if (auto *eraser = dynamic_cast<EraserEngine *>(m_engine)) {
            for (const auto &[pageItem, rect] : eraser->cancelGesture()) {
                if (pageItem) {
                    m_pageView->viewport()->update(rect.translated(pageItem->uncroppedGeometry().topLeft()).translated(-m_pageView->contentAreaPosition()));
                }
            }
        }
    }

    delete m_engine;
    m_engine = m_temporaryPreviousEngine.release();
    m_lockedItem = m_temporaryPreviousLockedItem;
    m_lastDrawnRect = m_temporaryPreviousDrawnRect;
    m_temporaryPreviousLockedItem = nullptr;
    m_temporaryPreviousDrawnRect = {};
    m_temporaryRightButtonHeld = false;

    if (eraserRect.isValid()) {
        m_pageView->viewport()->update(eraserRect.translated(-m_pageView->contentAreaPosition()));
    }
    m_pageView->updateCursor();
    endTemporaryTool();
}

void PageViewAnnotator::selectLastTool()
{
    selectTool(m_lastToolsDefinition, m_lastToolId);
}

void PageViewAnnotator::selectStampTool(const QString &stampSymbol)
{
    QDomElement toolElement = builtinTool(STAMP_TOOL_ID);
    QDomElement engineElement = toolElement.firstChildElement(QStringLiteral("engine"));
    QDomElement annotationElement = engineElement.firstChildElement(QStringLiteral("annotation"));
    engineElement.setAttribute(QStringLiteral("hoverIcon"), stampSymbol);
    annotationElement.setAttribute(QStringLiteral("icon"), stampSymbol);
    saveBuiltinAnnotationTools();
    selectBuiltinTool(STAMP_TOOL_ID);
}

void PageViewAnnotator::detachAnnotation()
{
    if (m_lastToolId == -1) {
        return;
    }
    selectBuiltinTool(-1);
    if (!signatureMode()) {
        if (m_actionHandler) {
            m_actionHandler->deselectAllAnnotationActions();
        }
    } else {
        m_pageView->displayMessage(QString());
        setSignatureMode(false);
    }
}

QString PageViewAnnotator::defaultToolName(const QDomElement &toolElement)
{
    const QString annotType = toolElement.attribute(QStringLiteral("type"));

    if (annotType == QLatin1String("ellipse")) {
        return i18n("Ellipse");
    } else if (annotType == QLatin1String("highlight")) {
        return i18n("Highlighter");
    } else if (annotType == QLatin1String("ink")) {
        return i18n("Freehand Line");
    } else if (annotType == QLatin1String("note-inline")) {
        return i18n("Inline Note");
    } else if (annotType == QLatin1String("note-linked")) {
        return i18n("Pop-up Note");
    } else if (annotType == QLatin1String("polygon")) {
        return i18n("Polygon");
    } else if (annotType == QLatin1String("rectangle")) {
        return i18n("Rectangle");
    } else if (annotType == QLatin1String("squiggly")) {
        return i18n("Squiggle");
    } else if (annotType == QLatin1String("stamp")) {
        return i18n("Stamp");
    } else if (annotType == QLatin1String("straight-line")) {
        return i18n("Straight Line");
    } else if (annotType == QLatin1String("strikeout")) {
        return i18n("Strike out");
    } else if (annotType == QLatin1String("underline")) {
        return i18n("Underline");
    } else if (annotType == QLatin1String("typewriter")) {
        return i18n("Typewriter");
    } else {
        return QString();
    }
}

QPixmap PageViewAnnotator::makeToolPixmap(const QDomElement &toolElement)
{
    QPixmap pixmap(32 * qApp->devicePixelRatio(), 32 * qApp->devicePixelRatio());
    pixmap.setDevicePixelRatio(qApp->devicePixelRatio());
    const QString annotType = toolElement.attribute(QStringLiteral("type"));

    // Load HiDPI variant on HiDPI screen
    QString imageVariant;
    if (qApp->devicePixelRatio() > 1.05) {
        imageVariant = QStringLiteral("@2x");
    }

    // Load base pixmap. We'll draw on top of it
    pixmap.load(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-base-okular") + imageVariant + QStringLiteral(".png")));

    /* Parse color, innerColor and icon (if present) */
    QColor engineColor, innerColor, textColor, annotColor;
    QString icon;
    QDomNodeList engineNodeList = toolElement.elementsByTagName(QStringLiteral("engine"));
    if (engineNodeList.size() > 0) {
        QDomElement engineEl = engineNodeList.item(0).toElement();
        if (!engineEl.isNull() && engineEl.hasAttribute(QStringLiteral("color"))) {
            engineColor = QColor(engineEl.attribute(QStringLiteral("color")));
        }
    }
    QDomNodeList annotationNodeList = toolElement.elementsByTagName(QStringLiteral("annotation"));
    if (annotationNodeList.size() > 0) {
        QDomElement annotationEl = annotationNodeList.item(0).toElement();
        if (!annotationEl.isNull()) {
            if (annotationEl.hasAttribute(QStringLiteral("color"))) {
                annotColor = annotationEl.attribute(QStringLiteral("color"));
            }
            if (annotationEl.hasAttribute(QStringLiteral("innerColor"))) {
                innerColor = QColor(annotationEl.attribute(QStringLiteral("innerColor")));
            }
            if (annotationEl.hasAttribute(QStringLiteral("textColor"))) {
                textColor = QColor(annotationEl.attribute(QStringLiteral("textColor")));
            }
            if (annotationEl.hasAttribute(QStringLiteral("icon"))) {
                icon = annotationEl.attribute(QStringLiteral("icon"));
            }
        }
    }

    QPainter p(&pixmap);

    if (annotType == QLatin1String("ellipse")) {
        p.setRenderHint(QPainter::Antialiasing);
        if (innerColor.isValid()) {
            p.setBrush(innerColor);
        }
        p.setPen(QPen(engineColor, 2));
        p.drawEllipse(2, 7, 21, 14);
    } else if (annotType == QLatin1String("highlight")) {
        QImage overlay(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-highlighter-okular-colorizable") + imageVariant + QStringLiteral(".png")));
        QImage colorizedOverlay = overlay;
        GuiUtils::colorizeImage(colorizedOverlay, engineColor);

        p.drawImage(QPoint(0, 0), colorizedOverlay);   // Trail
        p.drawImage(QPoint(0, -32), overlay);          // Text + Shadow (uncolorized)
        p.drawImage(QPoint(0, -64), colorizedOverlay); // Pen
    } else if (annotType == QLatin1String("ink")) {
        QImage overlay(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-ink-okular-colorizable") + imageVariant + QStringLiteral(".png")));
        QImage colorizedOverlay = overlay;
        GuiUtils::colorizeImage(colorizedOverlay, engineColor);

        p.drawImage(QPoint(0, 0), colorizedOverlay);   // Trail
        p.drawImage(QPoint(0, -32), overlay);          // Shadow (uncolorized)
        p.drawImage(QPoint(0, -64), colorizedOverlay); // Pen
    } else if (annotType == QLatin1String("note-inline")) {
        QImage overlay(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-note-inline-okular-colorizable") + imageVariant + QStringLiteral(".png")));
        GuiUtils::colorizeImage(overlay, engineColor);
        p.drawImage(QPoint(0, 0), overlay);
    } else if (annotType == QLatin1String("note-linked")) {
        QImage overlay(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-note-okular-colorizable") + imageVariant + QStringLiteral(".png")));
        GuiUtils::colorizeImage(overlay, engineColor);
        p.drawImage(QPoint(0, 0), overlay);
    } else if (annotType == QLatin1String("polygon")) {
        QPainterPath path;
        path.moveTo(0, 7);
        path.lineTo(19, 7);
        path.lineTo(19, 14);
        path.lineTo(23, 14);
        path.lineTo(23, 20);
        path.lineTo(0, 20);
        if (innerColor.isValid()) {
            p.setBrush(innerColor);
        }
        p.setPen(QPen(engineColor, 1));
        p.drawPath(path);
    } else if (annotType == QLatin1String("rectangle")) {
        p.setRenderHint(QPainter::Antialiasing);
        if (innerColor.isValid()) {
            p.setBrush(innerColor);
        }
        p.setPen(QPen(engineColor, 2));
        p.drawRect(2, 7, 21, 14);
    } else if (annotType == QLatin1String("squiggly")) {
        QPen pen(engineColor, 1);
        pen.setDashPattern({1, 1});
        p.setPen(pen);
        p.drawLine(1, 13, 16, 13);
        p.drawLine(2, 14, 15, 14);
        p.drawLine(0, 20, 19, 20);
        p.drawLine(1, 21, 18, 21);
    } else if (annotType == QLatin1String("stamp")) {
        QPixmap stamp = Okular::AnnotationUtils::loadStamp(icon, QSize(16, 16), Qt::IgnoreAspectRatio);
        p.setRenderHint(QPainter::Antialiasing);
        p.drawPixmap(16, 14, stamp);
    } else if (annotType == QLatin1String("straight-line")) {
        QPainterPath path;
        path.moveTo(1, 8);
        path.lineTo(20, 8);
        path.lineTo(1, 27);
        path.lineTo(20, 27);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(engineColor, 1));
        p.drawPath(path); // TODO To be discussed: This is not a straight line!
    } else if (annotType == QLatin1String("strikeout")) {
        p.setPen(QPen(engineColor, 1));
        p.drawLine(1, 10, 16, 10);
        p.drawLine(0, 17, 19, 17);
    } else if (annotType == QLatin1String("underline")) {
        p.setPen(QPen(engineColor, 1));
        p.drawLine(1, 13, 16, 13);
        p.drawLine(0, 20, 19, 20);
    } else if (annotType == QLatin1String("typewriter")) {
        QImage overlay(QStandardPaths::locate(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics/tool-typewriter-okular-colorizable") + imageVariant + QStringLiteral(".png")));
        GuiUtils::colorizeImage(overlay, textColor);
        p.drawImage(QPoint(-2, 2), overlay);
    } else {
        /* Unrecognized annotation type -- It shouldn't happen */
        p.setPen(QPen(engineColor));
        p.drawText(QPoint(20, 31), QStringLiteral("?"));
    }

    return pixmap;
}

void PageViewAnnotator::setupActions(KActionCollection *ac)
{
    if (!m_actionHandler) {
        m_actionHandler = new AnnotationActionHandler(this, ac);
    }
}

void PageViewAnnotator::setupActionsPostGUIActivated()
{
    m_actionHandler->setupAnnotationToolBarVisibilityAction();
}

bool PageViewAnnotator::continuousMode()
{
    return m_continuousMode;
}

void PageViewAnnotator::setContinuousMode(bool enabled)
{
    m_continuousMode = enabled;
    Okular::Settings::setAnnotationContinuousMode(enabled);
    Okular::Settings::self()->save();
}

bool PageViewAnnotator::constrainRatioAndAngleActive()
{
    return m_constrainRatioAndAngle;
}

void PageViewAnnotator::setConstrainRatioAndAngle(bool enabled)
{
    m_constrainRatioAndAngle = enabled;
}

void PageViewAnnotator::setToolsEnabled(bool enabled)
{
    if (m_actionHandler) {
        m_actionHandler->setToolsEnabled(enabled);
    }
}

void PageViewAnnotator::setTextToolsEnabled(bool enabled)
{
    if (m_actionHandler) {
        m_actionHandler->setTextToolsEnabled(enabled);
    }
}

void PageViewAnnotator::saveBuiltinAnnotationTools()
{
    Okular::Settings::setBuiltinAnnotationTools(m_builtinToolsDefinition->toStringList());
    Okular::Settings::self()->save();
}

QDomElement PageViewAnnotator::builtinTool(int toolId)
{
    return m_builtinToolsDefinition->tool(toolId);
}

QDomElement PageViewAnnotator::quickTool(int toolId)
{
    return m_quickToolsDefinition->tool(toolId);
}

QDomElement PageViewAnnotator::currentEngineElement()
{
    return m_builtinToolsDefinition->tool(m_lastToolId).firstChildElement(QStringLiteral("engine"));
}

QDomElement PageViewAnnotator::currentAnnotationElement()
{
    return currentEngineElement().firstChildElement(QStringLiteral("annotation"));
}

void PageViewAnnotator::setAnnotationWidth(double width)
{
    if (eraserMode()) {
        setEraserWidth(width);
        return;
    }
    currentAnnotationElement().setAttribute(QStringLiteral("width"), QString::number(width));
    saveBuiltinAnnotationTools();
    selectLastTool();
}

void PageViewAnnotator::setDrawingToolWidthPixels(double width)
{
    if (eraserMode()) {
        setEraserWidth(width);
        return;
    }
    currentAnnotationElement().setAttribute(QStringLiteral("width"), QString::number(width * 0.75));
    saveBuiltinAnnotationTools();
    selectLastTool();
}

void PageViewAnnotator::setAnnotationColor(const QColor &color)
{
    currentEngineElement().setAttribute(QStringLiteral("color"), color.name(QColor::HexRgb));
    QDomElement annotationElement = currentAnnotationElement();
    QString annotType = annotationElement.attribute(QStringLiteral("type"));
    if (annotType == QLatin1String("Typewriter")) {
        annotationElement.setAttribute(QStringLiteral("textColor"), color.name(QColor::HexRgb));
    } else {
        annotationElement.setAttribute(QStringLiteral("color"), color.name(QColor::HexRgb));
    }
    saveBuiltinAnnotationTools();
    selectLastTool();

    showColorIndicator(color);
}

void PageViewAnnotator::showColorIndicator(const QColor &color)
{
    if (!m_colorIndicator) {
        return;
    }
    m_colorIndicator->setStyleSheet(QStringLiteral(
        "background-color: %1; "
        "border: 1px solid #000000; "
        "border-radius: 12px;").arg(color.name(QColor::HexRgb)));
    m_colorIndicator->move(m_pageView->viewport()->width() - m_colorIndicator->width() - 6, 6);
    m_colorIndicator->show();
    m_colorIndicator->raise();
    m_colorIndicatorTimer->start();
}

void PageViewAnnotator::setAnnotationInnerColor(const QColor &color)
{
    QDomElement annotationElement = currentAnnotationElement();
    if (!color.isValid()) {
        annotationElement.removeAttribute(QStringLiteral("innerColor"));
    } else {
        annotationElement.setAttribute(QStringLiteral("innerColor"), color.name(QColor::HexArgb));
    }
    saveBuiltinAnnotationTools();
    selectLastTool();
}

void PageViewAnnotator::setAnnotationOpacity(double opacity)
{
    currentAnnotationElement().setAttribute(QStringLiteral("opacity"), QString::number(opacity));
    saveBuiltinAnnotationTools();
    selectLastTool();
}

void PageViewAnnotator::setAnnotationLineStyle(bool dashed)
{
    QDomElement annotationElement = currentAnnotationElement();
    if (dashed) {
        annotationElement.setAttribute(QStringLiteral("lineStyle"), QStringLiteral("dashed"));
    } else {
        annotationElement.removeAttribute(QStringLiteral("lineStyle"));
    }
    saveBuiltinAnnotationTools();
    selectLastTool();
}

void PageViewAnnotator::setAnnotationFont(const QFont &font)
{
    currentAnnotationElement().setAttribute(QStringLiteral("font"), font.toString());
    saveBuiltinAnnotationTools();
    selectLastTool();
}

bool PageViewAnnotator::showAnnotationSettings(const QList<Okular::Annotation *> &annotations, int pageNumber, QWidget *anchorWidget)
{
    return m_actionHandler && m_actionHandler->showAnnotationSettings(m_document, annotations, pageNumber, anchorWidget);
}

void PageViewAnnotator::addToQuickAnnotations()
{
    QDomElement sourceToolElement = m_builtinToolsDefinition->tool(m_lastToolId);
    if (sourceToolElement.isNull()) {
        return;
    }

    // set custom name for quick annotation
    bool ok = false;
    QString itemText = QInputDialog::getText(m_pageView, i18n("Add favorite annotation"), i18n("Custom annotation name:"), QLineEdit::Normal, defaultToolName(sourceToolElement), &ok);
    if (!ok) {
        return;
    }

    QDomElement toolElement = sourceToolElement.cloneNode().toElement();
    // store name attribute only if the user specified a customized name
    if (!itemText.isEmpty()) {
        toolElement.setAttribute(QStringLiteral("name"), itemText);
    }
    m_quickToolsDefinition->appendTool(toolElement);
    Okular::Settings::setQuickAnnotationTools(m_quickToolsDefinition->toStringList());
    Okular::Settings::self()->save();
}

void PageViewAnnotator::slotAdvancedSettings()
{
    QDomElement toolElement = m_builtinToolsDefinition->tool(m_lastToolId);

    EditAnnotToolDialog t(nullptr, toolElement, true);
    if (t.exec() != QDialog::Accepted) {
        return;
    }

    QDomElement toolElementUpdated = t.toolXml().documentElement();
    int toolId = toolElement.attribute(QStringLiteral("id")).toInt();
    m_builtinToolsDefinition->updateTool(toolElementUpdated, toolId);
    saveBuiltinAnnotationTools();
    selectLastTool();
}

#include "moc_pageviewannotator.cpp"
