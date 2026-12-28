/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#ifndef ANNOTATIONLAYERSWIDGET_H
#define ANNOTATIONLAYERSWIDGET_H

#include "core/observer.h"

#include <QSet>
#include <QWidget>

class PageView;
class QTreeWidget;
class QTreeWidgetItem;

namespace Okular
{
class Annotation;
class Document;
}

class AnnotationLayersWidget : public QWidget, public Okular::DocumentObserver
{
    Q_OBJECT

public:
    AnnotationLayersWidget(Okular::Document *document, PageView *pageView, QWidget *parent = nullptr);
    ~AnnotationLayersWidget() override;

    void notifySetup(const QList<Okular::Page *> &pages, int setupFlags) override;
    void notifyPageChanged(int page, int flags) override;

private:
    void scheduleRebuild();
    void rebuild();
    void updatePage(int pageNumber);
    void fillItem(QTreeWidgetItem *item, Okular::Annotation *annotation, int pageNumber, bool isNew) const;
    void activateItem(QTreeWidgetItem *item);
    void syncSelectionToPageView();
    void renameCurrentLayer();
    void deleteCurrentLayer();
    void showItemMenu(const QPoint &position);
    QList<Okular::Annotation *> selectedAnnotations() const;

    Okular::Document *m_document;
    PageView *m_pageView;
    QTreeWidget *m_tree;
    QTreeWidgetItem *m_allLayersItem;
    QString m_selectionLayerName;
    bool m_syncingSelection = false;
    bool m_rebuildScheduled = false;
    QSet<int> m_changedPages;
};

#endif
