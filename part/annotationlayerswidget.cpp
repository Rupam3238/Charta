/*
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "annotationlayerswidget.h"

#include "core/annotations.h"
#include "core/document.h"
#include "core/latencylog.h"
#include "core/page.h"
#include "gui/guiutils.h"
#include "pageview.h"

#include <KLocalizedString>

#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QToolButton>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QIcon>

#include <algorithm>

namespace
{
constexpr int ItemTypeRole = Qt::UserRole;
constexpr int AnnotationPointerRole = Qt::UserRole + 1;
constexpr int PageNumberRole = Qt::UserRole + 2;
enum ItemType { AllLayersItem, LayerItem, AnnotationItem };
}

AnnotationLayersWidget::AnnotationLayersWidget(Okular::Document *document, PageView *pageView, QWidget *parent)
    : QWidget(parent)
    , m_document(document)
    , m_pageView(pageView)
    , m_tree(new QTreeWidget(this))
    , m_allLayersItem(nullptr)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    auto *toolbarLayout = new QHBoxLayout;
    toolbarLayout->setContentsMargins(0, 0, 0, 0);
    auto *addButton = new QToolButton(this);
    addButton->setIcon(QIcon::fromTheme(QStringLiteral("list-add")));
    addButton->setToolTip(i18n("Create Layer"));
    addButton->setAccessibleName(i18n("Create Layer"));
    auto *renameButton = new QToolButton(this);
    renameButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-rename")));
    renameButton->setToolTip(i18n("Rename Layer"));
    renameButton->setAccessibleName(i18n("Rename Layer"));
    auto *deleteButton = new QToolButton(this);
    deleteButton->setObjectName(QStringLiteral("deleteAnnotationLayerButton"));
    deleteButton->setIcon(QIcon::fromTheme(QStringLiteral("edit-delete")));
    deleteButton->setToolTip(i18n("Delete Layer"));
    deleteButton->setAccessibleName(i18n("Delete Layer"));
    toolbarLayout->addWidget(addButton);
    toolbarLayout->addWidget(renameButton);
    toolbarLayout->addWidget(deleteButton);
    toolbarLayout->addStretch(1);
    layout->addLayout(toolbarLayout);

    m_tree->setObjectName(QStringLiteral("annotationLayersTree"));
    m_tree->setHeaderHidden(true);
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_tree->setUniformRowHeights(true);
    m_tree->header()->setStretchLastSection(true);
    layout->addWidget(m_tree);

    connect(addButton, &QToolButton::clicked, this, [this] {
        const QString defaultName = i18n("Layer %1", m_document->annotationLayers().size() + 1);
        bool accepted = false;
        const QString name = QInputDialog::getText(this, i18n("Create Layer"), i18n("Layer name:"), QLineEdit::Normal, defaultName, &accepted);
        if (accepted && !m_document->createAnnotationLayer(name)) {
            QMessageBox::warning(this, i18n("Create Layer"), i18n("A layer with that name already exists, or the name is empty."));
        }
    });
    connect(renameButton, &QToolButton::clicked, this, &AnnotationLayersWidget::renameCurrentLayer);
    connect(deleteButton, &QToolButton::clicked, this, &AnnotationLayersWidget::deleteCurrentLayer);
    connect(m_tree, &QTreeWidget::itemClicked, this, &AnnotationLayersWidget::activateItem);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, &AnnotationLayersWidget::syncSelectionToPageView);
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *item, int) {
        if (item->data(0, ItemTypeRole).toInt() != LayerItem) {
            return;
        }
        const QString name = item->data(0, Qt::UserRole + 3).toString();
        m_document->setAnnotationLayerVisible(name, item->checkState(0) == Qt::Checked);
    });
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, &AnnotationLayersWidget::showItemMenu);
    connect(m_document, &Okular::Document::annotationLayersChanged, this, [this] {
        const QList<Okular::AnnotationLayer> layers = m_document->annotationLayers();
        if (!m_selectionLayerName.isEmpty()
            && std::none_of(layers.cbegin(), layers.cend(), [this](const Okular::AnnotationLayer &layer) { return layer.name == m_selectionLayerName; })) {
            const QString currentLayer = m_document->currentAnnotationLayer();
            m_selectionLayerName = std::any_of(layers.cbegin(), layers.cend(), [&currentLayer](const Okular::AnnotationLayer &layer) { return layer.name == currentLayer; }) ? currentLayer : QString();
            m_pageView->setAnnotationSelectionLayer(m_selectionLayerName);
        }
        scheduleRebuild();
    });
    connect(m_pageView, &PageView::annotationSelectionChanged, this, [this](const QList<Okular::Annotation *> &annotations) {
        const QSignalBlocker blocker(m_tree);
        for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *layerItem = m_tree->topLevelItem(i);
            for (int j = 0; j < layerItem->childCount(); ++j) {
                QTreeWidgetItem *annotationItem = layerItem->child(j);
                auto *annotation = reinterpret_cast<Okular::Annotation *>(annotationItem->data(0, AnnotationPointerRole).value<quintptr>());
                annotationItem->setSelected(annotations.contains(annotation));
            }
        }
    });
    m_document->addObserver(this);
    rebuild();
}

AnnotationLayersWidget::~AnnotationLayersWidget()
{
    m_document->removeObserver(this);
}

void AnnotationLayersWidget::notifySetup(const QList<Okular::Page *> &, int)
{
    scheduleRebuild();
}

void AnnotationLayersWidget::notifyPageChanged(int page, int flags)
{
    if (!(flags & Okular::DocumentObserver::Annotations)) {
        return;
    }
    // Rebuilding the whole tree after every stroke gets slower with every annotation in the document
    const bool scheduled = !m_changedPages.isEmpty();
    m_changedPages.insert(page);
    if (!scheduled) {
        QTimer::singleShot(0, this, [this] {
            const QSet<int> pages = std::exchange(m_changedPages, {});
            if (m_rebuildScheduled) {
                return; // a full rebuild is coming anyway
            }
            for (int changed : pages) {
                updatePage(changed);
            }
        });
    }
}

void AnnotationLayersWidget::fillItem(QTreeWidgetItem *item, Okular::Annotation *annotation, int pageNumber, bool isNew) const
{
    const QString contents = annotation->contents().simplified();
    const QString text = i18n("Page %1: %2", pageNumber + 1, contents.isEmpty() ? GuiUtils::captionForAnnotation(annotation) : contents);
    if (!isNew && item->text(0) == text) {
        return;
    }
    item->setText(0, text);
    item->setData(0, ItemTypeRole, AnnotationItem);
    item->setData(0, AnnotationPointerRole, QVariant::fromValue<quintptr>(reinterpret_cast<quintptr>(annotation)));
    item->setData(0, PageNumberRole, pageNumber);
    item->setToolTip(0, GuiUtils::prettyToolTip(annotation));
}

// The annotations of a layer are listed in page order, so one page's items are a contiguous run
void AnnotationLayersWidget::updatePage(int pageNumber)
{
    const Okular::LatencyLog::Scope latencyScope("layers panel page update");
    const Okular::Page *page = m_document->page(pageNumber);
    if (!page) {
        return;
    }
    const QSignalBlocker blocker(m_tree);
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *layerItem = m_tree->topLevelItem(i);
        if (layerItem->data(0, ItemTypeRole).toInt() != LayerItem) {
            continue;
        }
        const QString layerName = layerItem->data(0, Qt::UserRole + 3).toString();

        int low = 0;
        int high = layerItem->childCount();
        while (low < high) {
            const int middle = (low + high) / 2;
            if (layerItem->child(middle)->data(0, PageNumberRole).toInt() < pageNumber) {
                low = middle + 1;
            } else {
                high = middle;
            }
        }

        int row = low;
        for (Okular::Annotation *annotation : page->annotations()) {
            if (annotation->subType() == Okular::Annotation::AWidget || annotation->layerName() != layerName) {
                continue;
            }
            QTreeWidgetItem *item = row < layerItem->childCount() ? layerItem->child(row) : nullptr;
            const bool same = item && reinterpret_cast<Okular::Annotation *>(item->data(0, AnnotationPointerRole).value<quintptr>()) == annotation;
            if (same) {
                fillItem(item, annotation, pageNumber, false);
            } else {
                item = new QTreeWidgetItem;
                fillItem(item, annotation, pageNumber, true);
                layerItem->insertChild(row, item);
            }
            ++row;
        }
        while (row < layerItem->childCount() && layerItem->child(row)->data(0, PageNumberRole).toInt() == pageNumber) {
            delete layerItem->takeChild(row);
        }
    }
}

void AnnotationLayersWidget::scheduleRebuild()
{
    if (m_rebuildScheduled) {
        return;
    }
    m_rebuildScheduled = true;
    QTimer::singleShot(0, this, [this] {
        m_rebuildScheduled = false;
        rebuild();
    });
}

void AnnotationLayersWidget::rebuild()
{
    const Okular::LatencyLog::Scope latencyScope("layers panel full rebuild");
    QSet<QString> expandedLayers;
    for (int i = 0; i < m_tree->topLevelItemCount(); ++i) {
        QTreeWidgetItem *item = m_tree->topLevelItem(i);
        if (item->data(0, ItemTypeRole).toInt() == LayerItem && item->isExpanded()) {
            expandedLayers.insert(item->data(0, Qt::UserRole + 3).toString());
        }
    }

    const QSignalBlocker blocker(m_tree);
    m_tree->clear();

    m_allLayersItem = new QTreeWidgetItem(m_tree, {i18n("All Layers")});
    m_allLayersItem->setData(0, ItemTypeRole, AllLayersItem);
    m_allLayersItem->setIcon(0, QIcon::fromTheme(QStringLiteral("view-list-details")));

    QHash<QString, QTreeWidgetItem *> layerItems;
    const QList<Okular::AnnotationLayer> layers = m_document->annotationLayers();
    for (const Okular::AnnotationLayer &layer : layers) {
        auto *item = new QTreeWidgetItem(m_tree, {layer.name});
        item->setData(0, ItemTypeRole, LayerItem);
        item->setData(0, Qt::UserRole + 3, layer.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(0, layer.visible ? Qt::Checked : Qt::Unchecked);
        item->setIcon(0, QIcon::fromTheme(layer.visible ? QStringLiteral("view-visible") : QStringLiteral("view-hidden")));
        layerItems.insert(layer.name, item);
    }

    for (uint pageNumber = 0; pageNumber < m_document->pages(); ++pageNumber) {
        const Okular::Page *page = m_document->page(static_cast<int>(pageNumber));
        if (!page) {
            continue;
        }
        for (Okular::Annotation *annotation : page->annotations()) {
            if (annotation->subType() == Okular::Annotation::AWidget) {
                continue;
            }
            QTreeWidgetItem *parent = layerItems.value(annotation->layerName());
            if (!parent) {
                continue;
            }
            fillItem(new QTreeWidgetItem(parent), annotation, static_cast<int>(pageNumber), true);
        }
    }

    m_allLayersItem->setExpanded(true);
    for (QTreeWidgetItem *item : layerItems) {
        item->setExpanded(expandedLayers.contains(item->data(0, Qt::UserRole + 3).toString()));
    }
    if (m_selectionLayerName.isEmpty()) {
        m_tree->setCurrentItem(m_allLayersItem);
    } else {
        for (QTreeWidgetItem *item : layerItems) {
            if (item->data(0, Qt::UserRole + 3).toString() == m_selectionLayerName) {
                m_tree->setCurrentItem(item);
                break;
            }
        }
    }
}

void AnnotationLayersWidget::activateItem(QTreeWidgetItem *item)
{
    if (!item) {
        return;
    }
    const int type = item->data(0, ItemTypeRole).toInt();
    if (type == AllLayersItem) {
        m_selectionLayerName.clear();
        m_pageView->setAnnotationSelectionLayer({});
        return;
    }

    QTreeWidgetItem *layerItem = type == AnnotationItem ? item->parent() : item;
    const QString layerName = layerItem->data(0, Qt::UserRole + 3).toString();
    m_selectionLayerName = layerName;
    m_document->setCurrentAnnotationLayer(layerName);
    m_pageView->setAnnotationSelectionLayer(layerName);

    if (type == AnnotationItem) {
        const int pageNumber = item->data(0, PageNumberRole).toInt();
        auto *annotation = reinterpret_cast<Okular::Annotation *>(item->data(0, AnnotationPointerRole).value<quintptr>());
        if (annotation && pageNumber >= 0) {
            m_document->setViewportPage(pageNumber);
            QTimer::singleShot(0, m_pageView, [this, annotation, pageNumber] { m_pageView->selectAnnotation(annotation, pageNumber); });
        }
    }
}

void AnnotationLayersWidget::syncSelectionToPageView()
{
    if (m_syncingSelection) {
        return;
    }

    int pageNumber = -1;
    for (QTreeWidgetItem *item : m_tree->selectedItems()) {
        if (item->data(0, ItemTypeRole).toInt() != AnnotationItem) {
            continue;
        }
        const int candidatePage = item->data(0, PageNumberRole).toInt();
        if (pageNumber == -1) {
            pageNumber = candidatePage;
        }
    }
    QList<Okular::Annotation *> annotations;
    for (QTreeWidgetItem *item : m_tree->selectedItems()) {
        if (item->data(0, ItemTypeRole).toInt() == AnnotationItem && item->data(0, PageNumberRole).toInt() == pageNumber) {
            auto *annotation = reinterpret_cast<Okular::Annotation *>(item->data(0, AnnotationPointerRole).value<quintptr>());
            if (annotation) {
                annotations.append(annotation);
            }
        }
    }
    if (pageNumber >= 0 && !annotations.isEmpty()) {
        m_syncingSelection = true;
        m_document->setCurrentAnnotationLayer(annotations.constFirst()->layerName());
        m_selectionLayerName = annotations.constFirst()->layerName();
        m_pageView->setAnnotationSelectionLayer(m_selectionLayerName);
        m_pageView->selectAnnotations(annotations, pageNumber);
        m_syncingSelection = false;
    }
}

void AnnotationLayersWidget::renameCurrentLayer()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item || item->data(0, ItemTypeRole).toInt() != LayerItem) {
        return;
    }
    const QString oldName = item->data(0, Qt::UserRole + 3).toString();
    bool accepted = false;
    const QString newName = QInputDialog::getText(this, i18n("Rename Layer"), i18n("Layer name:"), QLineEdit::Normal, oldName, &accepted);
    if (!accepted) {
        return;
    }
    if (!m_document->renameAnnotationLayer(oldName, newName)) {
        QMessageBox::warning(this, i18n("Rename Layer"), i18n("A layer with that name already exists, or the name is empty."));
    } else if (m_selectionLayerName == oldName) {
        m_selectionLayerName = newName.trimmed();
        m_pageView->setAnnotationSelectionLayer(m_selectionLayerName);
        rebuild();
    }
}

void AnnotationLayersWidget::deleteCurrentLayer()
{
    QTreeWidgetItem *item = m_tree->currentItem();
    if (!item || item->data(0, ItemTypeRole).toInt() != LayerItem) {
        return;
    }

    const QString name = item->data(0, Qt::UserRole + 3).toString();
    const QList<Okular::AnnotationLayer> layers = m_document->annotationLayers();
    if (layers.size() <= 1) {
        QMessageBox::warning(this, i18n("Delete Layer"), i18n("The last layer cannot be deleted."));
        return;
    }

    QMessageBox choice(this);
    choice.setWindowTitle(i18n("Delete Layer"));
    choice.setText(i18n("What should happen to annotations in '%1'?", name));
    QPushButton *deleteAnnotations = choice.addButton(i18n("Delete Layer and Annotations"), QMessageBox::DestructiveRole);
    QPushButton *mergeAnnotations = choice.addButton(i18n("Merge Annotations into Another Layer"), QMessageBox::ActionRole);
    choice.addButton(QMessageBox::Cancel);
    choice.exec();

    bool succeeded = false;
    if (choice.clickedButton() == deleteAnnotations) {
        succeeded = m_document->deleteAnnotationLayer(name);
    } else if (choice.clickedButton() == mergeAnnotations) {
        QStringList targetLayers;
        for (const Okular::AnnotationLayer &layer : layers) {
            if (layer.name != name) {
                targetLayers.append(layer.name);
            }
        }
        bool accepted = false;
        const QString target = QInputDialog::getItem(this, i18n("Merge Layer"), i18n("Merge annotations into:"), targetLayers, 0, false, &accepted);
        if (!accepted) {
            return;
        }
        succeeded = m_document->deleteAnnotationLayer(name, target);
    } else {
        return;
    }

    if (!succeeded) {
        QMessageBox::warning(this, i18n("Delete Layer"), i18n("The layer could not be deleted because one or more annotations cannot be changed."));
    }
}

QList<Okular::Annotation *> AnnotationLayersWidget::selectedAnnotations() const
{
    QList<Okular::Annotation *> annotations;
    for (QTreeWidgetItem *item : m_tree->selectedItems()) {
        if (item->data(0, ItemTypeRole).toInt() == AnnotationItem) {
            auto *annotation = reinterpret_cast<Okular::Annotation *>(item->data(0, AnnotationPointerRole).value<quintptr>());
            if (annotation && (m_selectionLayerName.isEmpty() || annotation->layerName() == m_selectionLayerName)) {
                annotations.append(annotation);
            }
        }
    }
    return annotations;
}

void AnnotationLayersWidget::showItemMenu(const QPoint &position)
{
    QTreeWidgetItem *item = m_tree->itemAt(position);
    if (!item) {
        return;
    }
    const int type = item->data(0, ItemTypeRole).toInt();
    if (type == LayerItem) {
        m_tree->setCurrentItem(item);
        QMenu menu(this);
        menu.addAction(i18n("Rename Layer"), this, &AnnotationLayersWidget::renameCurrentLayer);
        menu.addAction(i18n("Delete Layer"), this, &AnnotationLayersWidget::deleteCurrentLayer);
        menu.exec(m_tree->viewport()->mapToGlobal(position));
        return;
    }
    if (type != AnnotationItem) {
        return;
    }

    item->setSelected(true);
    QMenu menu(this);
    QMenu *moveMenu = menu.addMenu(i18n("Move to Layer"));
    const QString currentLayer = item->parent()->data(0, Qt::UserRole + 3).toString();
    for (const Okular::AnnotationLayer &layer : m_document->annotationLayers()) {
        if (layer.name == currentLayer) {
            continue;
        }
        QAction *action = moveMenu->addAction(layer.name);
        connect(action, &QAction::triggered, this, [this, layer] {
            QList<Okular::Annotation *> annotations = selectedAnnotations();
            if (annotations.isEmpty()) {
                return;
            }
            if (std::any_of(annotations.cbegin(), annotations.cend(), [this](const Okular::Annotation *annotation) { return !m_document->canModifyPageAnnotation(annotation); })) {
                QMessageBox::warning(this, i18n("Move to Layer"), i18n("Some selected annotations cannot be modified."));
                return;
            }
            annotations.erase(std::remove_if(annotations.begin(), annotations.end(), [&layer](const Okular::Annotation *annotation) { return annotation->layerName() == layer.name; }), annotations.end());
            if (annotations.isEmpty()) {
                return;
            }
            m_document->beginUndoMacro(i18n("Move annotations to layer"));
            for (Okular::Annotation *annotation : annotations) {
                if (!m_document->setAnnotationLayer(annotation, layer.name)) {
                    m_document->endUndoMacro();
                    QMessageBox::warning(this, i18n("Move to Layer"), i18n("Some selected annotations could not be moved."));
                    return;
                }
            }
            m_document->endUndoMacro();
        });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(position));
}
