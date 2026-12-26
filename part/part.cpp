/*
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2002 Chris Cheney <ccheney@cheney.cx>
    SPDX-FileCopyrightText: 2002 Malcolm Hunter <malcolm.hunter@gmx.co.uk>
    SPDX-FileCopyrightText: 2003-2004 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Daniel Molkentin <molkentin@kde.org>
    SPDX-FileCopyrightText: 2003 Andy Goossens <andygoossens@telenet.be>
    SPDX-FileCopyrightText: 2003 Dirk Mueller <mueller@kde.org>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2004 Dominique Devriese <devriese@kde.org>
    SPDX-FileCopyrightText: 2004 Christoph Cullmann <crossfire@babylon2k.de>
    SPDX-FileCopyrightText: 2004 Henrique Pinto <stampede@coltec.ufmg.br>
    SPDX-FileCopyrightText: 2004 Waldo Bastian <bastian@kde.org>
    SPDX-FileCopyrightText: 2004-2008 Albert Astals Cid <aacid@kde.org>
    SPDX-FileCopyrightText: 2004 Antti Markus <antti.markus@starman.ee>

    Work sponsored by the LiMux project of the city of Munich:
    SPDX-FileCopyrightText: 2017 Klarälvdalens Datakonsult AB a KDAB Group company <info@kdab.com>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "part.h"

#include "config-okular.h"
#include "blankpageswriter.h"

// qt/kde includes
#include <QApplication>
#include <QGuiApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDomDocument>
#if HAVE_DBUS
#include <QDBusConnection>
#endif // HAVE_DBUS
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QScopedValueRollback>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSaveFile>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QElapsedTimer>
#include <QTabletEvent>
#include <QTimer>
#include <QUuid>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <KAboutPluginDialog>
#include <KActionCollection>
#include <KActionMenu>
#include <KBookmarkAction>
#include <KColorSchemeManager>
#include <KColorSchemeMenu>
#include <KCompressionDevice>
#include <KDirWatch>
#include <KFilterBase>
#include <KHamburgerMenu>
#include <KIO/FileCopyJob>
#include <KIO/Global>
#include <KIO/OpenFileManagerWindowJob>
#include <KIO/StatJob>
#include <KJobWidgets>
#include <KMainWindow>
#include <KMessageBox>
#include <KParts/GUIActivateEvent>
#include <KPasswordDialog>
#include <KPluginMetaData>
#include <KSharedDataCache>
#include <KStandardShortcut>
#include <KToggleAction>
#include <KToggleFullScreenAction>
#include <KToolBar>
#if HAVE_KWALLET
#include <KWallet>
#endif
#include <KXMLGUIClient>
#include <KXMLGUIFactory>

#if HAVE_PURPOSE
#include <Purpose/AlternativesModel>
#include <Purpose/Menu>
#endif

// local includes
#include "aboutdata.h"
#include "annotationlayerswidget.h"
#include "annotationpopup.h"
#include "bookmarklist.h"
#include "core/action.h"
#include "core/annotations.h"
#include "core/bookmarkmanager.h"
#include "core/document_p.h"
#include "core/form.h"
#include "core/generator.h"
#include "core/latencylog.h"
#include "core/page.h"
#include "core/printoptionswidget.h"
#include "drawingtoolactions.h"
#include "embeddedfilesdialog.h"
#include "extensions.h"
#include "fileprinterpreview.h"
#include "findbar.h"
#include "gui/signatureguiutils.h"
#include "minibar.h"
#include "okmenutitle.h"
#include "pagesizelabel.h"
#include "pageview.h"
#include "preferencesdialog.h"
#include "presentationwidget.h"
#include "propertiesdialog.h"
#include "searchwidget.h"
#include "settings.h"
#include "side_reviews.h"
#include "sidebar.h"
#include "signaturepanel.h"
#include "thumbnaillist.h"
#include "documentbuilder.h"
#include "newpagedialog.h"
#include "toc.h"

#include <memory>
#include <type_traits>
#include <utility>

namespace
{
class OptionsBar final : public QWidget
{
public:
    explicit OptionsBar(QWidget *parent)
        : QWidget(parent)
        , m_window(nullptr)
    {
        setObjectName(QStringLiteral("optionsBar"));
        setFixedWidth(59);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        setStyleSheet(QStringLiteral(
            "QWidget#optionsBar { background: #202630; border-right: 1px solid #3b4653; }"
            "QWidget#optionsBar QToolButton { color: #aab6c2; background: transparent; border: 1px solid transparent; border-radius: 6px; min-width: 40px; max-width: 40px; min-height: 40px; max-height: 40px; padding: 4px; margin: 0; }"
            "QWidget#optionsBar QToolButton:hover { color: #f2f5f8; background: #303a46; }"
            "QWidget#optionsBar QToolButton:checked { color: #ffffff; background: #16414c; border-color: #27bfd6; }"
            "QWidget#optionsBar QToolButton:pressed { color: #ffffff; background: #16414c; border-color: #27bfd6; }"
            "QWidget#optionsBar QFrame { background: #45515e; border: 0; margin: 3px 6px; }"));

        auto *buttonLayout = new QVBoxLayout(this);
        buttonLayout->setContentsMargins(4, 8, 4, 8);
        buttonLayout->setSpacing(4);

        const auto createButton = [this](const QString &iconName, const QString &label, const QString &name, bool checkable) {
            auto *button = new QToolButton(this);
            button->setObjectName(name);
            button->setIcon(QIcon::fromTheme(iconName));
            button->setIconSize(QSize(28, 28));
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            button->setFixedSize(40, 40);
            button->setAutoRaise(true);
            button->setCheckable(checkable);
            button->setToolTip(label);
            button->setAccessibleName(label);
            return button;
        };

        buttonLayout->addWidget(createButton(QStringLiteral("view-list-details"), i18n("Pages"), QStringLiteral("optionsPagesButton"), true), 0, Qt::AlignHCenter);
        auto *layersButton = createButton(QStringLiteral("view-list-tree"), i18n("Layers"), QStringLiteral("optionsLayersButton"), true);
        layersButton->setIcon(QIcon::fromTheme(QStringLiteral("view-list-tree"), QIcon::fromTheme(QStringLiteral("view-list-details"), QIcon::fromTheme(QStringLiteral("bookmarks")))));
        buttonLayout->addWidget(layersButton, 0, Qt::AlignHCenter);
        buttonLayout->addWidget(createButton(QStringLiteral("system-search"), i18n("Search"), QStringLiteral("optionsSearchButton"), true), 0, Qt::AlignHCenter);
        buttonLayout->addWidget(createButton(QStringLiteral("deep-history"), i18n("Annotation History"), QStringLiteral("optionsHistoryButton"), true), 0, Qt::AlignHCenter);
        buttonLayout->addWidget(createButton(QStringLiteral("bookmarks"), i18n("Bookmarks"), QStringLiteral("optionsBookmarksButton"), true), 0, Qt::AlignHCenter);
        buttonLayout->addWidget(createButton(QStringLiteral("document-edit"), i18n("Document Builder"), QStringLiteral("optionsBuilderButton"), false), 0, Qt::AlignHCenter);
        buttonLayout->addStretch(1);

        auto *separator = new QFrame(this);
        separator->setFrameShape(QFrame::HLine);
        separator->setFixedHeight(1);
        buttonLayout->addWidget(separator);
        buttonLayout->addWidget(createButton(QStringLiteral("settings-configure"), i18n("Settings"), QStringLiteral("optionsSettingsButton"), false), 0, Qt::AlignHCenter);

        updateFullscreenVisibility();
    }

protected:
    bool event(QEvent *event) override
    {
        const QEvent::Type type = event->type();
        const bool handled = QWidget::event(event);
        if (type == QEvent::ParentChange || type == QEvent::Show) {
            updateFullscreenVisibility();
        }
        return handled;
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_window && event->type() == QEvent::WindowStateChange) {
            updateFullscreenVisibility();
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void updateFullscreenVisibility()
    {
        QWidget *currentWindow = window();
        if (m_window != currentWindow) {
            if (m_window) {
                m_window->removeEventFilter(this);
            }
            m_window = currentWindow;
            m_window->installEventFilter(this);
        }
        setVisible(!m_window->isFullScreen());
    }

    QWidget *m_window;
};

class ZoomIsland final : public QWidget
{
public:
    explicit ZoomIsland(PageView *pageView)
        : QWidget(pageView)
        , m_pageView(pageView)
        , m_viewport(pageView->viewport())
    {
        setObjectName(QStringLiteral("zoomIsland"));
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(QStringLiteral(
            "QWidget#zoomIsland { background: #202630; border: 1px solid #3b4653; border-radius: 8px; }"
            "QWidget#zoomIsland QToolButton { color: #aab6c2; background: transparent; border: 1px solid transparent; border-radius: 6px; min-width: 28px; max-width: 28px; min-height: 28px; max-height: 28px; padding: 2px; margin: 0; }"
            "QWidget#zoomIsland QToolButton:hover { color: #f2f5f8; background: #303a46; }"
            "QWidget#zoomIsland QLabel { color: #f2f5f8; background: transparent; border: 0; min-width: 48px; }"));

        auto *islandLayout = new QHBoxLayout(this);
        islandLayout->setContentsMargins(4, 3, 4, 3);
        islandLayout->setSpacing(2);

        const auto addZoomButton = [this, islandLayout](const QString &iconName, const QString &tooltip, const QString &actionName) {
            auto *button = new QToolButton(this);
            button->setIcon(QIcon::fromTheme(iconName));
            button->setIconSize(QSize(16, 16));
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            button->setFixedSize(28, 28);
            button->setAutoRaise(true);
            button->setToolTip(tooltip);
            QAction *zoomAction = m_pageView->actionCollection()->action(actionName);
            button->setEnabled(zoomAction->isEnabled());
            connect(button, &QToolButton::clicked, zoomAction, &QAction::trigger);
            connect(zoomAction, &QAction::changed, button, [button, zoomAction] { button->setEnabled(zoomAction->isEnabled()); });
            islandLayout->addWidget(button);
        };

        addZoomButton(QStringLiteral("list-remove"), i18n("Zoom Out"), QStringLiteral("view_zoom_out"));

        m_zoomLabel = new QLabel(this);
        m_zoomLabel->setAlignment(Qt::AlignCenter);
        islandLayout->addWidget(m_zoomLabel);

        addZoomButton(QStringLiteral("list-add"), i18n("Zoom In"), QStringLiteral("view_zoom_in"));

        m_pageView->installEventFilter(this);
        m_viewport->installEventFilter(this);
        scheduleGeometryUpdate();
    }

    void setZoomFactor(double zoomFactor)
    {
        m_zoomLabel->setText(QStringLiteral("%1%").arg(qRound(zoomFactor * 100.0)));
        adjustSize();
        scheduleGeometryUpdate();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if ((watched == m_pageView || watched == m_viewport)
            && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
            scheduleGeometryUpdate();
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void scheduleGeometryUpdate()
    {
        if (m_updateScheduled) {
            return;
        }
        m_updateScheduled = true;
        QTimer::singleShot(0, this, [this] {
            m_updateScheduled = false;
            adjustSize();
            const QPoint viewportOrigin = m_viewport->mapTo(m_pageView, QPoint(0, 0));
            const QRect viewportRect(viewportOrigin, m_viewport->size());
            const int margin = 12;
            move(viewportRect.right() - width() - margin + 1, viewportRect.bottom() - height() - margin + 1);
            raise();
        });
    }

    PageView *m_pageView;
    QWidget *m_viewport;
    QLabel *m_zoomLabel;
    bool m_updateScheduled = false;
};

class PageNavigationIsland final : public QWidget
{
public:
    PageNavigationIsland(PageView *pageView, MiniBarLogic *miniBarLogic, QAction *gotoPage, QAction *previousPage, QAction *nextPage)
        : QWidget(pageView)
        , m_pageView(pageView)
        , m_viewport(pageView->viewport())
    {
        setObjectName(QStringLiteral("pageNavigationIsland"));
        setAttribute(Qt::WA_StyledBackground);
        setStyleSheet(QStringLiteral(
            "QWidget#pageNavigationIsland { background: #202630; border: 1px solid #3b4653; border-radius: 7px; }"
            "QWidget#pageNavigationIsland QLineEdit { color: #f2f5f8; background: #1a2028; border: 1px solid #3b4653; border-radius: 5px; min-width: 38px; min-height: 22px; padding: 1px 4px; selection-background-color: #16414c; }"
            "QWidget#pageNavigationIsland QLabel { color: #aab6c2; background: transparent; border: 0; }"
            "QWidget#pageNavigationIsland QToolButton { color: #aab6c2; background: transparent; border: 0; padding: 0; }"));

        auto *islandLayout = new QHBoxLayout(this);
        islandLayout->setContentsMargins(5, 3, 5, 3);
        islandLayout->setSpacing(0);

        auto *miniBar = new MiniBar(this, miniBarLogic);
        for (QToolButton *button : miniBar->findChildren<QToolButton *>()) {
            if (!button->icon().isNull()) {
                button->hide();
            }
        }
        connect(miniBar, &MiniBar::gotoPage, gotoPage, &QAction::trigger);
        connect(miniBar, &MiniBar::prevPage, previousPage, &QAction::trigger);
        connect(miniBar, &MiniBar::nextPage, nextPage, &QAction::trigger);
        connect(miniBar, &MiniBar::forwardKeyPressEvent, pageView, &PageView::externalKeyPressEvent);
        islandLayout->addWidget(miniBar);

        m_pageView->installEventFilter(this);
        m_viewport->installEventFilter(this);
        scheduleGeometryUpdate();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if ((watched == m_pageView || watched == m_viewport)
            && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
            scheduleGeometryUpdate();
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    void scheduleGeometryUpdate()
    {
        if (m_updateScheduled) {
            return;
        }
        m_updateScheduled = true;
        QTimer::singleShot(0, this, [this] {
            m_updateScheduled = false;
            adjustSize();
            const QPoint viewportOrigin = m_viewport->mapTo(m_pageView, QPoint(0, 0));
            const QRect viewportRect(viewportOrigin, m_viewport->size());
            const int margin = 12;
            move(viewportRect.left() + margin, viewportRect.bottom() - height() - margin + 1);
            raise();
        });
    }

    PageView *m_pageView;
    QWidget *m_viewport;
    bool m_updateScheduled = false;
};

class OptionsPanelHost final : public QObject
{
public:
    OptionsPanelHost(QWidget *host,
                     OptionsBar *optionsBar,
                     Okular::Document *document,
                     QWidget *pagesWidget,
                     SearchWidget *searchWidget,
                     Reviews *reviewsWidget,
                     QWidget *layersWidget,
                     QAction *preferencesAction)
        : QObject(host)
        , m_host(host)
        , m_optionsBar(optionsBar)
        , m_document(document)
        , m_searchWidget(searchWidget)
    {
        m_panel = new QFrame(host);
        m_panel->setObjectName(QStringLiteral("optionsPanel"));
        m_panel->setAttribute(Qt::WA_StyledBackground);
        m_panel->setStyleSheet(QStringLiteral(
            "QFrame#optionsPanel { background: #202630; color: #f2f5f8; border: 1px solid #3b4653; }"
            "QFrame#optionsPanel QLabel { color: #f2f5f8; background: transparent; border: 0; }"
            "QFrame#optionsPanel QListWidget { color: #d8e0e8; background: #202630; border: 0; outline: 0; }"
            "QFrame#optionsPanel QListWidget::item { min-height: 34px; padding: 4px 8px; border-bottom: 1px solid #303a46; }"
            "QFrame#optionsPanel QListWidget::item:hover { background: #303a46; }"
            "QFrame#optionsPanel QListWidget::item:selected { color: #ffffff; background: #16414c; }"
            "QFrame#optionsPanel QLineEdit { color: #f2f5f8; background: #1a2028; border: 1px solid #3b4653; border-radius: 6px; min-height: 30px; padding: 2px 8px; selection-background-color: #16414c; }"
            "QFrame#optionsPanel QScrollArea { color: #d8e0e8; background: #202630; border: 0; }"));

        auto *panelLayout = new QVBoxLayout(m_panel);
        panelLayout->setContentsMargins(12, 10, 12, 10);

        m_stack = new QStackedWidget(m_panel);
        panelLayout->addWidget(m_stack);

        m_stack->addWidget(createPanelPage(i18n("Pages"), pagesWidget));

        auto *searchPage = new QWidget(m_stack);
        auto *searchLayout = new QVBoxLayout(searchPage);
        searchLayout->setContentsMargins(0, 0, 0, 0);
        searchLayout->setSpacing(8);
        auto *searchTitle = new QLabel(i18n("Search"), searchPage);
        searchTitle->setObjectName(QStringLiteral("optionsPanelTitle"));
        searchLayout->addWidget(searchTitle);
        searchLayout->addWidget(searchWidget);
        m_searchResults = new QListWidget(searchPage);
        m_searchResults->setObjectName(QStringLiteral("searchResults"));
        searchLayout->addWidget(m_searchResults, 1);
        m_stack->addWidget(searchPage);

        m_stack->addWidget(reviewsWidget);
        auto *outlineView = new TOC(m_stack, m_document);
        m_document->addObserver(outlineView);
        m_stack->addWidget(outlineView);
        m_stack->addWidget(createPanelPage(i18n("Layers"), layersWidget));

        m_panel->hide();
        m_optionsBar->installEventFilter(this);
        m_host->installEventFilter(this);
        qApp->installEventFilter(this);

        QToolButton *pagesButton = m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsPagesButton"));
        QToolButton *layersButton = m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsLayersButton"));
        QToolButton *searchButton = m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsSearchButton"));
        QToolButton *historyButton = m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsHistoryButton"));
        QToolButton *bookmarksButton = m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsBookmarksButton"));
        connect(pagesButton, &QToolButton::clicked, this, [this, pagesButton] { togglePanel(pagesButton, 0, 260); });
        connect(layersButton, &QToolButton::clicked, this, [this, layersButton] { togglePanel(layersButton, 4, 340); });
        connect(searchButton, &QToolButton::clicked, this, [this, searchButton] {
            if (togglePanel(searchButton, 1, 360)) {
                focusSearch();
            }
        });
        connect(historyButton, &QToolButton::clicked, this, [this, historyButton] { togglePanel(historyButton, 2, 340); });
        connect(bookmarksButton, &QToolButton::clicked, this, [this, bookmarksButton] { togglePanel(bookmarksButton, 3, 340); });
        connect(m_optionsBar->findChild<QToolButton *>(QStringLiteral("optionsSettingsButton")), &QToolButton::clicked, this, [this, preferencesAction] {
            closePanel();
            preferencesAction->trigger();
        });

        if (QLineEdit *searchLine = m_searchWidget->findChild<QLineEdit *>()) {
            connect(searchLine, &QLineEdit::textChanged, m_searchResults, &QListWidget::clear);
        }
        connect(m_document, &Okular::Document::searchFinished, this, [this](int searchId, Okular::Document::SearchStatus) {
            if (searchId == SW_SEARCH_ID) {
                updateSearchResults();
            }
        });
        connect(m_searchResults, &QListWidget::itemClicked, this, [this](QListWidgetItem *item) {
            m_document->setViewportPage(item->data(Qt::UserRole).toUInt());
        });
    }

    ~OptionsPanelHost() override
    {
        qApp->removeEventFilter(this);
        delete m_panel.data();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_escapeReleasePending && event->type() == QEvent::KeyRelease) {
            auto *keyEvent = static_cast<QKeyEvent *>(event);
            if (keyEvent->key() == Qt::Key_Escape) {
                keyEvent->accept();
                m_escapeReleasePending = false;
                return true;
            }
        }

        if (m_activeButton && m_panel && m_panel->isVisible()) {
            if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
                auto *keyEvent = static_cast<QKeyEvent *>(event);
                QWidget *activePopup = QApplication::activePopupWidget();
                const bool anotherPopupIsActive = activePopup && activePopup != m_panel && !m_panel->isAncestorOf(activePopup);
                if (!anotherPopupIsActive && keyEvent->key() == Qt::Key_Escape) {
                    keyEvent->accept();
                    if (event->type() == QEvent::KeyPress) {
                        m_escapeReleasePending = true;
                        closePanel();
                    }
                    return true;
                }
            } else if (event->type() == QEvent::MouseButtonPress) {
                const auto *mouseEvent = static_cast<QMouseEvent *>(event);
                const QPoint globalPos = mouseEvent->globalPosition().toPoint();
                const QRect panelGlobalRect(m_panel->mapToGlobal(QPoint(0, 0)), m_panel->size());
                const QPoint optionsBarPos = m_optionsBar->mapFromGlobal(globalPos);
                const bool onOptionsBarButton = qobject_cast<QToolButton *>(m_optionsBar->childAt(optionsBarPos)) != nullptr;
                if ((panelGlobalRect.isNull() || !panelGlobalRect.contains(globalPos)) && !onOptionsBarButton) {
                    closePanel();
                }
            }
        }

        if (watched == m_host && m_host && event->type() == QEvent::Resize) {
            positionPanel();
        } else if (watched == m_optionsBar && m_optionsBar && m_panel) {
            if (event->type() == QEvent::Hide) {
                m_panel->hide();
            } else if (event->type() == QEvent::Show && m_activeButton) {
                positionPanel();
                m_panel->show();
                m_panel->raise();
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget *createPanelPage(const QString &title, QWidget *content)
    {
        auto *page = new QWidget(m_stack);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(8);
        auto *heading = new QLabel(title, page);
        heading->setObjectName(QStringLiteral("optionsPanelTitle"));
        layout->addWidget(heading);
        layout->addWidget(content, 1);
        return page;
    }

    bool togglePanel(QToolButton *button, int index, int width)
    {
        if (!m_panel) {
            return false;
        }
        if (m_activeButton == button) {
            closePanel();
            return false;
        }
        if (m_activeButton) {
            m_activeButton->setChecked(false);
        }
        m_activeButton = button;
        m_activeButton->setChecked(true);
        m_stack->setCurrentIndex(index);
        m_panel->setFixedWidth(width);
        positionPanel();
        m_panel->show();
        m_panel->raise();
        return true;
    }

    void closePanel()
    {
        if (m_activeButton) {
            m_activeButton->setChecked(false);
            m_activeButton = nullptr;
        }
        if (m_panel) {
            m_panel->hide();
        }
    }

    void focusSearch()
    {
        if (QLineEdit *searchLine = m_searchWidget->findChild<QLineEdit *>()) {
            searchLine->setFocus();
        }
    }

    void positionPanel()
    {
        if (m_host && m_optionsBar && m_panel && !m_optionsBar->isHidden()) {
            m_panel->setGeometry(m_optionsBar->geometry().right() + 1, 0, m_panel->width(), m_host->height());
        }
    }

    void updateSearchResults()
    {
        m_searchResults->clear();
        for (uint pageNumber = 0; pageNumber < m_document->pages(); ++pageNumber) {
            const Okular::Page *page = m_document->page(pageNumber);
            if (page->hasHighlights(SW_SEARCH_ID)) {
                const QString pageLabel = page->label().isEmpty() ? QString::number(pageNumber + 1) : page->label();
                auto *result = new QListWidgetItem(i18n("Page %1", pageLabel), m_searchResults);
                result->setData(Qt::UserRole, pageNumber);
            }
        }
        if (m_searchResults->count() == 0 && !m_searchWidget->findChild<QLineEdit *>()->text().isEmpty()) {
            auto *noResults = new QListWidgetItem(i18n("No results"), m_searchResults);
            noResults->setFlags(Qt::NoItemFlags);
        }
    }

    QPointer<QWidget> m_host;
    QPointer<OptionsBar> m_optionsBar;
    Okular::Document *m_document;
    SearchWidget *m_searchWidget;
    QPointer<QFrame> m_panel;
    QStackedWidget *m_stack;
    QListWidget *m_searchResults;
    QPointer<QToolButton> m_activeButton;
    bool m_escapeReleasePending = false;
};
}

#ifdef OKULAR_KEEP_FILE_OPEN
class FileKeeper
{
public:
    FileKeeper()
        : m_handle(nullptr)
    {
    }

    ~FileKeeper()
    {
    }

    void open(const QString &path)
    {
        if (!m_handle)
            m_handle = std::fopen(QFile::encodeName(path).constData(), "r");
    }

    void close()
    {
        if (m_handle) {
            int ret = std::fclose(m_handle);
            Q_UNUSED(ret)
            m_handle = nullptr;
        }
    }

    QTemporaryFile *copyToTemporary() const
    {
        if (!m_handle)
            return nullptr;

        QTemporaryFile *retFile = new QTemporaryFile;
        retFile->open();

        std::rewind(m_handle);
        do {
            int c = std::fgetc(m_handle);
            if (c == EOF)
                break;
            if (!retFile->putChar((char)c))
                break;
        } while (!feof(m_handle));

        retFile->flush();

        return retFile;
    }

private:
    std::FILE *m_handle;
};
#endif

K_PLUGIN_FACTORY_WITH_JSON(OkularPartFactory, "okular_part.json", registerPlugin<Okular::Part>();)

static QAction *actionForExportFormat(const Okular::ExportFormat &format, QObject *parent = Q_NULLPTR)
{
    QAction *act = new QAction(format.description(), parent);
    if (!format.icon().isNull()) {
        act->setIcon(format.icon());
    }
    return act;
}

static KCompressionDevice::CompressionType compressionTypeFor(const QString &mime_to_check)
{
    // The compressedMimeMap is here in case you have a very old shared mime database
    // that doesn't have inheritance info for things like gzeps, etc
    // Otherwise the "is()" calls below are just good enough
    static QHash<QString, KCompressionDevice::CompressionType> compressedMimeMap;
    static bool supportBzip = false;
    static bool supportXz = false;
    static bool supportZstd = false;

    const QString app_gzip(QStringLiteral("application/x-gzip"));
    const QString app_bzip(QStringLiteral("application/x-bzip"));
    const QString app_xz(QStringLiteral("application/x-xz"));
    const QString app_zstd(QStringLiteral("application/zstd"));
    if (compressedMimeMap.isEmpty()) {
        std::unique_ptr<KFilterBase> f;
        compressedMimeMap[QStringLiteral("image/x-gzeps")] = KCompressionDevice::GZip;
        // check we can read bzip2-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::BZip2));
        if (f.get()) {
            supportBzip = true;
            compressedMimeMap[QStringLiteral("application/x-bzpdf")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("application/x-bzpostscript")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("application/x-bzdvi")] = KCompressionDevice::BZip2;
            compressedMimeMap[QStringLiteral("image/x-bzeps")] = KCompressionDevice::BZip2;
        }
        // check if we can read XZ-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::Xz));
        if (f.get()) {
            supportXz = true;
        }
        // check if we can read zstd-compressed files
        f.reset(KCompressionDevice::filterForCompressionType(KCompressionDevice::Zstd));
        if (f.get()) {
            supportZstd = true;
        }
    }
    QHash<QString, KCompressionDevice::CompressionType>::const_iterator it = compressedMimeMap.constFind(mime_to_check);
    if (it != compressedMimeMap.constEnd()) {
        return it.value();
    }

    QMimeDatabase db;
    QMimeType mime = db.mimeTypeForName(mime_to_check);
    if (mime.isValid()) {
        if (mime.inherits(app_gzip)) {
            return KCompressionDevice::GZip;
        } else if (supportBzip && mime.inherits(app_bzip)) {
            return KCompressionDevice::BZip2;
        } else if (supportXz && mime.inherits(app_xz)) {
            return KCompressionDevice::Xz;
        } else if (supportZstd && mime.inherits(app_zstd)) {
            return KCompressionDevice::Zstd;
        }
    }

    return KCompressionDevice::None;
}

static Okular::EmbedMode detectEmbedMode(QWidget *parentWidget, QObject *parent, const QVariantList &args)
{
    Q_UNUSED(parentWidget);

    if (parent && (parent->objectName().startsWith(QLatin1String("okular::Shell")) || parent->objectName().startsWith(QLatin1String("okular/okular__Shell")))) {
        return Okular::NativeShellMode;
    }

    for (const QVariant &arg : args) {
        if (arg.metaType().id() == QMetaType::QString) {
            if (arg.toString() == QLatin1String("Print/Preview")) {
                return Okular::PrintPreviewMode;
            } else if (arg.toString() == QLatin1String("ViewerWidget")) {
                return Okular::ViewerWidgetMode;
            }
        }
    }

    return Okular::UnknownEmbedMode;
}

static QString detectConfigFileName(const QVariantList &args)
{
    for (const QVariant &arg : args) {
        if (arg.metaType().id() == QMetaType::QString) {
            QString argString = arg.toString();
            int separatorIndex = argString.indexOf(QStringLiteral("="));
            if (separatorIndex >= 0 && argString.left(separatorIndex) == QLatin1String("ConfigFileName")) {
                return argString.mid(separatorIndex + 1);
            }
        }
    }

    return QString();
}

#undef OKULAR_KEEP_FILE_OPEN

#ifdef OKULAR_KEEP_FILE_OPEN
static bool keepFileOpen()
{
    static bool keep_file_open = !qgetenv("OKULAR_NO_KEEP_FILE_OPEN").toInt();
    return keep_file_open;
}
#endif

int Okular::Part::numberOfParts = 0;

namespace Okular
{
Part::Part(QObject *parent, const QVariantList &args)
    : KParts::ReadWritePart(parent)
    , m_tempfile(nullptr)
    , m_documentOpenWithPassword(false)
    , m_swapInsteadOfOpening(false)
    , m_tocEnabled(false)
    , m_isReloading(false)
    , m_fileWasRemoved(false)
    , m_showMenuBarAction(nullptr)
    , m_showFullScreenAction(nullptr)
    , m_cliPresentation(false)
    , m_cliPrint(false)
    , m_cliPrintAndExit(false)
    , m_embedMode(detectEmbedMode(widget(), parent, args))
    , m_generatorGuiClient(nullptr)
    , m_keeper(nullptr)
{
    // make sure that the component name is charta otherwise the XMLGUI .rc files are not found
    // when this part is used in an application other than charta (e.g. unit tests)
    setComponentName(QStringLiteral("charta"), QString());

    setupConfigSkeleton(args);

#if HAVE_DBUS
    numberOfParts++;
    if (numberOfParts == 1) {
        m_registerDbusName = QStringLiteral("/charta");
    } else {
        m_registerDbusName = QStringLiteral("/charta%1").arg(numberOfParts);
    }
    QDBusConnection::sessionBus().registerObject(m_registerDbusName, this, QDBusConnection::ExportScriptableSlots);
#endif // HAVE_DBUS

    // connect the started signal to tell the job the mimetypes we like,
    // and get some more information from it
    connect(this, &KParts::ReadOnlyPart::started, this, &Part::slotJobStarted);

    // connect the completed signal so we can put the window caption when loading remote files
    connect(this, &Part::completed, this, &Part::setWindowTitleFromDocument);
    connect(this, &KParts::ReadOnlyPart::canceled, this, &Part::loadCancelled);

    // create browser extension (for printing when embedded into browser)
    m_bExtension = new BrowserExtension(this);

    const QStringList iconDirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation, QStringLiteral("charta/pics"), QStandardPaths::LocateDirectory);
    QIcon::setFallbackSearchPaths(QIcon::fallbackSearchPaths() << iconDirs);

    m_sidebar = new Sidebar(widget());
    setWidget(m_sidebar);
    connect(m_sidebar, &Sidebar::urlsDropped, this, &Part::handleDroppedUrls);

    // build the document
    m_document = new Okular::Document(widget());
    connect(m_document, &Document::linkFind, this, &Part::slotFind);
    connect(m_document, &Document::linkGoToPage, this, &Part::slotGoToPage);
    connect(m_document, &Document::linkPresentation, this, &Part::slotShowPresentation);
    connect(m_document, &Document::linkEndPresentation, this, &Part::slotHidePresentation);
    connect(m_document, &Document::openUrl, this, &Part::openUrlFromDocument);
    connect(m_document->bookmarkManager(), &BookmarkManager::openUrl, this, &Part::openUrlFromBookmarks);
    connect(m_document, &Document::close, this, &Part::close);
    connect(m_document, &Document::requestPrint, this, &Part::slotPrint);
    connect(m_document, &Document::requestSaveAs, this, [this] { slotSaveFileAs(); });
    connect(m_document, &Document::undoHistoryCleanChanged, this, [this](bool clean) {
        setModified(!clean);
        setWindowTitleFromDocument();
    });
    connect(m_document, &Document::annotationLayersChanged, this, [this] {
        setModified(true);
    });

    if (parent && parent->metaObject()->indexOfSlot(QMetaObject::normalizedSignature("slotQuit()").constData()) != -1) {
        connect(m_document, SIGNAL(quit()), parent, SLOT(slotQuit())); // clazy:exclude=old-style-connect
    } else {
        connect(m_document, &Document::quit, this, &Part::cannotQuit);
    }
    // widgets: ^searchbar (toolbar containing label and SearchWidget)
    //      m_searchToolBar = new KToolBar( parentWidget, "searchBar" );
    //      m_searchToolBar->boxLayout()->setSpacing( KDialog::spacingHint() );
    //      QLabel * sLabel = new QLabel( i18n( "&Search:" ), m_searchToolBar, "kde toolbar widget" );
    //      m_searchWidget = new SearchWidget( m_searchToolBar, m_document );
    //      sLabel->setBuddy( m_searchWidget );
    //      m_searchToolBar->setStretchableWidget( m_searchWidget );

    // [left toolbox optional item: Table of Contents] | []
    m_toc = new TOC(nullptr, m_document);
    connect(m_toc.data(), &TOC::hasTOC, this, &Part::enableTOC);
    connect(m_toc.data(), &TOC::rightClick, this, &Part::slotShowTOCMenu);

    // [left toolbox: Thumbnails and Bookmarks] | []
    QWidget *thumbsBox = new ThumbnailsBox(nullptr);
    thumbsBox->layout()->setSpacing(6);
    m_searchWidget = new SearchWidget(thumbsBox, m_document);
    thumbsBox->layout()->addWidget(m_searchWidget);
    m_thumbnailList = new ThumbnailList(thumbsBox, m_document);
    thumbsBox->layout()->addWidget(m_thumbnailList);
    //	ThumbnailController * m_tc = new ThumbnailController( thumbsBox, m_thumbnailList );
    connect(m_thumbnailList.data(), &ThumbnailList::rightClick, this, &Part::slotShowMenu);
    connect(m_thumbnailList.data(), &ThumbnailList::menuRequested, this, &Part::slotThumbnailMenu);
    connect(m_thumbnailList.data(), &ThumbnailList::pagesDeleted, this, &Part::slotDeletePages);
    connect(m_thumbnailList.data(), &ThumbnailList::pagesDuplicated, this, &Part::slotDuplicatePages);
    connect(m_thumbnailList.data(), &ThumbnailList::pageAddedBefore, this, &Part::slotInsertPageBefore);
    connect(m_thumbnailList.data(), &ThumbnailList::pageAddedAfter, this, &Part::slotInsertPageAfter);
    connect(m_thumbnailList.data(), &ThumbnailList::pageAdded, this, &Part::slotAddPage);
    connect(m_thumbnailList.data(), &ThumbnailList::pagesReordered, this, &Part::slotReorderPages);
    connect(m_thumbnailList.data(), &ThumbnailList::pageActivated, this, &Part::slotThumbnailPageActivated);
    m_sidebar->addItem(thumbsBox, QIcon::fromTheme(QStringLiteral("view-preview")), i18n("Thumbnails"));

    m_sidebar->setCurrentItem(thumbsBox);

    // [left toolbox: Reviews] | []
    m_reviewsWidget = new Reviews(nullptr, m_document);
    m_sidebar->addItem(m_reviewsWidget, QIcon::fromTheme(QStringLiteral("draw-freehand")), i18n("Annotations"));

    // [left toolbox: Bookmarks] | []
    m_bookmarkList = new BookmarkList(m_document, nullptr);
    m_sidebar->addItem(m_bookmarkList, QIcon::fromTheme(QStringLiteral("bookmarks")), i18n("Bookmarks"));

    // [signature panel] | []
    // The signature list used to live in the (now removed) left sidebar. It is now shown in
    // its own dialog, reachable from the Signatures menu of the menu bar.
    m_signatureDialog = new QDialog(widget());
    m_signatureDialog->setObjectName(QStringLiteral("signatureDialog"));
    m_signatureDialog->setWindowTitle(i18n("Signatures"));
    m_signatureDialog->resize(600, 400);
    auto *signatureLayout = new QVBoxLayout(m_signatureDialog);
    signatureLayout->setContentsMargins(0, 0, 0, 0);
    m_signaturePanel = new SignaturePanel(m_document, m_signatureDialog);
    signatureLayout->addWidget(m_signaturePanel);
    connect(m_signaturePanel.data(), &SignaturePanel::documentHasSignatures, this, &Part::enableSignaturesAction);

    // widgets: [] | [right 'pageView']
    QWidget *rightContainer = new QWidget(nullptr);
    m_sidebar->setMainWidget(rightContainer);
    QVBoxLayout *rightLayout = new QVBoxLayout(rightContainer);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);
    //	KToolBar * rtb = new KToolBar( rightContainer, "mainToolBarSS" );
    //	rightLayout->addWidget( rtb );
    m_migrationMessage = new KMessageWidget(rightContainer);
    m_migrationMessage->setVisible(false);
    m_migrationMessage->setWordWrap(true);
    m_migrationMessage->setMessageType(KMessageWidget::Warning);
    m_migrationMessage->setPosition(KMessageWidget::Position::Header);
    m_migrationMessage->setText(
        i18n("This document contains annotations or form data that were saved internally by an earlier version of this application. Internal storage is <b>no longer supported</b>.<br/>Please save to a file in order to move them if you want to continue "
             "to edit the document."));
    rightLayout->addWidget(m_migrationMessage);
    m_topMessage = new KMessageWidget(rightContainer);
    m_topMessage->setVisible(false);
    m_topMessage->setWordWrap(true);
    m_topMessage->setMessageType(KMessageWidget::Information);
    m_topMessage->setPosition(KMessageWidget::Position::Header);
    m_topMessage->setText(i18n("This document has embedded files. <a href=\"okular:/embeddedfiles\">Click here to see them</a> or go to File -> Embedded Files."));
    m_topMessage->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
    connect(m_topMessage, &KMessageWidget::linkActivated, this, &Part::slotShowEmbeddedFiles);
    rightLayout->addWidget(m_topMessage);
    m_formsMessage = new KMessageWidget(rightContainer);
    m_formsMessage->setVisible(false);
    m_formsMessage->setWordWrap(true);
    m_formsMessage->setMessageType(KMessageWidget::Information);
    m_formsMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_formsMessage);
    m_infoMessage = new KMessageWidget(rightContainer);
    m_infoMessage->setVisible(false);
    m_infoMessage->setWordWrap(true);
    m_infoMessage->setMessageType(KMessageWidget::Information);
    m_infoMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_infoMessage);
    m_infoTimer = new QTimer();
    m_infoTimer->setSingleShot(true);
    connect(m_infoTimer, &QTimer::timeout, m_infoMessage, &KMessageWidget::animatedHide);
    m_printMightDifferMessage = new KMessageWidget(rightContainer);
    m_printMightDifferMessage->setVisible(false);
    m_printMightDifferMessage->setWordWrap(true);
    m_printMightDifferMessage->setPosition(KMessageWidget::Position::Header);
    m_printMightDifferMessage->setText(
        i18nc("This is a normal pdf feature, but can be abused by hostile parties", "This document has elements that might be hidden or shown differently when printed. For important documents, please verify both."));
    rightLayout->addWidget(m_printMightDifferMessage);
    m_signatureMessage = new KMessageWidget(rightContainer);
    m_signatureMessage->setVisible(false);
    m_signatureMessage->setWordWrap(true);
    m_signatureMessage->setPosition(KMessageWidget::Position::Header);
    rightLayout->addWidget(m_signatureMessage);
#if HAVE_NEW_SIGNATURE_API
    m_signatureInProgressMessage = new KMessageWidget(rightContainer);
    m_signatureInProgressMessage->setCloseButtonVisible(false);
    m_signatureInProgressMessage->setVisible(false);
    m_signatureInProgressMessage->setWordWrap(true);
    m_signatureInProgressMessage->setText(i18n("Signing in progress. You can adjust the position and size of the signature"));
    m_signatureInProgressMessage->setPosition(KMessageWidget::Position::Header);
    QAction *finishSigningAction = new QAction(QIcon::fromTheme(QStringLiteral("dialog-ok-apply")), i18nc("@action:button finish the signing process", "Finish Signing"), this);
    connect(finishSigningAction, &QAction::triggered, this, &Part::finishSigning);
    m_signatureInProgressMessage->addAction(finishSigningAction);
    rightLayout->addWidget(m_signatureInProgressMessage);
#endif
    QWidget *pageViewContainer = new QWidget(rightContainer);
    QHBoxLayout *pageViewLayout = new QHBoxLayout(pageViewContainer);
    pageViewLayout->setContentsMargins(0, 0, 0, 0);
    pageViewLayout->setSpacing(0);
    QWidget *optionsBar = new OptionsBar(pageViewContainer);
    pageViewLayout->addWidget(optionsBar);
    m_pageView = new PageView(pageViewContainer, m_document);
    pageViewLayout->addWidget(m_pageView);
    m_annotationLayersWidget = new AnnotationLayersWidget(m_document, m_pageView, pageViewContainer);
    rightContainer->setFocusProxy(m_pageView);
    QMetaObject::invokeMethod(m_pageView, "setFocus", Qt::QueuedConnection); // usability setting
    //    m_splitter->setFocusProxy(m_pageView);
    connect(m_pageView.data(), &PageView::rightClick, this, &Part::slotShowMenu);
    connect(m_pageView, &PageView::triggerSearch, this, [this](const QString &searchText) {
        m_findBar->startSearch(searchText);
        slotShowFindBar();
    });
    connect(m_document, &Document::error, this, &Part::errorMessage);
    connect(m_document, &Document::warning, this, &Part::warningMessage);
    connect(m_document, &Document::notice, this, &Part::noticeMessage);
    connect(m_document, &Document::sourceReferenceActivated, this, &Part::slotHandleActivatedSourceReference);
    connect(m_pageView.data(), &PageView::fitWindowToPage, this, &Part::fitWindowToPage);

    // The document view and the Document Builder share the right-hand side of the window.
    m_mainStack = new QStackedWidget(rightContainer);
    m_mainStack->setObjectName(QStringLiteral("mainStack"));
    m_mainStack->addWidget(pageViewContainer);
    m_documentBuilder = new DocumentBuilderWidget(m_mainStack);
    connect(m_documentBuilder.data(), &DocumentBuilderWidget::closeRequested, this, &Part::slotCloseDocumentBuilder);
    connect(m_documentBuilder.data(), &DocumentBuilderWidget::openExportedDocument, this, &Part::openExportedDocument);
    connect(m_documentBuilder.data(), &DocumentBuilderWidget::addRecentFile, this, &Part::requestAddRecentFile);
    connect(m_documentBuilder.data(), &DocumentBuilderWidget::documentSaved, this, &Part::slotDocumentBuilderSaved);
    m_mainStack->addWidget(m_documentBuilder);
    rightLayout->addWidget(m_mainStack, 1);

    m_signaturePanel->setPageView(m_pageView);
    m_findBar = new FindBar(m_document, rightContainer);
    m_findBar->setObjectName(QStringLiteral("findBar"));
    rightLayout->addWidget(m_findBar);
    m_bottomBar = new QWidget(rightContainer);
    m_bottomBar->setObjectName(QStringLiteral("bottomBar"));
    QHBoxLayout *bottomBarLayout = new QHBoxLayout(m_bottomBar);
    m_pageSizeLabel = new PageSizeLabel(m_bottomBar, m_document);
    bottomBarLayout->setContentsMargins(0, 0, 0, 0);
    bottomBarLayout->setSpacing(0);
    bottomBarLayout->addItem(new QSpacerItem(5, 5, QSizePolicy::Expanding, QSizePolicy::Minimum));
    m_miniBarLogic = new MiniBarLogic(this, m_document);
    m_miniBar = new MiniBar(m_bottomBar, m_miniBarLogic);
    bottomBarLayout->addWidget(m_miniBar);
    bottomBarLayout->addWidget(m_pageSizeLabel);
    rightLayout->addWidget(m_bottomBar);

    connect(m_findBar, &FindBar::forwardKeyPressEvent, m_pageView, &PageView::externalKeyPressEvent);
    connect(m_findBar, &FindBar::onCloseButtonPressed, m_pageView, qOverload<>(&PageView::setFocus));
    connect(m_miniBar, &MiniBar::forwardKeyPressEvent, m_pageView, &PageView::externalKeyPressEvent);
    connect(m_pageView.data(), &PageView::escPressed, m_findBar, &FindBar::resetSearch);
    connect(m_pageView.data(), &PageView::requestOpenNewlySignedFile, this, &Part::requestOpenNewlySignedFile);

    connect(m_reviewsWidget.data(), &Reviews::openAnnotationWindow, m_pageView.data(), &PageView::openAnnotationWindow);

    // add document observers
    m_document->addObserver(this);
    m_document->addObserver(m_thumbnailList);
    m_document->addObserver(m_pageView);
    m_document->registerView(m_pageView);
    m_document->addObserver(m_toc);
    m_document->addObserver(m_miniBarLogic);
    m_document->addObserver(m_reviewsWidget);
    m_document->addObserver(m_pageSizeLabel);
    m_document->addObserver(m_bookmarkList);
    m_document->addObserver(m_signaturePanel);

    connect(m_document->bookmarkManager(), &BookmarkManager::saved, this, &Part::slotRebuildBookmarkMenu);

    setupViewerActions();
#if HAVE_NEW_SIGNATURE_API
    connect(m_pageView.data(), &PageView::signingStarted, this, [this] {
        m_signatureInProgressMessage->setVisible(true);
        m_saveAs->setEnabled(false);
        m_save->setEnabled(false);
    });
#endif

    if (m_embedMode != ViewerWidgetMode) {
        setupActions();
    } else {
        setViewerShortcuts();
    }

    // document watcher and reloader
    m_watcher = new KDirWatch(this);
    connect(m_watcher, &KDirWatch::dirty, this, &Part::slotFileDirty);
    connect(m_watcher, &KDirWatch::created, this, &Part::slotFileDirty);
    connect(m_watcher, &KDirWatch::deleted, this, &Part::slotFileDirty);
    m_dirtyHandler = new QTimer(this);
    m_dirtyHandler->setSingleShot(true);
    connect(m_dirtyHandler, &QTimer::timeout, this, [this] { slotAttemptReload(); });

    m_autoSaveTimer = new QTimer(this);
    connect(m_autoSaveTimer, &QTimer::timeout, this, &Part::slotAutoSave);
    m_autoSaveRetryTimer = new QTimer(this);
    m_autoSaveRetryTimer->setSingleShot(true);
    connect(m_autoSaveRetryTimer, &QTimer::timeout, this, &Part::slotAutoSave);
    m_lastUserInteraction.start();
    // Only used to learn when the user last interacted with the document view
    m_pageView->installEventFilter(this);
    m_pageView->viewport()->installEventFilter(this);

    m_maxRecentItems = Okular::Settings::maxRecentItems();

    slotNewConfig();

    // keep us informed when the user changes settings
    connect(Okular::Settings::self(), &KCoreConfigSkeleton::configChanged, this, &Part::slotNewConfig);

#if HAVE_SPEECH
    // [SPEECH] check for TTS presence and usability
    Okular::Settings::setUseTTS(true);
    Okular::Settings::self()->save();
#endif

    rebuildBookmarkMenu(false);

    if (m_embedMode == ViewerWidgetMode) {
        // set the XML-UI resource file for the viewer mode
        setXMLFile(QStringLiteral("part-viewermode.rc"));
    } else {
        // set our main XML-UI resource file
        setXMLFile(QStringLiteral("part.rc"));
    }

    m_pageView->setupBaseActions(actionCollection());

    m_sidebar->setSidebarVisibility(false);
    if (m_embedMode != PrintPreviewMode) {
        // now set up actions that are required for all remaining modes
        m_pageView->setupViewerActions(actionCollection());
        // and if we are not in viewer mode, we want the full GUI
        if (m_embedMode != ViewerWidgetMode) {
            unsetDummyMode();
        }
    }

    // ensure history actions are in the correct state
    updateViewActions();

    // also update the state of the actions in the page view
    m_pageView->updateActionState(false, false);

    if (m_embedMode == NativeShellMode) {
        m_sidebar->setAutoFillBackground(false);
    }

#ifdef OKULAR_KEEP_FILE_OPEN
    m_keeper = new FileKeeper();
#endif
}

void Part::setupConfigSkeleton(const QVariantList &args)
{
    const QLatin1String configFileName("chartapartrc");

    // first, we check if a config file name has been specified
    QString configFilePath = detectConfigFileName(args);

    if (configFilePath.isEmpty()) {
        configFilePath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QLatin1Char('/') + configFileName;
    }

    KSharedConfigPtr config = KSharedConfig::openConfig(configFilePath);

    // Configuration update: SlidesTransitionsEnabled -> SlidesTransition = NoTransitions.
    // See https://invent.kde.org/graphics/okular/-/merge_requests/357
    KConfigGroup slidesConfigGroup = config.data()->group(QStringLiteral("Dlg Presentation"));
    if (slidesConfigGroup.readEntry<bool>("SlidesTransitionsEnabled", true) == false) {
        slidesConfigGroup.writeEntry("SlidesTransition", "NoTransitions");
    }
    slidesConfigGroup.deleteEntry("SlidesTransitionsEnabled");
    config.data()->sync();

    Okular::Settings::instance(config);
}

void Part::setupViewerActions()
{
    // ACTIONS
    KActionCollection *ac = actionCollection();

    // Page Traversal actions
    m_gotoPage = KStandardAction::gotoPage(this, SLOT(slotGoToPage()), ac);
    ac->setDefaultShortcuts(m_gotoPage, KStandardShortcut::gotoLine());
    // dirty way to activate gotopage when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::gotoPage, m_gotoPage, &QAction::trigger);

    m_prevPage = KStandardAction::prior(this, SLOT(slotPreviousPage()), ac);
    m_prevPage->setIconText(i18nc("Previous page", "Previous"));
    m_prevPage->setToolTip(i18n("Go back to the Previous Page"));
    m_prevPage->setWhatsThis(i18n("Moves to the previous page of the document"));
    ac->setDefaultShortcut(m_prevPage, QKeySequence());
    // dirty way to activate prev page when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::prevPage, m_prevPage, &QAction::trigger);

    m_nextPage = KStandardAction::next(this, SLOT(slotNextPage()), ac);
    m_nextPage->setIconText(i18nc("Next page", "Next"));
    m_nextPage->setToolTip(i18n("Advance to the Next Page"));
    m_nextPage->setWhatsThis(i18n("Moves to the next page of the document"));
    ac->setDefaultShortcut(m_nextPage, QKeySequence());
    // dirty way to activate next page when pressing miniBar's button
    connect(m_miniBar.data(), &MiniBar::nextPage, m_nextPage, &QAction::trigger);

    m_beginningOfDocument = KStandardAction::firstPage(this, SLOT(slotGotoFirst()), ac);
    ac->addAction(QStringLiteral("first_page"), m_beginningOfDocument);
    m_beginningOfDocument->setText(i18n("Beginning of the document"));
    m_beginningOfDocument->setWhatsThis(i18n("Moves to the beginning of the document"));

    m_endOfDocument = KStandardAction::lastPage(this, SLOT(slotGotoLast()), ac);
    ac->addAction(QStringLiteral("last_page"), m_endOfDocument);
    m_endOfDocument->setText(i18n("End of the document"));
    m_endOfDocument->setWhatsThis(i18n("Moves to the end of the document"));

    // we do not want back and next in history in the dummy mode
    m_historyBack = nullptr;
    m_historyNext = nullptr;

    m_addBookmark = KStandardAction::addBookmark(this, SLOT(slotAddBookmark()), ac);
    m_addBookmarkText = m_addBookmark->text();
    m_addBookmarkIcon = m_addBookmark->icon();
    m_bookmarkList->setAddBookmarkAction(m_addBookmark);

    m_renameBookmark = ac->addAction(QStringLiteral("rename_bookmark"));
    m_renameBookmark->setText(i18n("Rename Bookmark"));
    m_renameBookmark->setIcon(QIcon::fromTheme(QStringLiteral("edit-rename")));
    m_renameBookmark->setWhatsThis(i18n("Rename the current bookmark"));
    connect(m_renameBookmark, &QAction::triggered, this, &Part::slotRenameCurrentViewportBookmark);

    m_prevBookmark = ac->addAction(QStringLiteral("previous_bookmark"));
    m_prevBookmark->setText(i18n("Previous Bookmark"));
    m_prevBookmark->setIcon(QIcon::fromTheme(QStringLiteral("go-up-search")));
    m_prevBookmark->setWhatsThis(i18n("Go to the previous bookmark"));
    connect(m_prevBookmark, &QAction::triggered, this, &Part::slotPreviousBookmark);

    m_nextBookmark = ac->addAction(QStringLiteral("next_bookmark"));
    m_nextBookmark->setText(i18n("Next Bookmark"));
    m_nextBookmark->setIcon(QIcon::fromTheme(QStringLiteral("go-down-search")));
    m_nextBookmark->setWhatsThis(i18n("Go to the next bookmark"));
    connect(m_nextBookmark, &QAction::triggered, this, &Part::slotNextBookmark);

    m_copy = nullptr;
    m_copyWithoutLineBreaks = nullptr;

    m_selectAll = nullptr;
    m_selectCurrentPage = nullptr;

    // Find and other actions
    m_find = KStandardAction::find(this, SLOT(slotShowFindBar()), ac);
    QList<QKeySequence> s = m_find->shortcuts();
    s.append(QKeySequence(Qt::Key_Slash));
    ac->setDefaultShortcuts(m_find, s);
    m_find->setEnabled(false);

    m_findNext = KStandardAction::findNext(this, SLOT(slotFindNext()), ac);
    m_findNext->setEnabled(false);

    m_findPrev = KStandardAction::findPrev(this, SLOT(slotFindPrev()), ac);
    m_findPrev->setEnabled(false);

    m_save = nullptr;
    m_saveAs = nullptr;
    m_openContainingFolder = nullptr;

    m_hamburgerMenuAction = nullptr;

    QAction *prefs = KStandardAction::preferences(this, SLOT(slotPreferences()), ac);
    if (m_embedMode == NativeShellMode) {
        prefs->setText(i18n("Configure Charta…"));
    } else {
        // TODO: improve this message
        prefs->setText(i18n("Configure Viewer…"));
    }

    m_printPreview = KStandardAction::printPreview(this, SLOT(slotPrintPreview()), ac);
    m_printPreview->setEnabled(false);

    m_showBottomBar = nullptr;
    m_showSignaturePanel = nullptr;

    m_showProperties = ac->addAction(QStringLiteral("properties"));
    m_showProperties->setText(i18n("&Properties"));
    m_showProperties->setIcon(QIcon::fromTheme(QStringLiteral("document-properties")));
    ac->setDefaultShortcuts(m_showProperties, {QKeySequence(Qt::ALT | Qt::Key_Return)});
    connect(m_showProperties, &QAction::triggered, this, &Part::slotShowProperties);
    m_showProperties->setEnabled(false);

    m_showEmbeddedFiles = nullptr;
    m_showPresentation = nullptr;

    m_exportAs = nullptr;
    m_exportAsMenu = nullptr;
    m_exportAsText = nullptr;
    m_exportAsDocArchive = nullptr;

    m_pasteAnnotation = nullptr;

#if HAVE_PURPOSE
    m_share = nullptr;
    m_shareMenu = nullptr;
#endif

    m_presentationDrawingActions = nullptr;

    m_aboutBackend = ac->addAction(QStringLiteral("help_about_backend"));
    m_aboutBackend->setText(i18n("About Backend"));
    m_aboutBackend->setEnabled(false);
    connect(m_aboutBackend, &QAction::triggered, this, &Part::slotAboutBackend);

    QAction *reloadAction = ac->add<QAction>(QStringLiteral("file_reload"));
    reloadAction->setText(i18n("Reloa&d"));
    reloadAction->setIcon(QIcon::fromTheme(QStringLiteral("view-refresh")));
    reloadAction->setWhatsThis(i18n("Reload the current document from disk."));
    connect(reloadAction, &QAction::triggered, this, &Part::slotReload);
    ac->setDefaultShortcuts(reloadAction, KStandardShortcut::reload());
    m_reload = reloadAction;

    m_closeFindBar = ac->addAction(QStringLiteral("close_find_bar"), this, SLOT(slotHideFindBar()));
    m_closeFindBar->setText(i18n("Close &Find Bar"));
    ac->setDefaultShortcut(m_closeFindBar, QKeySequence(Qt::Key_Escape));
    m_closeFindBar->setEnabled(false);

    QAction *configureColorModes = new QAction(i18nc("@action", "Configure Color Modes…"), ac);
    ac->addAction(QStringLiteral("options_configure_color_modes"), configureColorModes);
    configureColorModes->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    connect(configureColorModes, &QAction::triggered, this, &Part::slotAccessibilityPreferences);

    if (!m_pageView->findChild<QWidget *>(QStringLiteral("pageNavigationIsland"), Qt::FindDirectChildrenOnly)) {
        new PageNavigationIsland(m_pageView, m_miniBarLogic, m_gotoPage, m_prevPage, m_nextPage);
    }

    QWidget *pageViewContainer = m_pageView->parentWidget();
    OptionsBar *optionsBar = dynamic_cast<OptionsBar *>(pageViewContainer->findChild<QWidget *>(QStringLiteral("optionsBar"), Qt::FindDirectChildrenOnly));
    if (optionsBar && !pageViewContainer->findChild<QObject *>(QStringLiteral("optionsPanelHost"), Qt::FindDirectChildrenOnly)) {
        auto *optionsPanelHost = new OptionsPanelHost(pageViewContainer, optionsBar, m_document, m_thumbnailList, m_searchWidget, m_reviewsWidget, m_annotationLayersWidget, prefs);
        optionsPanelHost->setObjectName(QStringLiteral("optionsPanelHost"));
        m_optionsPanelHost = optionsPanelHost;
    }
    if (optionsBar) {
        m_builderButton = optionsBar->findChild<QToolButton *>(QStringLiteral("optionsBuilderButton"));
        if (m_builderButton) {
            connect(m_builderButton.data(), &QToolButton::clicked, this, &Part::slotOpenDocumentBuilder);
        }
    }
}

void Part::setViewerShortcuts()
{
    // No default keyboard shortcuts assigned here.
    // Core navigation (arrows, PgUp/PgDn, Space, Home/End) runs in PageView::keyPressEvent.
    // Zoom: Ctrl++ / Ctrl+- / Ctrl+0. Find: Ctrl+F / /. Cancel: Esc.
}

void Part::setupActions()
{
    KActionCollection *ac = actionCollection();

    auto manager = new KColorSchemeManager(this);
    KActionMenu *schemeMenu = KColorSchemeMenu::createMenu(manager, this);
    ac->addAction(QStringLiteral("colorscheme_menu"), schemeMenu->menu()->menuAction());

    m_copy = KStandardAction::create(KStandardAction::Copy, nullptr, nullptr, ac);
    connect(m_copy, &QAction::triggered, this, &Part::slotCopyTextSelectionOrAnnotation);

    m_pasteAnnotation = ac->addAction(QStringLiteral("annotation_paste"));
    m_pasteAnnotation->setText(i18n("Paste Annotation"));
    m_pasteAnnotation->setIcon(QIcon::fromTheme(QStringLiteral("edit-paste")));
    ac->setDefaultShortcut(m_pasteAnnotation, QKeySequence::Paste);
    m_pasteAnnotation->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    m_pageView->addAction(m_pasteAnnotation);

    connect(m_pasteAnnotation, &QAction::triggered, this, &Part::slotPasteAnnotation);
    m_pasteAnnotation->setEnabled(false);

    // Copy-without-line-breaks action
    m_copyWithoutLineBreaks = ac->addAction(QStringLiteral("edit_copy_without_line_breaks"));
    m_copyWithoutLineBreaks->setText(i18n("Copy Text (Without line breaks)"));

    m_copyWithoutLineBreaks->setIcon(QIcon::fromTheme(QStringLiteral("edit-copy")));
    connect(m_copyWithoutLineBreaks, &QAction::triggered, this, [this]() { m_pageView->copyTextSelection(PageView::TextCopyMode::WithoutLineBreaks); });
    m_copyWithoutLineBreaks->setEnabled(false);

    m_selectAll = KStandardAction::selectAll(m_pageView, SLOT(selectAll()), ac);

    // Setup select all action for the current page
    m_selectCurrentPage = ac->addAction(QStringLiteral("edit_select_all_current_page"));
    m_selectCurrentPage->setText(i18n("Select All Text on Current Page"));
    connect(m_selectCurrentPage, &QAction::triggered, m_pageView, &PageView::slotSelectPage);
    m_selectCurrentPage->setEnabled(false);

    m_save = KStandardAction::save(this, [this] { saveFile(); }, ac);

    m_save->setEnabled(false);

    m_saveAs = KStandardAction::saveAs(this, SLOT(slotSaveFileAs()), ac);
    m_saveAs->setEnabled(false);
    m_migrationMessage->addAction(m_saveAs);

    m_showBottomBar = ac->add<KToggleAction>(QStringLiteral("show_bottombar"));
    m_showBottomBar->setText(i18n("Show &Page Bar"));
    connect(m_showBottomBar, &QAction::toggled, this, &Part::slotShowBottomBar);
    m_showBottomBar->setChecked(Okular::Settings::showBottomBar());
    slotShowBottomBar();

    m_showSignaturePanel = ac->add<QAction>(QStringLiteral("show_signatures"));
    m_showSignaturePanel->setText(i18n("Show Signatures…"));
    m_showSignaturePanel->setIcon(QIcon::fromTheme(QStringLiteral("application-pkcs7-signature")));
    // Enabled as soon as a document with signatures is loaded (see enableSignaturesAction()).
    m_showSignaturePanel->setEnabled(false);
    connect(m_showSignaturePanel, &QAction::triggered, this, &Part::showSignaturesDialog);

    m_showEmbeddedFiles = ac->addAction(QStringLiteral("embedded_files"));
    m_showEmbeddedFiles->setText(i18n("&Embedded Files"));
    m_showEmbeddedFiles->setIcon(QIcon::fromTheme(QStringLiteral("mail-attachment")));
    connect(m_showEmbeddedFiles, &QAction::triggered, this, &Part::slotShowEmbeddedFiles);
    m_showEmbeddedFiles->setEnabled(false);

    m_exportAs = ac->addAction(QStringLiteral("file_export_as"));
    m_exportAs->setText(i18n("E&xport As"));
    m_exportAs->setIcon(QIcon::fromTheme(QStringLiteral("document-export")));
    m_exportAsMenu = new QMenu();
    connect(m_exportAsMenu, &QMenu::triggered, this, &Part::slotExportAs);
    m_exportAs->setMenu(m_exportAsMenu);
    m_exportAsText = actionForExportFormat(Okular::ExportFormat::standardFormat(Okular::ExportFormat::PlainText), m_exportAsMenu);
    m_exportAsMenu->addAction(m_exportAsText);
    m_exportAs->setEnabled(false);
    m_exportAsText->setEnabled(false);

#if HAVE_PURPOSE
    m_share = ac->addAction(QStringLiteral("file_share"));
    m_share->setText(i18n("S&hare"));
    m_share->setIcon(QIcon::fromTheme(QStringLiteral("document-share")));
    m_share->setEnabled(false);
    m_shareMenu = new Purpose::Menu();
    connect(m_shareMenu, &Purpose::Menu::finished, this, &Part::slotShareActionFinished);
    m_share->setMenu(m_shareMenu);
#endif

    m_showPresentation = ac->addAction(QStringLiteral("presentation"));
    m_showPresentation->setText(i18n("P&resentation"));
    m_showPresentation->setIcon(QIcon::fromTheme(QStringLiteral("view-presentation")));
    connect(m_showPresentation, &QAction::triggered, this, &Part::slotShowPresentation);
    ac->setDefaultShortcut(m_showPresentation, QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_P));
    m_showPresentation->setEnabled(false);

    m_openContainingFolder = ac->addAction(QStringLiteral("open_containing_folder"));
    m_openContainingFolder->setText(i18n("Open Con&taining Folder"));
    m_openContainingFolder->setIcon(QIcon::fromTheme(QStringLiteral("document-open-folder")));
    connect(m_openContainingFolder, &QAction::triggered, this, &Part::slotOpenContainingFolder);
    m_openContainingFolder->setEnabled(false);

    if (m_embedMode == Okular::NativeShellMode) { // This hamburger menu is designed to be quite Okular-specific.
        m_hamburgerMenuAction = KStandardAction::hamburgerMenu(nullptr, nullptr, ac);
        if (auto *mainWindow = findMainWindow()) {
            m_hamburgerMenuAction->setMenuBar(mainWindow->menuBar());
        }
        connect(m_hamburgerMenuAction, &KHamburgerMenu::aboutToShowMenu, this, &Part::slotUpdateHamburgerMenu);
    }

    QAction *importPS = ac->addAction(QStringLiteral("import_ps"));
    importPS->setText(i18n("&Import PostScript as PDF…"));
    importPS->setIcon(QIcon::fromTheme(QStringLiteral("document-import")));
    connect(importPS, &QAction::triggered, this, &Part::slotImportPSFile);

    KToggleAction *blackscreenAction = new KToggleAction(i18n("Switch Blackscreen Mode"), ac);
    ac->addAction(QStringLiteral("switch_blackscreen_mode"), blackscreenAction);
    ac->setDefaultShortcut(blackscreenAction, QKeySequence());
    blackscreenAction->setIcon(QIcon::fromTheme(QStringLiteral("view-presentation")));
    blackscreenAction->setEnabled(false);

    m_presentationDrawingActions = new DrawingToolActions(ac);

    QAction *eraseDrawingAction = new QAction(i18n("Erase Drawing"), ac);
    ac->addAction(QStringLiteral("presentation_erase_drawings"), eraseDrawingAction);
    eraseDrawingAction->setIcon(QIcon::fromTheme(QStringLiteral("draw-eraser-delete-objects")));
    eraseDrawingAction->setEnabled(false);

    QAction *configureAnnotations = new QAction(i18n("Configure Annotations…"), ac);
    ac->addAction(QStringLiteral("options_configure_annotations"), configureAnnotations);
    configureAnnotations->setIcon(QIcon::fromTheme(QStringLiteral("configure")));
    connect(configureAnnotations, &QAction::triggered, this, &Part::slotAnnotationPreferences);

    QAction *playPauseAction = new QAction(i18n("Play/Pause Presentation"), ac);
    ac->addAction(QStringLiteral("presentation_play_pause"), playPauseAction);
    playPauseAction->setEnabled(false);
}

Part::~Part()
{
#if HAVE_DBUS
    QDBusConnection::sessionBus().unregisterObject(m_registerDbusName);
#endif // HAVE_DBUS

    m_document->removeObserver(this);

    if (m_document->isOpened()) {
        Part::closeUrl(false);
    }

    // A document that was never saved only exists as a temporary file: it goes away with the part
    cleanupUntitledTempFile();

    delete m_optionsPanelHost;
    delete m_annotationLayersWidget.data();
    delete m_toc;
    delete m_pageView;
    delete m_thumbnailList;
    delete m_miniBar;
    delete m_miniBarLogic;
    delete m_bottomBar;
    delete m_pageSizeLabel;
    delete m_reviewsWidget;
    delete m_bookmarkList;
    delete m_infoTimer;
    delete m_signaturePanel;

    delete m_document;

    delete m_tempfile;

    qDeleteAll(m_bookmarkActions);

    delete m_exportAsMenu;
#if HAVE_PURPOSE
    delete m_shareMenu;
#endif

#ifdef OKULAR_KEEP_FILE_OPEN
    delete m_keeper;
#endif
}

bool Part::openDocument(const QUrl &url, uint page)
{
    Okular::DocumentViewport vp(page - 1);
    vp.rePos.enabled = true;
    vp.rePos.normalizedX = 0;
    vp.rePos.normalizedY = 0;
    vp.rePos.pos = Okular::DocumentViewport::TopLeft;
    if (vp.isValid()) {
        m_document->setNextDocumentViewport(vp);
    }
    return openUrl(url);
}

void Part::startPresentation()
{
    m_cliPresentation = true;
}

QStringList Part::supportedMimeTypes() const
{
    return m_document->supportedMimeTypes();
}

QUrl Part::realUrl() const
{
    if (!m_realUrl.isEmpty()) {
        return m_realUrl;
    }

    return url();
}

// ViewerInterface

void Part::showSourceLocation(const QString &fileName, int line, int column, bool showGraphically)
{
    Q_UNUSED(column);

    const QString u = QStringLiteral("src:%1 %2").arg(line + 1).arg(fileName);
    GotoAction action(QString(), u);
    m_document->processAction(&action);
    if (showGraphically) {
        m_pageView->setLastSourceLocationViewport(m_document->viewport());
    }
}

void Part::clearLastShownSourceLocation()
{
    m_pageView->clearLastSourceLocationViewport();
}

bool Part::isWatchFileModeEnabled() const
{
    return !m_watcher->signalsBlocked();
}

void Part::setWatchFileModeEnabled(bool enabled)
{
    // Don't call 'KDirWatch::stopScan()' in here (as of KDE Frameworks 5.51.0, see bug 400541)!
    // 'KDirWatch::stopScan' has a bug that may affect other code paths that make use of KDirWatch
    // (other loaded KParts, for example).
    if (isWatchFileModeEnabled() == enabled) {
        return;
    }

    m_watcher->blockSignals(!enabled);

    if (!enabled) {
        m_dirtyHandler->stop();
    }
}

bool Part::areSourceLocationsShownGraphically() const
{
    return m_pageView->areSourceLocationsShownGraphically();
}

void Part::setShowSourceLocationsGraphically(bool show)
{
    m_pageView->setShowSourceLocationsGraphically(show);
}

bool Part::openNewFilesInTabs() const
{
    return Okular::Settings::self()->shellOpenFileInTabs();
}

QWidget *Part::getSideContainer() const
{
    return m_sidebar->getSideContainer();
}

bool Part::activateTabIfAlreadyOpenFile() const
{
    return Okular::Settings::self()->switchToTabIfOpen();
}

void Part::setModified(bool modified)
{
    KParts::ReadWritePart::setModified(modified);

    if (modified && !m_save->isEnabled()
#if HAVE_NEW_SIGNATURE_API
        && !m_signatureInProgressMessage->isVisible()
#endif
    ) {
        if (!m_warnedAboutModifyingUnsaveableDocument) {
            m_warnedAboutModifyingUnsaveableDocument = true;
            KMessageBox::information(widget(),
                                     i18n("You have just modified the open document, but this kind of document can not be saved.\nAny modification will be lost once Charta is closed."),
                                     i18n("Document can't be saved"),
                                     QStringLiteral("warnAboutUnsaveableDocuments"));
        }
    }
}

void Part::slotHandleActivatedSourceReference(const QString &absFileName, int line, int col, bool *handled)
{
    Q_EMIT openSourceReference(absFileName, line, col);
    if (m_embedMode == Okular::ViewerWidgetMode) {
        *handled = true;
    }
}

void Part::openUrlFromDocument(const QUrl &url)
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    if (url.isLocalFile()) {
        if (!QFile::exists(url.toLocalFile())) {
            KMessageBox::error(widget(), i18n("Could not open '%1'. File does not exist", url.toDisplayString()));
            return;
        }
    } else {
        KIO::StatJob *statJob = KIO::stat(url, KIO::StatJob::SourceSide);
        KJobWidgets::setWindow(statJob, widget());
        if (!statJob->exec() || statJob->error()) {
            KMessageBox::error(widget(), i18n("Could not open '%1' (%2) ", url.toDisplayString(), statJob->errorString()));
            return;
        }
    }

    Q_EMIT m_bExtension->openUrlNotify();
    Q_EMIT m_bExtension->setLocationBarUrl(url.toDisplayString());
    openUrl(url);
}

void Part::openUrlFromBookmarks(const QUrl &_url)
{
    QUrl url = _url;
    Okular::DocumentViewport vp(_url.fragment(QUrl::FullyDecoded));
    if (vp.isValid()) {
        m_document->setNextDocumentViewport(vp);
    }
    url.setFragment(QString());
    if (m_document->currentDocument() == url) {
        if (vp.isValid()) {
            m_document->setViewport(vp);
        }
    } else {
        openUrl(url);
    }
}

void Part::handleDroppedUrls(const QList<QUrl> &urls)
{
    if (urls.isEmpty()) {
        return;
    }

    if (m_embedMode != NativeShellMode || !openNewFilesInTabs()) {
        openUrlFromDocument(urls.first());
        return;
    }

    Q_EMIT urlsDropped(urls);
}

void Part::slotJobStarted(KIO::Job *job)
{
    if (job) {
        job->addMetaData(QStringLiteral("accept"), supportedMimeTypes().join(QStringLiteral(", ")) + QStringLiteral(", */*;q=0.5"));

        connect(job, &KJob::result, this, &Part::slotJobFinished);
    }
}

void Part::slotJobFinished(KJob *job)
{
    if (job->error() == KIO::ERR_USER_CANCELED) {
        m_pageView->displayMessage(i18n("The loading of %1 has been canceled.", realUrl().toDisplayString(QUrl::PreferLocalFile)));
    }
}

void Part::loadCancelled(const QString &reason)
{
    Q_EMIT setWindowCaption(QString());
    resetStartArguments();

    // when m_viewportDirty.pageNumber != -1 we come from slotAttemptReload
    // so we don't want to show an ugly messagebox just because the document is
    // taking more than usual to be recreated
    if (m_viewportDirty.pageNumber == -1) {
        if (m_urlWithFragment.isValid() && !m_urlWithFragment.isLocalFile()) {
            tryOpeningUrlWithFragmentAsName();
        } else if (!reason.isEmpty()) {
            KMessageBox::error(widget(), i18n("Could not open %1. Reason: %2", url().toDisplayString(), reason));
        }
    }
}

void Part::setWindowTitleFromDocument()
{
    // If 'DocumentTitle' should be used, check if the document has one. If
    // either case is false, use the file name.
    QString title = Okular::Settings::displayDocumentNameOrPath() == Okular::Settings::EnumDisplayDocumentNameOrPath::Path ? realUrl().toDisplayString(QUrl::PreferLocalFile) : realUrl().fileName();

    if (Okular::Settings::displayDocumentTitle()) {
        const QString docTitle = m_document->metaData(QStringLiteral("DocumentTitle")).toString();
        if (!docTitle.isEmpty() && !docTitle.trimmed().isEmpty()) {
            title = docTitle;
        }
    }

    Q_EMIT setWindowCaption(title);
}

void Part::notifySetup(const QList<Okular::Page *> & /*pages*/, int setupFlags)
{
    // Hide the migration message if the user has just migrated. Otherwise,
    // if m_migrationMessage is already hidden, this does nothing.
    if (!m_document->isDocdataMigrationNeeded()) {
        m_migrationMessage->animatedHide();
    }

    if (!(setupFlags & Okular::DocumentObserver::DocumentChanged)) {
        return;
    }

    rebuildBookmarkMenu();
    updateAboutBackendAction();
    m_findBar->resetSearch();
    m_searchWidget->setEnabled(m_document->supportsSearching());
}

void Part::notifyViewportChanged(bool /*smoothMove*/)
{
    updateViewActions();
}

void Part::notifyPageChanged(int page, int flags)
{
    if (!(flags & Okular::DocumentObserver::Bookmark)) {
        return;
    }

    rebuildBookmarkMenu();
    if (page == m_document->viewport().pageNumber) {
        updateBookmarksActions();
    }
}

void Part::goToPage(uint page)
{
    if (page <= m_document->pages()) {
        m_document->setViewportPage(page - 1);
    }
}

void Part::openDocument(const QString &doc)
{
    openUrl(QUrl::fromUserInput(doc));
}

uint Part::pages()
{
    return m_document->pages();
}

uint Part::currentPage()
{
    return m_document->pages() ? m_document->currentPage() + 1 : 0;
}

QString Part::currentDocument()
{
    return m_document->currentDocument().toDisplayString(QUrl::PreferLocalFile);
}

QString Part::documentMetaData(const QString &metaData) const
{
    const Okular::DocumentInfo info = m_document->documentInfo();
    return info.get(metaData);
}

bool Part::slotImportPSFile()
{
    QString app = QStandardPaths::findExecutable(QStringLiteral("ps2pdf"));
    if (app.isEmpty()) {
        // TODO point the user to their distro packages?
        KMessageBox::error(widget(), i18n("The program \"ps2pdf\" was not found, so Charta cannot import PS files using it."), i18n("ps2pdf not found"));
        return false;
    }

    QMimeDatabase mimeDatabase;
    QString filter = i18n("PostScript files (%1)", mimeDatabase.mimeTypeForName(QStringLiteral("application/postscript")).globPatterns().join(QLatin1Char(' ')));

    QUrl url = QFileDialog::getOpenFileUrl(widget(), QString(), QUrl(), filter);
    if (url.isLocalFile()) {
        QTemporaryFile tf(QDir::tempPath() + QLatin1String("/okular_XXXXXX.pdf"));
        tf.setAutoRemove(false);
        if (!tf.open()) {
            return false;
        }
        m_temporaryLocalFile = tf.fileName();
        tf.close();

        setLocalFilePath(url.toLocalFile());
        const QStringList args {url.toLocalFile(), m_temporaryLocalFile};
        QProcess *p = new QProcess();
        m_pageView->displayMessage(i18n("Importing PS file as PDF (this may take a while)…"));
        connect(p, &QProcess::finished, this, &Part::psTransformEnded);
        p->start(app, args);
        return true;
    }

    m_temporaryLocalFile.clear();
    return false;
}

void Part::setFileToWatch(const QString &filePath)
{
    if (!m_watchedFilePath.isEmpty()) {
        unsetFileToWatch();
    }

    const QFileInfo fi(filePath);

    m_watchedFilePath = filePath;
    m_watcher->addFile(m_watchedFilePath);

    if (fi.isSymLink()) {
        m_watchedFileSymlinkTarget = fi.symLinkTarget();
        m_watcher->addFile(m_watchedFileSymlinkTarget);
    } else {
        m_watchedFileSymlinkTarget.clear();
    }
}

void Part::unsetFileToWatch()
{
    if (m_watchedFilePath.isEmpty()) {
        return;
    }

    m_watcher->removeFile(m_watchedFilePath);

    if (!m_watchedFileSymlinkTarget.isEmpty()) {
        m_watcher->removeFile(m_watchedFileSymlinkTarget);
    }

    m_watchedFilePath.clear();
    m_watchedFileSymlinkTarget.clear();
}

Document::OpenResult Part::doOpenFile(const QMimeType &mimeA, const QString &fileNameToOpenA, bool *isCompressedFile)
{
    QMimeDatabase db;
    Document::OpenResult openResult = Document::OpenError;
    bool uncompressOk = true;
    QMimeType mime = mimeA;
    QString fileNameToOpen = fileNameToOpenA;
    KCompressionDevice::CompressionType compressionType = compressionTypeFor(mime.name());
    if (compressionType != KCompressionDevice::None) {
        *isCompressedFile = true;
        uncompressOk = handleCompressed(fileNameToOpen, localFilePath(), compressionType);
        mime = db.mimeTypeForFile(fileNameToOpen);
    } else {
        *isCompressedFile = false;
    }

    if (m_swapInsteadOfOpening) {
        m_swapInsteadOfOpening = false;

        if (!uncompressOk) {
            return Document::OpenError;
        }

        if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
            isDocumentArchive = true;
            if (!m_document->swapBackingFileArchive(fileNameToOpen, url())) {
                return Document::OpenError;
            }
        } else {
            isDocumentArchive = false;
            if (!m_document->swapBackingFile(fileNameToOpen, url())) {
                return Document::OpenError;
            }
        }

        m_fileLastModified = QFileInfo(localFilePath()).lastModified();
        return Document::OpenSuccess;
    }

    isDocumentArchive = false;
    if (uncompressOk) {
        if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
            openResult = m_document->openDocumentArchive(fileNameToOpen, url());
            isDocumentArchive = true;
        } else {
            openResult = m_document->openDocument(fileNameToOpen, url(), mime);
        }
        m_documentOpenWithPassword = false;

        // if the file didn't open correctly it might be encrypted, so ask for a pass
#if HAVE_KWALLET
        QString walletName, walletFolder, walletKey;
        m_document->walletDataForFile(fileNameToOpen, &walletName, &walletFolder, &walletKey);
        bool triedWallet = false;
        KWallet::Wallet *wallet = nullptr;
        bool keep = true;
#endif
        bool firstInput = true;
        while (openResult == Document::OpenNeedsPassword) {
            QString password;

#if HAVE_KWALLET
            // 1.A. try to retrieve the first password from the kde wallet system
            if (!triedWallet && !walletKey.isNull()) {
                const WId parentwid = widget()->effectiveWinId();
                wallet = KWallet::Wallet::openWallet(walletName, parentwid);
                if (wallet) {
                    // use the KPdf folder (and create if missing)
                    if (!wallet->hasFolder(walletFolder)) {
                        wallet->createFolder(walletFolder);
                    }
                    wallet->setFolder(walletFolder);

                    // look for the pass in that folder
                    QString retrievedPass;
                    if (!wallet->readPassword(walletKey, retrievedPass)) {
                        password = retrievedPass;
                    }
                }
                triedWallet = true;
            }
#endif

            // 1.B. if not retrieved, ask the password using the kde password dialog
            if (password.isNull()) {
                QString prompt;
                if (firstInput) {
                    prompt = i18nc("%1 is filename of the file to open", "Please enter the password to read the document: %1", url().fileName());
                } else {
                    prompt = i18nc("%1 is filename of the file to open", "Incorrect password. Try again: %1", url().fileName());
                }
                firstInput = false;

                // if the user presses cancel, abort opening
#if HAVE_KWALLET
                const KPasswordDialog::KPasswordDialogFlags dlgFlags = wallet ? KPasswordDialog::ShowKeepPassword : KPasswordDialog::KPasswordDialogFlags();
#else
                const KPasswordDialog::KPasswordDialogFlags dlgFlags;
#endif
                KPasswordDialog dlg(widget(), dlgFlags);
                dlg.setWindowTitle(i18n("Document Password"));
                dlg.setPrompt(prompt);
                if (!dlg.exec()) {
                    break;
                }
                password = dlg.password();
#if HAVE_KWALLET
                if (wallet) {
                    keep = dlg.keepPassword();
                }
#endif
            }

            // 2. reopen the document using the password
            if (mime.inherits(QStringLiteral("application/vnd.kde.okular-archive"))) {
                openResult = m_document->openDocumentArchive(fileNameToOpen, url(), password);
                isDocumentArchive = true;
            } else {
                openResult = m_document->openDocument(fileNameToOpen, url(), mime, password);
            }

            if (openResult == Document::OpenSuccess) {
                m_documentOpenWithPassword = true;

#if HAVE_KWALLET
                // 3. if the password is correct and the user chose to remember it, store it to the wallet
                if (wallet && /*safety check*/ wallet->isOpen() && keep) {
                    wallet->writePassword(walletKey, password);
                }
#endif
            }
        }
    }

    if (openResult == Document::OpenSuccess) {
        m_fileLastModified = QFileInfo(localFilePath()).lastModified();
        m_warnedAboutModifyingUnsaveableDocument = false;
    }
    return openResult;
}

bool Part::openFile()
{
    QList<QMimeType> mimes;
    QString fileNameToOpen = localFilePath();
    const bool isstdin = url().isLocalFile() && url().fileName() == QLatin1String("-");
    const QFileInfo fileInfo(fileNameToOpen);
    if ((!isstdin) && (!fileInfo.exists())) {
        return false;
    }
    QMimeDatabase db;
    QMimeType pathMime = db.mimeTypeForFile(fileNameToOpen);
    if (!arguments().mimeType().isEmpty()) {
        QMimeType argMime = db.mimeTypeForName(arguments().mimeType());

        // Select the "childmost" mimetype, if none of them
        // inherits the other trust more what pathMime says
        // but still do a second try if that one fails
        if (argMime.inherits(pathMime.name())) {
            mimes << argMime;
        } else if (pathMime.inherits(argMime.name())) {
            mimes << pathMime;
        } else {
            mimes << pathMime << argMime;
        }

        // text is super annoying because it always succeeds when opening so try to make sure
        // that we don't set it as first mime unless we're really sure it is that.
        // If it could be something else based on the content we try that first but only if that content itself
        // is not text or if it's a supported text child like markdown
        if (mimes[0].inherits(QStringLiteral("text/plain"))) {
            const QMimeType contentMime = db.mimeTypeForFile(fileNameToOpen, QMimeDatabase::MatchContent);
            if (!contentMime.inherits(QStringLiteral("text/plain"))) {
                mimes.prepend(contentMime);
            } else if (contentMime.name() != QLatin1String("text/plain")) {
                const QStringList supportedMimes = m_document->supportedMimeTypes();
                if (supportedMimes.contains(contentMime.name())) {
                    mimes.prepend(contentMime);
                }
            }
        }
    } else {
        mimes << pathMime;
    }

    QMimeType mime;
    Document::OpenResult openResult = Document::OpenError;
    bool isCompressedFile = false;
    while (!mimes.isEmpty() && openResult == Document::OpenError) {
        mime = mimes.takeFirst();
        openResult = doOpenFile(mime, fileNameToOpen, &isCompressedFile);
    }

    bool canSearch = m_document->supportsSearching();
    Q_EMIT mimeTypeChanged(mime);

    // update one-time actions
    const bool ok = openResult == Document::OpenSuccess;
    Q_EMIT enableCloseAction(ok);
    m_find->setEnabled(ok && canSearch);
    m_findNext->setEnabled(ok && canSearch);
    m_findPrev->setEnabled(ok && canSearch);
    if (m_save) {
        m_save->setEnabled(ok && !(isstdin || mime.inherits(QStringLiteral("inode/directory"))));
    }
    if (m_saveAs) {
        m_saveAs->setEnabled(ok && !(isstdin || mime.inherits(QStringLiteral("inode/directory"))));
    }
    Q_EMIT enablePrintAction(ok && m_document->printingSupport() != Okular::Document::NoPrinting);
    m_printPreview->setEnabled(ok && m_document->printingSupport() != Okular::Document::NoPrinting);
    m_showProperties->setEnabled(ok);
    if (m_openContainingFolder) {
        m_openContainingFolder->setEnabled(ok);
    }
    bool hasEmbeddedFiles = ok && m_document->embeddedFiles() && m_document->embeddedFiles()->count() > 0;
    if (m_showEmbeddedFiles) {
        m_showEmbeddedFiles->setEnabled(hasEmbeddedFiles);
    }
    m_topMessage->setVisible(hasEmbeddedFiles && Okular::Settings::showEmbeddedContentMessages());
    m_migrationMessage->setVisible(m_document->isDocdataMigrationNeeded());

    // Warn the user that XFA forms are not supported yet (NOTE: poppler generator only)
    if (ok && Okular::Settings::showEmbeddedContentMessages() && m_document->metaData(QStringLiteral("HasUnsupportedXfaForm")).toBool() == true) {
        m_formsMessage->setText(i18n("This document has XFA forms, which are currently <b>unsupported</b>."));
        m_formsMessage->setIcon(QIcon::fromTheme(QStringLiteral("dialog-warning")));
        m_formsMessage->setMessageType(KMessageWidget::Warning);
        m_formsMessage->setVisible(true);
    }
    // m_pageView->toggleFormsAction() may be null on dummy mode
    else if (ok && Okular::Settings::showEmbeddedContentMessages() && m_pageView->toggleFormsAction() && m_pageView->toggleFormsAction()->isEnabled()) {
        m_formsMessage->setText(i18n("This document has forms. Click on the button to interact with them, or use View -> Show Forms."));
        m_formsMessage->setMessageType(KMessageWidget::Information);
        m_formsMessage->setVisible(true);
    } else {
        m_formsMessage->setVisible(false);
    }

    if (ok) {
        auto refreshMessage = [this]() {
            KMessageWidget::MessageType messageType;
            QString message;

            std::tie(messageType, message) = SignatureGuiUtils::documentSignatureMessageWidgetText(m_document);

            if (!message.isEmpty()) {
                if (m_embedMode == PrintPreviewMode) {
                    if (Okular::Settings::showEmbeddedContentMessages()) {
                        m_signatureMessage->setText(i18n("All editing and interactive features for this document are disabled. Please save a copy and reopen to edit this document."));
                        m_signatureMessage->setVisible(true);
                    }
                } else {
                    if (Okular::Settings::showEmbeddedContentMessages() || messageType > KMessageWidget::Information) {
                        m_signatureMessage->setMessageType(messageType);
                        m_signatureMessage->setText(message);
                        m_signatureMessage->setVisible(true);
                    }
                }
            }
        };
        refreshMessage();
        for (uint i = 0; i < m_document->pages(); i++) {
            const QList<Okular::FormField *> formFields = m_document->page(i)->formFields();
            for (Okular::FormField *f : formFields) {
                if (f->type() == Okular::FormField::FormSignature) {
                    static_cast<Okular::FormFieldSignature *>(f)->subscribeUpdates(refreshMessage);
                }
            }
        }

        m_printMightDifferMessage->setVisible(false);

        QList<Document::DocumentAdditionalActionType> actionTypes = m_document->documentAdditionalActionTypes();
        if (actionTypes.contains(Document::PrintDocumentStart) || actionTypes.contains(Document::PrintDocumentFinish)) {
            m_printMightDifferMessage->setVisible(true);
        }

        for (uint i = 0; (i < m_document->pages()) && m_printMightDifferMessage->isHidden(); i++) {
            const auto pageAnnots = m_document->page(i)->annotations();
            for (auto *annot : pageAnnots) {
                if (annot->flags() & Okular::Annotation::DenyPrint && !(annot->flags() & Okular::Annotation::Hidden)) {
                    m_printMightDifferMessage->setVisible(true);
                    break;
                }
                if (!(annot->flags() & Okular::Annotation::DenyPrint) && (annot->flags() & Okular::Annotation::Hidden)) {
                    m_printMightDifferMessage->setVisible(true);
                    break;
                }
            }
        }
    }

    if (m_showPresentation) {
        m_showPresentation->setEnabled(ok);
    }
    if (ok) {
        if (m_exportAs) {
            m_exportFormats = m_document->exportFormats();
            QList<Okular::ExportFormat>::ConstIterator it = m_exportFormats.constBegin();
            QList<Okular::ExportFormat>::ConstIterator itEnd = m_exportFormats.constEnd();
            QMenu *menu = m_exportAs->menu();
            for (; it != itEnd; ++it) {
                menu->addAction(actionForExportFormat(*it));
            }
        }
#if HAVE_PURPOSE
        if (m_share) {
            m_shareMenu->model()->setInputData(QJsonObject {{QStringLiteral("mimeType"), mime.name()}, {QStringLiteral("urls"), QJsonArray {url().toString()}}});
            m_shareMenu->model()->setPluginType(QStringLiteral("Export"));
            m_shareMenu->reload();
        }
#endif
        if (isCompressedFile) {
            m_realUrl = url();
        }
#ifdef OKULAR_KEEP_FILE_OPEN
        if (keepFileOpen())
            m_keeper->open(fileNameToOpen);
#endif

        // Tries to find the text passed from terminal after the file is open
        if (!m_textToFindOnOpen.isEmpty()) {
            m_findBar->startSearch(m_textToFindOnOpen);
            m_textToFindOnOpen = QString();
        }
    }
    if (m_exportAsText) {
        m_exportAsText->setEnabled(ok && m_document->canExportToText());
    }
    if (m_exportAs) {
        m_exportAs->setEnabled(ok);
    }
#if HAVE_PURPOSE
    if (m_share) {
        m_share->setEnabled(ok);
    }
#endif

    // update viewing actions
    updateViewActions();

    m_fileWasRemoved = false;

    if (!ok) {
        // if can't open document, update windows so they display blank contents
        m_pageView->viewport()->update();
        m_thumbnailList->update();
        setUrl(QUrl());
        return false;
    }

    // set the file to the fileWatcher
    if (url().isLocalFile()) {
        setFileToWatch(localFilePath());
    }

    // if the 'OpenTOC' flag is set, open the TOC
    if (m_document->metaData(QStringLiteral("OpenTOC")).toBool() && m_tocEnabled && m_sidebar->currentItem() != m_toc) {
        m_sidebar->setCurrentItem(m_toc);
    }
    // if the 'StartFullScreen' flag is set and we're not in viewer widget mode, or the command line flag was
    // specified, start presentation
    const bool presentationBecauseOfDocumentMetadata = (m_embedMode != ViewerWidgetMode) && m_document->metaData(QStringLiteral("StartFullScreen")).toBool();
    if ((presentationBecauseOfDocumentMetadata || m_cliPresentation) && !m_isReloading) {
        bool goAheadWithPresentationMode = true;
        if (!m_cliPresentation) {
            const QString text = i18n(
                "This document wants to be shown full screen.\n"
                "Leave normal mode and enter presentation mode?");
            const QString caption = i18n("Request to Change Viewing Mode");
            const KGuiItem yesItem = KGuiItem(i18n("Enter Presentation Mode"), QStringLiteral("dialog-ok"));
            const KGuiItem noItem = KGuiItem(i18n("Deny Request"), QStringLiteral("dialog-cancel"));
            const int result = KMessageBox::questionTwoActions(widget(), text, caption, yesItem, noItem);
            if (result == KMessageBox::SecondaryAction) {
                goAheadWithPresentationMode = false;
            }
        }
        m_cliPresentation = false;
        if (goAheadWithPresentationMode) {
            QMetaObject::invokeMethod(this, "slotShowPresentation", Qt::QueuedConnection);
        }
    }
    m_generatorGuiClient = factory() ? m_document->guiClient() : nullptr;
    if (m_generatorGuiClient) {
        factory()->addClient(m_generatorGuiClient);
    }
    if (m_cliPrint) {
        m_cliPrint = false;
        slotPrint();
    } else if (m_cliPrintAndExit) {
        slotPrint();
    }
    return true;
}

bool Part::openUrl(const QUrl &url)
{
    return openUrl(url, false /* swapInsteadOfOpening */);
}

bool Part::openUrl(const QUrl &_url, bool swapInsteadOfOpening)
{
    /* Store swapInsteadOfOpening, so that closeUrl and openFile will be able
     * to read it */
    m_swapInsteadOfOpening = swapInsteadOfOpening;

    // Leaving the Document Builder before a document is opened keeps the builder page from being
    // shown over unrelated content (closeUrl() below resets it).
    setDocumentBuilderVisible(false);

    // The subsequent call to closeUrl clears the arguments.
    // We want to save them and restore them later.
    const KParts::OpenUrlArguments args = arguments();

    // Close current document if any
    if (!closeUrl()) {
        // The document that is open refused to close (the user declined to save its changes), so
        // nothing is opened: the freshly written file would never have an owner, remove it right away.
        const QString orphan = m_pendingUntitledPath;
        m_pendingUntitledPath.clear();
        removeUntitledTempFile(orphan);
        return false;
    }

    setArguments(args);

    QUrl url(_url);
    if (url.hasFragment()) {
        m_urlWithFragment = _url;
        const QString dest = url.fragment(QUrl::FullyDecoded);
        bool ok = true;
        int page = dest.toInt(&ok);

        if (!ok) {
            const QList<QStringView> parameters = QStringView(dest).split(QLatin1Char('&'));
            for (const QStringView parameter : parameters) {
                if (parameter.startsWith(QLatin1String("page="), Qt::CaseInsensitive)) {
                    page = QStringView(dest).mid(5).toInt(&ok);
                }
            }
        }

        if (ok) {
            Okular::DocumentViewport vp(page - 1);
            vp.rePos.enabled = true;
            vp.rePos.normalizedX = 0;
            vp.rePos.normalizedY = 0;
            vp.rePos.pos = Okular::DocumentViewport::TopLeft;
            m_document->setNextDocumentViewport(vp);
        } else {
            m_document->setNextDocumentDestination(dest);
        }
        url.setFragment(QString());
    } else {
        m_urlWithFragment.clear();
    }

    // this calls in sequence the 'closeUrl' and 'openFile' methods
    bool openOk = KParts::ReadWritePart::openUrl(url);

    // A brand-new document is adopted even when the open failed: whoever asked for it (the shell)
    // closes the tab on failure, and that closeUrl() has to be able to remove the temporary file
    if (!m_pendingUntitledPath.isEmpty()) {
        m_untitledTempPath = m_pendingUntitledPath;
        m_untitledTempDir = QFileInfo(m_untitledTempPath).absolutePath();
        m_untitledDocument = true;
        m_pendingUntitledPath.clear();
    }

    if (openOk) {
        m_viewportDirty.pageNumber = -1;

        setWindowTitleFromDocument();
    } else {
        if (m_urlWithFragment.isValid() && m_urlWithFragment.isLocalFile()) {
            openOk = tryOpeningUrlWithFragmentAsName();
        } else {
            resetStartArguments();
            /* TRANSLATORS: Adding the reason (%2) why the opening failed (if any). */
            QString errorMessageString = i18n("Could not open %1. %2", url.toDisplayString(), QStringLiteral("\n%1").arg(m_document->openError()));
            KMessageBox::error(widget(), errorMessageString);
        }
    }

    return openOk;
}

bool Part::tryOpeningUrlWithFragmentAsName()
{
    QUrl url = m_urlWithFragment;
    url.setPath(url.path() + QLatin1Char('#') + url.fragment());
    url.setFragment(QString());
    return openUrl(url);
}

bool Part::queryClose()
{
    if (!isReadWrite() || !isModified()) {
        return true;
    }

    // TODO When we get different saving backends we need to query the backend
    // as to if it can save changes even if the open file has been modified,
    // since we only have poppler as saving backend for now we're skipping that check
    if (m_fileLastModified != QFileInfo(localFilePath()).lastModified()) {
        int res;
        if (m_isReloading) {
            res = KMessageBox::warningContinueCancel(widget(),
                                                     xi18nc("@info",
                                                            "The file <filename>%1</filename> has unsaved changes but has been modified by another program. Reloading it "
                                                            "will replace the unsaved changes with the changes made in the other "
                                                            "program.<nl/><nl/>Do you want to continue reloading the file?",
                                                            url().fileName()),
                                                     i18n("File Changed"),
                                                     KGuiItem(i18n("Continue Reloading")), // <- KMessageBox::Continue
                                                     KGuiItem(i18n("Abort Reloading")));
        } else {
            res = KMessageBox::warningContinueCancel(widget(),
                                                     xi18nc("@info",
                                                            "The file <filename>%1</filename> has unsaved changes but has been modified by another program. Closing it "
                                                            "will replace the unsaved changes with the changes made in the other "
                                                            "program.<nl/><nl/>Do you want to continue closing the file?",
                                                            url().fileName()),
                                                     i18n("File Changed"),
                                                     KGuiItem(i18n("Continue Closing")), // <- KMessageBox::Continue
                                                     KGuiItem(i18n("Abort Closing")));
        }
        return res == KMessageBox::Continue;
    }

    // Not all things are saveable (e.g. files opened from stdin, folders)
    if (m_save->isEnabled()) {
        const int res = KMessageBox::warningTwoActionsCancel(widget(), i18n("Do you want to save your changes to \"%1\" or discard them?", url().fileName()), i18n("Close Document"), KStandardGuiItem::save(), KStandardGuiItem::discard());

        switch (res) {
        case KMessageBox::PrimaryAction: // Save
            saveFile();
            return !isModified();          // Only allow closing if file was really saved
        case KMessageBox::SecondaryAction: // Discard
            return true;
        default: // Cancel
            return false;
        }
    } else {
        return true;
    }
}

bool Part::closeUrl(bool promptToSave)
{
    if (promptToSave && !queryClose()) {
        return false;
    }

    if (m_swapInsteadOfOpening) {
        // If we're swapping the backing file, we don't want to close the
        // current one when openUrl() calls us internally
        return true; // pretend it worked
    }

    // The builder belongs to the document that is going away: leave its page and drop its contents,
    // so the next document starts from a fresh (and freshly seeded) builder.
    setDocumentBuilderVisible(false);
    if (m_documentBuilder) {
        m_documentBuilder->reset();
    }

    m_document->setHistoryClean(true);

    if (!m_temporaryLocalFile.isNull() && m_temporaryLocalFile != localFilePath()) {
        QFile::remove(m_temporaryLocalFile);
        m_temporaryLocalFile.clear();
    }

    // A brand-new document keeps its content in a temporary file until it is saved somewhere: once
    // this part stops showing it (tab closed, document replaced, open failed) nobody owns it anymore
    cleanupUntitledTempFile();

    slotHidePresentation();
    Q_EMIT enableCloseAction(false);
    m_find->setEnabled(false);
    m_findNext->setEnabled(false);
    m_findPrev->setEnabled(false);
    if (m_save) {
        m_save->setEnabled(false);
    }
    if (m_saveAs) {
        m_saveAs->setEnabled(false);
    }
    m_printPreview->setEnabled(false);
    m_showProperties->setEnabled(false);
    if (m_showEmbeddedFiles) {
        m_showEmbeddedFiles->setEnabled(false);
    }
    if (m_exportAs) {
        m_exportAs->setEnabled(false);
    }
    if (m_exportAsText) {
        m_exportAsText->setEnabled(false);
    }
    m_exportFormats.clear();
    if (m_exportAs) {
        QMenu *menu = m_exportAs->menu();
        QList<QAction *> acts = menu->actions();
        int num = acts.count();
        for (int i = 1; i < num; ++i) {
            menu->removeAction(acts.at(i));
            delete acts.at(i);
        }
    }
#if HAVE_PURPOSE
    if (m_share) {
        m_share->setEnabled(false);
        m_shareMenu->clear();
    }
#endif
    if (m_showPresentation) {
        m_showPresentation->setEnabled(false);
    }
    Q_EMIT setWindowCaption(QLatin1String(""));
    Q_EMIT enablePrintAction(false);
    m_realUrl = QUrl();
    if (url().isLocalFile()) {
        unsetFileToWatch();
    }
    m_fileWasRemoved = false;
    if (m_generatorGuiClient) {
        factory()->removeClient(m_generatorGuiClient);
    }
    m_generatorGuiClient = nullptr;
    m_document->closeDocument();
    m_fileLastModified = QDateTime();
    updateViewActions();
    delete m_tempfile;
    m_tempfile = nullptr;
    if (widget()) {
        m_searchWidget->clearText();
        m_migrationMessage->setVisible(false);
        m_topMessage->setVisible(false);
        m_formsMessage->setVisible(false);
        m_signatureMessage->setVisible(false);
    }
#ifdef OKULAR_KEEP_FILE_OPEN
    m_keeper->close();
#endif
    bool r = KParts::ReadWritePart::closeUrl();
    setUrl(QUrl());

    return r;
}

bool Part::closeUrl()
{
    return closeUrl(true);
}

void Part::guiActivateEvent(KParts::GUIActivateEvent *event)
{
    updateViewActions();

    KParts::ReadWritePart::guiActivateEvent(event);

    setWindowTitleFromDocument();

    if (event->activated()) {
        m_pageView->setupActionsPostGUIActivated();
        rebuildBookmarkMenu();
    }
}

void Part::close()
{
    if (m_embedMode == NativeShellMode) {
        closeUrl();
    } else {
        KMessageBox::information(widget(), i18n("This link points to a close document action that does not work when using the embedded viewer."), QString(), QStringLiteral("warnNoCloseIfNotInOkular"));
    }
}

void Part::cannotQuit()
{
    KMessageBox::information(widget(), i18n("This link points to a quit application action that does not work when using the embedded viewer."), QString(), QStringLiteral("warnNoQuitIfNotInOkular"));
}

void Part::slotShowBottomBar()
{
    const bool showBottom = m_showBottomBar->isChecked();
    Okular::Settings::setShowBottomBar(showBottom);
    Okular::Settings::self()->save();
    // show/hide bottom bar
    m_bottomBar->setVisible(showBottom);
}

void Part::slotFileDirty(const QString &path)
{
    // The beauty of this is that each start cancels the previous one.
    // This means that timeout() is only fired when there have
    // no changes to the file for the last 750 millisecs.
    // This ensures that we don't update on every other byte that gets
    // written to the file.
    if (path == localFilePath()) {
        // Only start watching the file in case if it wasn't removed
        if (QFile::exists(localFilePath())) {
            m_dirtyHandler->start(750);
        } else {
            m_fileWasRemoved = true;
        }
    } else {
        const QFileInfo fi(localFilePath());
        if (fi.absolutePath() == path) {
            // Our parent has been dirtified
            if (!QFile::exists(localFilePath())) {
                m_fileWasRemoved = true;
            } else if (m_fileWasRemoved && QFile::exists(localFilePath())) {
                // we need to watch the new file
                unsetFileToWatch();
                setFileToWatch(localFilePath());
                m_dirtyHandler->start(750);
            }
        } else if (fi.isSymLink() && fi.symLinkTarget() == path) {
            if (QFile::exists(fi.symLinkTarget())) {
                m_dirtyHandler->start(750);
            } else {
                m_fileWasRemoved = true;
            }
        }
    }
}

// Attempt to reload the document, one or more times, optionally from a different URL
bool Part::slotAttemptReload(bool oneShot, const QUrl &newUrl, bool promptToSave)
{
    // Skip reload when another reload is already in progress
    if (m_isReloading) {
        return false;
    }
    QScopedValueRollback<bool> rollback(m_isReloading, true);

    bool tocReloadPrepared = false;

    // do the following the first time the file is reloaded
    if (m_viewportDirty.pageNumber == -1) {
        // store the url of the current document
        m_oldUrl = newUrl.isEmpty() ? url() : newUrl;

        // store the current viewport
        m_viewportDirty = m_document->viewport();

        // store the current toolbox pane
        m_dirtyToolboxItem = m_sidebar->currentItem();
        m_wasSidebarVisible = m_sidebar->isSidebarVisible();

        // store if presentation view was open
        m_wasPresentationOpen = (m_presentationWidget != nullptr);

        // preserves the toc state after reload
        m_toc->prepareForReload();
        tocReloadPrepared = true;

        // store the page rotation
        m_dirtyPageRotation = m_document->rotation();

        // inform the user about the operation in progress
        // TODO: Remove this line and integrate reload info in queryClose
        m_pageView->displayMessage(i18n("Reloading the document…"));
    }

    // close and (try to) reopen the document
    if (!closeUrl(promptToSave)) {
        m_viewportDirty.pageNumber = -1;

        if (tocReloadPrepared) {
            m_toc->rollbackReload();
        }
        return false;
    }

    if (tocReloadPrepared) {
        m_toc->finishReload();
    }

#if HAVE_NEW_SIGNATURE_API
    m_signatureInProgressMessage->setVisible(false);
#endif

    // inform the user about the operation in progress
    m_pageView->displayMessage(i18n("Reloading the document…"));

    bool reloadSucceeded = false;

    if (KParts::ReadWritePart::openUrl(m_oldUrl)) {
        // on successful opening, restore the previous viewport
        if (m_viewportDirty.pageNumber >= (int)m_document->pages()) {
            m_viewportDirty.pageNumber = (int)m_document->pages() - 1;
        }
        m_document->setViewport(m_viewportDirty);
        m_oldUrl = QUrl();
        m_viewportDirty.pageNumber = -1;
        m_document->setRotation(m_dirtyPageRotation);
        if (m_sidebar->currentItem() != m_dirtyToolboxItem) {
            m_sidebar->setCurrentItem(m_dirtyToolboxItem);
        }
        if (m_sidebar->isSidebarVisible() != m_wasSidebarVisible) {
            m_sidebar->setSidebarVisibility(m_wasSidebarVisible);
        }
        if (m_wasPresentationOpen) {
            slotShowPresentation();
        }
        Q_EMIT enablePrintAction(true && m_document->printingSupport() != Okular::Document::NoPrinting);

        reloadSucceeded = true;
    } else if (!oneShot) {
        // start watching the file again (since we dropped it on close)
        setFileToWatch(localFilePath());
        m_dirtyHandler->start(750);
    }

    return reloadSucceeded;
}

void Part::updateViewActions()
{
    bool opened = m_document->pages() > 0;
    if (opened) {
        m_gotoPage->setEnabled(m_document->pages() > 1);

        // Check if you are at the beginning or not
        if (m_document->currentPage() != 0) {
            m_beginningOfDocument->setEnabled(true);
            m_prevPage->setEnabled(true);
        } else {
            if (m_pageView->verticalScrollBar()->value() != 0) {
                // The page isn't at the very beginning
                m_beginningOfDocument->setEnabled(true);
            } else {
                // The page is at the very beginning of the document
                m_beginningOfDocument->setEnabled(false);
            }
            // The document is at the first page, you can go to a page before
            m_prevPage->setEnabled(false);
        }

        if (m_document->pages() == m_document->currentPage() + 1) {
            // If you are at the end, disable go to next page
            m_nextPage->setEnabled(false);
            if (m_pageView->verticalScrollBar()->value() == m_pageView->verticalScrollBar()->maximum()) {
                // If you are the end of the page of the last document, you can't go to the last page
                m_endOfDocument->setEnabled(false);
            } else {
                // Otherwise you can move to the endif
                m_endOfDocument->setEnabled(true);
            }
        } else {
            // If you are not at the end, enable go to next page
            m_nextPage->setEnabled(true);
            m_endOfDocument->setEnabled(true);
        }

        if (m_historyBack) {
            m_historyBack->setEnabled(!m_document->historyAtBegin());
        }
        if (m_historyNext) {
            m_historyNext->setEnabled(!m_document->historyAtEnd());
        }
        m_reload->setEnabled(true);
        if (m_copy) {
            m_copy->setEnabled(true);
        }
        if (m_pasteAnnotation) {
            m_pasteAnnotation->setEnabled(true);
        }
        if (m_copyWithoutLineBreaks) {
            m_copyWithoutLineBreaks->setEnabled(true);
        }
        if (m_selectAll) {
            m_selectAll->setEnabled(true);
        }
        if (m_selectCurrentPage) {
            m_selectCurrentPage->setEnabled(true);
        }
    } else {
        m_gotoPage->setEnabled(false);
        m_beginningOfDocument->setEnabled(false);
        m_endOfDocument->setEnabled(false);
        m_prevPage->setEnabled(false);
        m_nextPage->setEnabled(false);
        if (m_historyBack) {
            m_historyBack->setEnabled(false);
        }
        if (m_historyNext) {
            m_historyNext->setEnabled(false);
        }
        m_reload->setEnabled(false);
        if (m_copy) {
            m_copy->setEnabled(false);
        }
        if (m_pasteAnnotation) {
            m_pasteAnnotation->setEnabled(false);
        }
        if (m_copyWithoutLineBreaks) {
            m_copyWithoutLineBreaks->setEnabled(false);
        }
        if (m_selectAll) {
            m_selectAll->setEnabled(false);
        }
        if (m_selectCurrentPage) {
            m_selectCurrentPage->setEnabled(false);
        }
    }

    if (factory()) {
        QWidget *menu = factory()->container(QStringLiteral("menu_okular_part_viewer"), this);
        if (menu) {
            menu->setEnabled(opened);
        }

        menu = factory()->container(QStringLiteral("view_orientation"), this);
        if (menu) {
            menu->setEnabled(opened);
        }
    }
    Q_EMIT viewerMenuStateChange(opened);

    updateBookmarksActions();
}

void Part::updateBookmarksActions()
{
    bool opened = m_document->pages() > 0;
    if (opened) {
        m_addBookmark->setEnabled(true);
        if (m_document->bookmarkManager()->isBookmarked(m_document->viewport())) {
            m_addBookmark->setText(i18n("Remove Bookmark"));
            m_addBookmark->setIcon(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))));
            m_renameBookmark->setEnabled(true);
        } else {
            m_addBookmark->setText(m_addBookmarkText);
            m_addBookmark->setIcon(m_addBookmarkIcon);
            m_renameBookmark->setEnabled(false);
        }
    } else {
        m_addBookmark->setEnabled(false);
        m_addBookmark->setText(m_addBookmarkText);
        m_addBookmark->setIcon(m_addBookmarkIcon);
        m_renameBookmark->setEnabled(false);
    }
}

void Part::enableTOC(bool enable)
{
    if (!enable) {
        m_tocEnabled = false;
        return;
    }

    m_sidebar->addItem(m_toc, QIcon::fromTheme(QApplication::isLeftToRight() ? QStringLiteral("format-justify-left") : QStringLiteral("format-justify-right")), i18n("Contents"));
    m_tocEnabled = true;

    // If present, show the TOC when a document is opened
    if (m_sidebar->currentItem() != m_toc) {
        m_sidebar->setCurrentItem(m_toc);
    }
}

void Part::slotRebuildBookmarkMenu()
{
    rebuildBookmarkMenu();
}

void Part::enableSignaturesAction(bool hasSignatures)
{
    if (!m_showSignaturePanel) {
        return;
    }

    // The action is only useful for documents that actually carry signatures.
    m_showSignaturePanel->setEnabled(hasSignatures);
}

void Part::showSignaturesDialog()
{
    if (!m_signatureDialog) {
        return;
    }

    m_signatureDialog->show();
    m_signatureDialog->raise();
    m_signatureDialog->activateWindow();
}

void Part::slotShowFindBar()
{
    m_findBar->show();
    m_findBar->focusAndSetCursor();
    m_closeFindBar->setEnabled(true);
}

void Part::slotHideFindBar()
{
    if (m_findBar->maybeHide()) {
        m_pageView->setFocus();
        m_closeFindBar->setEnabled(false);
    }
}

// BEGIN go to page dialog
class GotoPageDialog : public QDialog
{
    Q_OBJECT

public:
    GotoPageDialog(QWidget *p, int current, int max)
        : QDialog(p)
    {
        setWindowTitle(i18n("Go to Page"));
        buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
        connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
        connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

        QVBoxLayout *topLayout = new QVBoxLayout(this);
        topLayout->setContentsMargins(6, 6, 6, 6);
        QHBoxLayout *midLayout = new QHBoxLayout();
        spinbox = new QSpinBox(this);
        spinbox->setRange(1, max);
        spinbox->setValue(current);
        spinbox->setFocus();

        slider = new QSlider(Qt::Horizontal, this);
        slider->setRange(1, max);
        slider->setValue(current);
        slider->setSingleStep(1);
        slider->setTickPosition(QSlider::TicksBelow);
        slider->setTickInterval(max / 10);

        connect(slider, &QSlider::valueChanged, spinbox, &QSpinBox::setValue);
        connect(spinbox, &QSpinBox::valueChanged, slider, &QSlider::setValue);

        QLabel *label = new QLabel(i18n("&Page:"), this);
        label->setBuddy(spinbox);
        topLayout->addWidget(label);
        topLayout->addLayout(midLayout);
        midLayout->addWidget(slider);
        midLayout->addWidget(spinbox);

        // A little bit extra space
        topLayout->addStretch(10);
        topLayout->addWidget(buttonBox);
        spinbox->setFocus();
    }

    int getPage() const
    {
        return spinbox->value();
    }

protected:
    QSpinBox *spinbox;
    QSlider *slider;
    QDialogButtonBox *buttonBox;
};
// END go to page dialog

void Part::slotGoToPage()
{
    GotoPageDialog pageDialog(m_pageView, m_document->currentPage() + 1, m_document->pages());
    if (pageDialog.exec() == QDialog::Accepted) {
        m_document->setViewportPage(pageDialog.getPage() - 1, nullptr, true);
    }
}

void Part::slotPreviousPage()
{
    if (m_document->isOpened() && !(m_document->currentPage() < 1)) {
        m_document->setViewportPage(m_document->currentPage() - 1, nullptr, true);
    }
}

void Part::slotNextPage()
{
    if (m_document->isOpened() && m_document->currentPage() < (m_document->pages() - 1)) {
        m_document->setViewportPage(m_document->currentPage() + 1, nullptr, true);
    }
}

void Part::slotGotoFirst()
{
    if (m_document->isOpened()) {
        m_document->setViewportPage(0, nullptr, true);
        m_beginningOfDocument->setEnabled(false);
    }
}

void Part::slotGotoLast()
{
    if (m_document->isOpened()) {
        DocumentViewport endPage(m_document->pages() - 1);
        endPage.rePos.enabled = true;
        endPage.rePos.normalizedX = 0;
        endPage.rePos.normalizedY = 1;
        endPage.rePos.pos = Okular::DocumentViewport::TopLeft;
        m_document->setViewport(endPage, nullptr, true);
        m_endOfDocument->setEnabled(false);
    }
}

void Part::slotHistoryBack()
{
    m_document->setPrevViewport();
}

void Part::slotHistoryNext()
{
    m_document->setNextViewport();
}

void Part::slotAddBookmark()
{
    DocumentViewport vp = m_document->viewport();
    if (m_document->bookmarkManager()->isBookmarked(vp)) {
        m_document->bookmarkManager()->removeBookmark(vp);
    } else {
        m_document->bookmarkManager()->addBookmark(vp);
    }
}

void Part::slotRenameBookmark(const DocumentViewport &viewport)
{
    Q_ASSERT(m_document->bookmarkManager()->isBookmarked(viewport));
    if (m_document->bookmarkManager()->isBookmarked(viewport)) {
        KBookmark bookmark = m_document->bookmarkManager()->bookmark(viewport);
        const QString newName = QInputDialog::getText(widget(), i18n("Rename Bookmark"), i18n("Enter the new name of the bookmark:"), QLineEdit::Normal, bookmark.fullText());
        if (!newName.isEmpty()) {
            m_document->bookmarkManager()->renameBookmark(&bookmark, newName);
        }
    }
}

void Part::slotRenameBookmarkFromMenu()
{
    QAction *action = dynamic_cast<QAction *>(sender());
    Q_ASSERT(action);
    if (action) {
        DocumentViewport vp(action->data().toString());
        slotRenameBookmark(vp);
    }
}

void Part::slotRemoveBookmarkFromMenu()
{
    QAction *action = dynamic_cast<QAction *>(sender());
    Q_ASSERT(action);
    if (action) {
        DocumentViewport vp(action->data().toString());
        slotRemoveBookmark(vp);
    }
}

void Part::slotRemoveBookmark(const DocumentViewport &viewport)
{
    Q_ASSERT(m_document->bookmarkManager()->isBookmarked(viewport));
    if (m_document->bookmarkManager()->isBookmarked(viewport)) {
        m_document->bookmarkManager()->removeBookmark(viewport);
    }
}

void Part::slotRenameCurrentViewportBookmark()
{
    slotRenameBookmark(m_document->viewport());
}

bool Part::aboutToShowContextMenu(QMenu * /*menu*/, QAction *action, QMenu *contextMenu)
{
    KBookmarkAction *ba = dynamic_cast<KBookmarkAction *>(action);
    if (ba != nullptr) {
        QAction *separatorAction = contextMenu->addSeparator();
        separatorAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
        QAction *renameAction = contextMenu->addAction(QIcon::fromTheme(QStringLiteral("edit-rename")), i18n("Rename this Bookmark"), this, &Part::slotRenameBookmarkFromMenu);
        renameAction->setData(ba->property("htmlRef").toString());
        renameAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
        QAction *deleteAction = contextMenu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))), i18n("Remove this Bookmark"), this, &Part::slotRemoveBookmarkFromMenu);
        deleteAction->setData(ba->property("htmlRef").toString());
        deleteAction->setObjectName(QStringLiteral("OkularPrivateRenameBookmarkActions"));
    }
    return ba;
}

void Part::slotPreviousBookmark()
{
    const KBookmark bookmark = m_document->bookmarkManager()->previousBookmark(m_document->viewport());

    if (!bookmark.isNull()) {
        DocumentViewport vp(bookmark.url().fragment(QUrl::FullyDecoded));
        m_document->setViewport(vp, nullptr, true);
    }
}

void Part::slotNextBookmark()
{
    const KBookmark bookmark = m_document->bookmarkManager()->nextBookmark(m_document->viewport());

    if (!bookmark.isNull()) {
        DocumentViewport vp(bookmark.url().fragment(QUrl::FullyDecoded));
        m_document->setViewport(vp, nullptr, true);
    }
}

void Part::slotFind()
{
    // when in presentation mode, there's already a search bar, taking care of
    // the 'find' requests
    if (m_presentationWidget != nullptr) {
        m_presentationWidget->slotFind();
    } else {
        slotShowFindBar();
    }
}

void Part::slotFindNext()
{
    if (m_findBar->isHidden()) {
        slotShowFindBar();
    } else {
        m_findBar->findNext();
    }
}

void Part::slotFindPrev()
{
    if (m_findBar->isHidden()) {
        slotShowFindBar();
    } else {
        m_findBar->findPrev();
    }
}

bool Part::saveFile()
{
    // A document that was just created has no location yet: saving always asks for one first.
    // The autosave timer goes through this same function, so it refuses to run for untitled
    // documents (see canAutoSaveNow()) instead of opening the Save As dialog on its own.
    // This has to come before the isModified() check: a brand-new document is not modified, so
    // otherwise Ctrl+S would look like a no-op.
    if (m_untitledDocument) {
        return slotSaveFileAs(false);
    }

    if (!isModified()) {
        return true;
    } else {
        return saveAs(url());
    }
}

bool Part::slotSaveFileAs(bool showOkularArchiveAsDefaultFormat)
{
    if (m_embedMode == PrintPreviewMode) {
        return false;
    }

    // Determine the document's mimetype
    QMimeDatabase db;
    QMimeType originalMimeType;
    const QString typeName = m_document->documentInfo().get(DocumentInfo::MimeType);
    if (!typeName.isEmpty()) {
        originalMimeType = db.mimeTypeForName(typeName);
    }

    // What data would we lose if we saved natively?
    bool wontSaveForms, wontSaveAnnotations;
    checkNativeSaveDataLoss(&wontSaveForms, &wontSaveAnnotations);

    const QMimeType okularArchiveMimeType = db.mimeTypeForName(QStringLiteral("application/vnd.kde.okular-archive"));

    // Prepare "Save As" dialog
    const QString originalMimeTypeFilter = i18nc("File type name and pattern", "%1 (%2)", originalMimeType.comment(), originalMimeType.globPatterns().join(QLatin1Char(' ')));
    const QString okularArchiveMimeTypeFilter = i18nc("File type name and pattern", "%1 (%2)", okularArchiveMimeType.comment(), okularArchiveMimeType.globPatterns().join(QLatin1Char(' ')));

    // What format choice should we show as default?
    QString selectedFilter = (isDocumentArchive || showOkularArchiveAsDefaultFormat || wontSaveForms || wontSaveAnnotations) ? okularArchiveMimeTypeFilter : originalMimeTypeFilter;

    QString filter = originalMimeTypeFilter + QStringLiteral(";;") + okularArchiveMimeTypeFilter;

    // A brand-new document has no sensible location yet: offer "Untitled.pdf" in the user's Documents
    QUrl startUrl = url();
    if (m_untitledDocument) {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        if (dir.isEmpty() || !QFileInfo(dir).isDir()) {
            dir = QDir::homePath();
        }
        startUrl = QUrl::fromLocalFile(QDir(dir).filePath(QStringLiteral("Untitled.pdf")));
    }

    const QUrl saveUrl = QFileDialog::getSaveFileUrl(widget(), i18n("Save As"), startUrl, filter, &selectedFilter);

    if (!saveUrl.isValid() || saveUrl.isEmpty()) {
        return false;
    }

    // Has the user chosen to save in .okular archive format?
    const bool saveAsOkularArchive = (selectedFilter == okularArchiveMimeTypeFilter);

    if (saveAsOkularArchive) {
        // Non Plasma file dialogs are terrible and it's very easy to select saving a file as okular archive and call it hello.md
        // and that's bad because it is *not* an .md file so tell the user to fix it
        Q_ASSERT(okularArchiveMimeType.suffixes().count() == 1);
        Q_ASSERT(okularArchiveMimeType.suffixes().at(0) == okularArchiveMimeType.preferredSuffix());
        const QString wantedExtension = QLatin1Char('.') + okularArchiveMimeType.preferredSuffix();
        if (!saveUrl.path().endsWith(wantedExtension)) {
            const auto button = KMessageBox::questionTwoActions(widget(),
                                                                i18n("You have chosen to save a Charta document archive without the file name ending with the '%1' extension. That is not allowed, do you want to choose a new name?", wantedExtension),
                                                                i18n("Unsupported extension"),
                                                                KGuiItem(i18nc("@action:button", "Choose New Name"), QStringLiteral("edit-rename")),
                                                                KStandardGuiItem::cancel());

            return button == KMessageBox::PrimaryAction ? slotSaveFileAs(showOkularArchiveAsDefaultFormat) : false;
        }
    }

    return saveAs(saveUrl, saveAsOkularArchive ? SaveAsOkularArchive : NoSaveAsFlags);
}

bool Part::saveAs(const QUrl &saveUrl)
{
    // Save in the same format (.okular vs native) as the current file
    return saveAs(saveUrl, isDocumentArchive ? SaveAsOkularArchive : NoSaveAsFlags);
}

static QUrl resolveSymlinksIfFileExists(const QUrl &saveUrl)
{
    if (saveUrl.isLocalFile()) {
        const QFileInfo fi(saveUrl.toLocalFile());
        return fi.exists() ? QUrl::fromLocalFile(fi.canonicalFilePath()) : saveUrl;
    } else {
        return saveUrl;
    }
}

static bool copyFileAtomically(const QString &sourcePath, const QString &destinationPath, QString *errorText)
{
    QFile sourceFile(sourcePath);
    if (!sourceFile.open(QIODevice::ReadOnly)) {
        *errorText = sourceFile.errorString();
        return false;
    }

    QSaveFile destinationFile(destinationPath);
    destinationFile.setDirectWriteFallback(false);
    if (!destinationFile.open(QIODevice::WriteOnly)) {
        *errorText = destinationFile.errorString();
        return false;
    }

    while (!sourceFile.atEnd()) {
        const QByteArray buffer = sourceFile.read(64 * 1024);
        if (buffer.isEmpty()) {
            if (sourceFile.error() != QFileDevice::NoError) {
                *errorText = sourceFile.errorString();
                destinationFile.cancelWriting();
                return false;
            }
            break;
        }

        qsizetype offset = 0;
        while (offset < buffer.size()) {
            const qint64 written = destinationFile.write(buffer.constData() + offset, buffer.size() - offset);
            if (written <= 0) {
                *errorText = destinationFile.errorString();
                destinationFile.cancelWriting();
                return false;
            }
            offset += written;
        }
    }

    if (!destinationFile.commit()) {
        *errorText = destinationFile.errorString();
        return false;
    }
    return true;
}

bool Part::saveAs(const QUrl &saveUrl, SaveAsFlags flags)
{
    const Okular::LatencyLog::Scope latencyScope("save", 20);
    // Captured before the backing file is swapped to saveUrl below
    const bool wasUntitled = m_untitledDocument;
    const QString untitledTempPath = m_untitledTempPath;
    const QString untitledTempDir = m_untitledTempDir;

    // Count nested saves so that autosave never starts while a save (and its event loops) is running
    ++m_saveDepth;
    const auto saveDepthGuard = qScopeGuard([this] { --m_saveDepth; });

    // TODO When we get different saving backends we need to query the backend
    // as to if it can save changes even if the open file has been modified,
    // since we only have poppler as saving backend for now we're skipping that check

    // Don't warn the user about external changes if what actually happened was that
    // the file on disk was deleted for some reason; in this case just go on normally
    // to avoid confusion or data loss.
    // Also don't warn if the file was modified on disk but the user is doing a Save As
    // with a different URL, since the original changed document is safe so there's
    // nothing to warn about.
    {
        const QFileInfo fi(localFilePath());
        if (fi.exists() && m_fileLastModified != fi.lastModified() && saveUrl == realUrl()) {
            const int res = KMessageBox::warningTwoActionsCancel(widget(),
                                                                 xi18nc("@info",
                                                                        "The file <filename>%1</filename> has been modified by another program. If you save now, any "
                                                                        "changes made in the other program will be lost. Are you sure you want to continue?",
                                                                        realUrl().fileName()),
                                                                 i18n("Save - Warning"),
                                                                 KStandardGuiItem::cont(),                // <- KMessageBox::PrimaryAction
                                                                 KGuiItem(i18n("Save a Copy Elsewhere")), // <- KMessageBox::SecondaryAction
                                                                 KStandardGuiItem::cancel());             // <- KMessageBox::Cancel

            if (res == KMessageBox::SecondaryAction) {
                slotSaveFileAs(false);
            }
            if (res != KMessageBox::PrimaryAction) {
                return false;
            }
        }
    }

    bool hasUserAcceptedReload = false;
    if (m_documentOpenWithPassword) {
        const int res = KMessageBox::warningContinueCancel(
            widget(),
            i18n("The current document is protected with a password.<br />In order to save, the file needs to be reloaded. You will be asked for the password again and your undo/redo history will be lost.<br />Do you want to continue?"),
            i18n("Save - Warning"),
            KStandardGuiItem::cont(),
            KStandardGuiItem::cancel());

        switch (res) {
        case KMessageBox::Continue:
            hasUserAcceptedReload = true;
            // do nothing
            break;
        case KMessageBox::Cancel: // User said no to continue, so return true even if save didn't happen otherwise we will get an error
            return true;
        }
    }

    bool setModifiedAfterSave = false;

    QString tmpFileName;
    // don't turn the file_copy that use this to a file_move
    // doesn't work on Windows
    bool deleteTmpFileName = false;
    {
        // Own scope for the QTemporaryFile since we only care about the random name
        // we need to destroy it so the file gets deleted otherwise windows will complain
        // when trying to save over it because the file is still open
        QTemporaryFile tf;
        if (!tf.open()) {
            KMessageBox::information(widget(), i18n("Could not open the temporary file for saving."));
            return false;
        }
        tmpFileName = tf.fileName();
    }

    // Figure out the real save url, for symlinks we don't want to copy over the symlink but over the target file
    const QUrl realSaveUrl = resolveSymlinksIfFileExists(saveUrl);

    // Due to the way we write we can overwrite readonly files so check if it's one and just bail out early
    if (realSaveUrl.isLocalFile()) {
        const QFileInfo fi(realSaveUrl.toLocalFile());
        if (fi.exists() && !fi.isWritable()) {
            KMessageBox::information(widget(), xi18nc("@info", "Could not overwrite <filename>%1</filename> because that file is read-only. Try saving to another location or changing that file's permissions.", realSaveUrl.toLocalFile()));
            return false;
        }
    }

    QScopedPointer<QTemporaryFile> tempFile;
    KIO::Job *copyJob = nullptr; // this will be filled with the job that writes to saveUrl
    QUrl copySourceUrl;

    // Does the user want a .okular archive?
    if (flags & SaveAsOkularArchive) {
        if (!hasUserAcceptedReload && !m_document->canSwapBackingFile()) {
            const int res = KMessageBox::warningContinueCancel(widget(),
                                                               i18n("After saving, the current document format requires the file to be reloaded. Your undo/redo history will be lost.<br />Do you want to continue?"),
                                                               i18n("Save - Warning"),
                                                               KStandardGuiItem::cont(),
                                                               KStandardGuiItem::cancel());

            switch (res) {
            case KMessageBox::Continue:
                // do nothing
                break;
            case KMessageBox::Cancel: // User said no to continue, so return true even if save didn't happen otherwise we will get an error
                return true;
            }
        }

        if (!m_document->saveDocumentArchive(tmpFileName)) {
            KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
            return false;
        }

        copySourceUrl = QUrl::fromLocalFile(tmpFileName);
        deleteTmpFileName = true;
    } else {
        bool wontSaveForms, wontSaveAnnotations;
        checkNativeSaveDataLoss(&wontSaveForms, &wontSaveAnnotations);

        // If something can't be saved in this format, ask for confirmation
        QStringList listOfwontSaves;
        if (wontSaveForms) {
            listOfwontSaves << i18n("Filled form contents");
        }
        if (wontSaveAnnotations) {
            listOfwontSaves << i18n("User annotations");
        }
        if (!listOfwontSaves.isEmpty()) {
            if (saveUrl == url()) {
                // Save
                const QString warningMessageString = i18n("You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Charta document archive</i> format to preserve them.");
                const int result = KMessageBox::warningContinueCancelList(widget(),
                                                                          warningMessageString,
                                                                          listOfwontSaves,
                                                                          i18n("Warning"),
                                                                          KGuiItem(i18n("Save as Charta document archive…"), QStringLiteral("document-save-as")), // <- KMessageBox::Continue
                                                                          KStandardGuiItem::cancel());

                switch (result) {
                case KMessageBox::Continue: // -> Save as Okular document archive
                    return slotSaveFileAs(true /* showOkularArchiveAsDefaultFormat */);
                default:
                    return false;
                }
            } else {
                // Save as
                const QString warningMessageString = m_document->canSwapBackingFile() ? i18n(
                                                                                            "You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Charta document "
                                                                                            "archive</i> format to preserve them. Click <i>Continue</i> to save the document and discard these elements.")
                                                                                      : i18n(
                                                                                            "You are about to save changes, but the current file format does not support saving the following elements. Please use the <i>Charta document "
                                                                                            "archive</i> format to preserve them. Click <i>Continue</i> to save, but you will lose these elements as well as the undo/redo history.");
                const QString continueMessage = m_document->canSwapBackingFile() ? i18n("Continue") : i18n("Continue losing changes");
                const int result = KMessageBox::warningTwoActionsCancelList(widget(),
                                                                            warningMessageString,
                                                                            listOfwontSaves,
                                                                            i18n("Warning"),
                                                                            KGuiItem(i18n("Save as Charta document archive…"), QStringLiteral("document-save-as")), // <- KMessageBox::PrimaryAction
                                                                            KGuiItem(continueMessage, QStringLiteral("arrow-right")));                              // <- KMessageBox::SecondaryAction

                switch (result) {
                case KMessageBox::PrimaryAction: // -> Save as Okular document archive
                    return slotSaveFileAs(true /* showOkularArchiveAsDefaultFormat */);
                case KMessageBox::SecondaryAction: // -> Continue
                    setModifiedAfterSave = m_document->canSwapBackingFile();
                    break;
                case KMessageBox::Cancel:
                    return false;
                }
            }
        }

        if (m_document->canSaveChanges()) {
            // If the generator supports saving changes, save them

            QString errorText;
            if (!m_document->saveChanges(tmpFileName, &errorText)) {
                if (errorText.isEmpty()) {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
                } else {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. %2", tmpFileName, errorText));
                }

                return false;
            }

            copySourceUrl = QUrl::fromLocalFile(tmpFileName);
            deleteTmpFileName = true;
        } else {
            // If the generators doesn't support saving changes, we will
            // just copy the original file.

            if (isDocumentArchive) {
                // Special case: if the user is extracting the contents of a
                // .okular archive back to the native format, we can't just copy
                // the open file (which is a .okular). So let's ask to core to
                // extract and give us the real file

                if (!m_document->extractArchivedFile(tmpFileName)) {
                    KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", tmpFileName));
                    return false;
                }

                copySourceUrl = QUrl::fromLocalFile(tmpFileName);
                deleteTmpFileName = true;
            } else {
                // Otherwise just copy the open file.
                // make use of the already downloaded (in case of remote URLs) file,
                // no point in downloading that again
                QUrl srcUrl = QUrl::fromLocalFile(localFilePath());
                // duh, our local file disappeared...
                if (!QFile::exists(localFilePath())) {
                    if (url().isLocalFile()) {
#ifdef OKULAR_KEEP_FILE_OPEN
                        // local file: try to get it back from the open handle on it
                        tempFile.reset(m_keeper->copyToTemporary());
                        if (tempFile)
                            srcUrl = KUrl::fromPath(tempFile->fileName());
#else
                        const QString msg = i18n("Charta cannot copy %1 to the specified location.\n\nThe document does not exist anymore.", localFilePath());
                        KMessageBox::error(widget(), msg);
                        return false;
#endif
                    } else {
                        // we still have the original remote URL of the document,
                        // so copy the document from there
                        srcUrl = url();
                    }
                }

                if (srcUrl != saveUrl) {
                    copySourceUrl = srcUrl;
                } else {
                    // Don't do a real copy in this case, just update the timestamps
                    copyJob = KIO::setModificationTime(realSaveUrl, QDateTime::currentDateTime());
                }
            }
        }
    }

    // Stop watching for changes while we write the new file (useful when
    // overwriting)
    if (url().isLocalFile()) {
        unsetFileToWatch();
    }

    const auto deleteTmpFileFunction = [deleteTmpFileName, tmpFileName] {
        Q_ASSERT(deleteTmpFileName == QFile::exists(tmpFileName));
        if (deleteTmpFileName) {
            QFile::remove(tmpFileName);
        }
    };

    if (!copySourceUrl.isEmpty()) {
        if (copySourceUrl.isLocalFile() && realSaveUrl.isLocalFile()) {
            QString errorText;
            if (!copyFileAtomically(copySourceUrl.toLocalFile(), realSaveUrl.toLocalFile(), &errorText)) {
                KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Error: '%2'. Try to save it to another location.", saveUrl.toDisplayString(), errorText));
                if (url().isLocalFile()) {
                    setFileToWatch(localFilePath());
                }
                deleteTmpFileFunction();
                return false;
            }
        } else {
            copyJob = KIO::file_copy(copySourceUrl, realSaveUrl, -1, KIO::Overwrite);
        }
    }

    if (copyJob) {
        KJobWidgets::setWindow(copyJob, widget());
        if (!copyJob->exec()) {
            KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Error: '%2'. Try to save it to another location.", saveUrl.toDisplayString(), copyJob->errorString()));

            // Restore watcher
            if (url().isLocalFile()) {
                setFileToWatch(localFilePath());
            }

            deleteTmpFileFunction();

            return false;
        }
    }
    deleteTmpFileFunction();

    m_document->setHistoryClean(true);

    if (m_document->isDocdataMigrationNeeded()) {
        m_document->docdataMigrationDone();
    }

    bool reloadedCorrectly = true;

    // Make the generator use the new file instead of the old one
    if (m_document->canSwapBackingFile() && !m_documentOpenWithPassword) {
        QWidget *currentSidebarItem = m_sidebar->currentItem();
        // this calls openFile internally, which in turn actually calls
        // m_document->swapBackingFile() instead of the regular loadDocument
        if (openUrl(saveUrl, true /* swapInsteadOfOpening */)) {
            if (setModifiedAfterSave) {
                m_document->setHistoryClean(false);
            }
        } else {
            reloadedCorrectly = false;
        }

        if (m_sidebar->currentItem() != currentSidebarItem) {
            m_sidebar->setCurrentItem(currentSidebarItem);
        }
    } else {
        // If the generator doesn't support swapping file, then just reload
        // the document from the new location
        if (!slotAttemptReload(true, saveUrl)) {
            reloadedCorrectly = false;
        }
    }

    // In case of file swapping errors, close the document to avoid inconsistencies
    if (!reloadedCorrectly) {
        qWarning() << "The document hasn't been reloaded/swapped correctly";
        closeUrl();
    }

    // Set correct permission taking into account the umask value
#ifndef Q_OS_WIN
    const QString saveFilePath = saveUrl.toLocalFile();
    if (QFile::exists(saveFilePath)) {
        const mode_t mask = umask(0);
        umask(mask);
        const mode_t fileMode = 0666 & ~mask;
        chmod(QFile::encodeName(saveFilePath).constData(), fileMode);
    }
#endif

    // Restore watcher
    if (url().isLocalFile()) {
        setFileToWatch(localFilePath());
    }

    if (wasUntitled) {
        // The content now lives where the user wanted it: drop the temporary copy, unless the user
        // deliberately saved into that private directory (then keeping it is what was asked for).
        // Must happen here and not in closeUrl(): during a Save As the backing file is swapped, and
        // closeUrl() returns early for that.
        const bool savedIntoTempDir = !untitledTempDir.isEmpty() && QFileInfo(saveUrl.toLocalFile()).absolutePath() == untitledTempDir;
        if (savedIntoTempDir) {
            m_untitledDocument = false;
            m_untitledTempPath.clear();
            m_untitledTempDir.clear();
        } else {
            m_untitledTempPath = untitledTempPath;
            m_untitledTempDir = untitledTempDir;
            cleanupUntitledTempFile();
        }
        if (saveUrl.isLocalFile()) {
            // Only local files can be listed as recent files
            Q_EMIT requestAddRecentFile(saveUrl.toLocalFile());
        }
    }

    return true;
}

/*
 * Everything that could make saveAs() open a dialog is checked here first, so that an autosave either runs silently
 * or does not run at all.
 */
bool Part::canAutoSaveNow() const
{
    // An untitled document has no location to autosave to, and saveFile() would ask for one: the
    // autosave timer shares the Ctrl+S code path, so it must never fire here.
    if (m_autoSaveInProgress || m_saveDepth > 0 || !isReadWrite() || !isModified() || !m_document->isOpened() || m_untitledDocument) {
        return false;
    }
    if (m_embedMode == PrintPreviewMode || m_documentOpenWithPassword || !url().isLocalFile()) {
        return false;
    }
    if (!m_document->canSaveChanges() || (isDocumentArchive && !m_document->canSwapBackingFile())) {
        return false;
    }
    const QFileInfo fi(localFilePath());
    if (!fi.exists() || !fi.isWritable() || m_fileLastModified != fi.lastModified()) {
        return false; // changed on disk by someone else: that needs a human decision
    }
    if (!isDocumentArchive) {
        bool wontSaveForms = false, wontSaveAnnotations = false;
        checkNativeSaveDataLoss(&wontSaveForms, &wontSaveAnnotations);
        if (wontSaveForms || wontSaveAnnotations) {
            return false; // saving in this format would drop data: needs a human decision
        }
    }
    return true;
}

void Part::slotAutoSave()
{
    if (!Okular::Settings::autoSaveEnabled() || !canAutoSaveNow()) {
        return;
    }

    // Never interrupt the user: not while a button is held (drag, stroke, shape), not within 5 s of the last input,
    // and not while a dialog is open. Try again shortly instead of waiting for the next full interval.
    const bool busy = QGuiApplication::mouseButtons() != Qt::NoButton || (m_lastUserInteraction.isValid() && m_lastUserInteraction.elapsed() < 5000) || QApplication::activeModalWidget();
    if (busy) {
        m_autoSaveRetryTimer->start(2500);
        return;
    }

    m_autoSaveInProgress = true;
    Okular::LatencyLog::write("AUTOSAVE", QStringLiteral("starting, %1 pages, file size %2 bytes").arg(m_document->pages()).arg(QFileInfo(localFilePath()).size()));
    {
        const Okular::LatencyLog::Scope latencyScope("autosave", 0);
        saveFile(); // same code path as Ctrl+S: temp file, atomic copy, backing-file swap, history marked clean
    }
    m_autoSaveInProgress = false;
}

// If the user wants to save in the original file's format, some features might
// not be available. Find out what cannot be saved in this format
void Part::checkNativeSaveDataLoss(bool *out_wontSaveForms, bool *out_wontSaveAnnotations) const
{
    bool wontSaveForms = false;
    bool wontSaveAnnotations = false;

    if (!m_document->canSaveChanges(Document::SaveFormsCapability)) {
        /* Set wontSaveForms only if there are forms */
        const int pagecount = m_document->pages();

        for (int pageno = 0; pageno < pagecount; ++pageno) {
            const Okular::Page *page = m_document->page(pageno);
            if (!page->formFields().empty()) {
                wontSaveForms = true;
                break;
            }
        }
    }

    if (!m_document->canSaveChanges(Document::SaveAnnotationsCapability)) {
        /* Set wontSaveAnnotations only if there are local annotations */
        const int pagecount = m_document->pages();

        for (int pageno = 0; pageno < pagecount; ++pageno) {
            const QList<Okular::Annotation *> annotations = m_document->page(pageno)->annotations();
            for (const Okular::Annotation *ann : annotations) {
                if (!(ann->flags() & Okular::Annotation::External)) {
                    wontSaveAnnotations = true;
                    break;
                }
            }
            if (wontSaveAnnotations) {
                break;
            }
        }
    }

    *out_wontSaveForms = wontSaveForms;
    *out_wontSaveAnnotations = wontSaveAnnotations;
}

void Part::slotPreferences()
{
    (void)realSlotPreferences();
}

KConfigDialog *Part::realSlotPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->show();
    return dialog;
}

void Part::slotToggleChangeColors()
{
    slotSetChangeColors(!Okular::SettingsCore::changeColors());
}

void Part::slotSetChangeColors(bool active)
{
    Okular::SettingsCore::setChangeColors(active);
    Okular::Settings::self()->save();
}

void Part::slotAccessibilityPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->switchToAccessibilityPage();
    dialog->show();
}

void Part::slotAnnotationPreferences()
{
    // Create dialog
    PreferencesDialog *dialog = new PreferencesDialog(m_pageView, Okular::Settings::self(), m_embedMode, m_document->editorCommandOverride());
    m_document->fillConfigDialog(dialog);

    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Show it
    dialog->switchToAnnotationsPage();
    dialog->show();
}

void Part::slotNewConfig()
{
    // Apply settings here. A good policy is to check whether the setting has
    // changed before applying changes.

    // Watch File
    setWatchFileModeEnabled(Okular::Settings::watchFile());

    // Autosave
    if (m_autoSaveTimer) {
        if (Okular::Settings::autoSaveEnabled()) {
            m_autoSaveTimer->start(Okular::Settings::autoSaveIntervalSeconds() * 1000);
        } else {
            m_autoSaveTimer->stop();
            m_autoSaveRetryTimer->stop();
        }
    }

    // Main View (pageView)
    m_pageView->reparseConfig();

    // update document settings
    m_document->reparseConfig();

    // update TOC settings
    if (m_tocEnabled) {
        m_toc->reparseConfig();
    }

    // update ThumbnailList contents
    if (!m_thumbnailList->isHidden()) {
        m_thumbnailList->updateWidgets();
    }

    // update Reviews settings
    m_reviewsWidget->reparseConfig();

    setWindowTitleFromDocument();

    if (m_presentationDrawingActions) {
        m_presentationDrawingActions->reparseConfig();
        if (factory()) {
            factory()->refreshActionProperties();
        }
    }

    // Trigger the shell to sync recent files in File->Open Recent and the RecentItemsModel
    if (m_maxRecentItems != Okular::Settings::maxRecentItems()) {
        m_maxRecentItems = Okular::Settings::maxRecentItems();
        Q_EMIT maxRecentItemsChanged(m_maxRecentItems);
    }
}

void Part::slotPrintPreview()
{
    if (m_document->pages() == 0) {
        return;
    }

    QPrinter printer;
    QString tempFilePattern;

    if (m_document->printingSupport() == Okular::Document::PostscriptPrinting) {
        tempFilePattern = (QDir::tempPath() + QLatin1String("/okular_XXXXXX.ps"));
    } else if (m_document->printingSupport() == Okular::Document::NativePrinting) {
        tempFilePattern = (QDir::tempPath() + QLatin1String("/okular_XXXXXX.pdf"));
    } else {
        return;
    }

    // Generate a temp filename for Print to File, then release the file so generator can write to it
    QTemporaryFile tf(tempFilePattern);
    tf.setAutoRemove(true);
    if (!tf.open()) {
        return;
    }
    printer.setOutputFileName(tf.fileName());
    tf.close();
    setupPrint(printer);
    doPrint(printer);
    if (QFile::exists(printer.outputFileName())) {
        Okular::FilePrinterPreview previewdlg(printer.outputFileName(), widget());
        previewdlg.exec();
    }
}

void Part::slotShowTOCMenu(const Okular::DocumentViewport &vp, const QPoint point, const QString &title)
{
    showMenu(m_document->page(vp.pageNumber), point, title, vp, true);
}

void Part::slotShowMenu(const Okular::Page *page, const QPoint point)
{
    showMenu(page, point);
}

void Part::showMenu(const Okular::Page *page, const QPoint point, const QString &bookmarkTitle, const Okular::DocumentViewport &vp, bool showTOCActions)
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    bool reallyShow = false;
    const bool isCurrentPage = page && page->number() == m_document->viewport().pageNumber;

    if (!m_showMenuBarAction) {
        m_showMenuBarAction = findActionInKPartHierarchy<KToggleAction>(KStandardAction::name(KStandardAction::ShowMenubar));
    }
    if (!m_showFullScreenAction) {
        m_showFullScreenAction = findActionInKPartHierarchy<KToggleFullScreenAction>(KStandardAction::name(KStandardAction::FullScreen));
    }

    QMenu popup;
    if (showTOCActions) {
        popup.addAction(i18n("Expand Whole Section"), m_toc.data(), &TOC::expandRecursively);
        popup.addAction(i18n("Collapse Whole Section"), m_toc.data(), &TOC::collapseRecursively);
        popup.addAction(i18n("Expand All"), m_toc.data(), &TOC::expandAll);
        popup.addAction(i18n("Collapse All"), m_toc.data(), &TOC::collapseAll);
        reallyShow = true;
    }

    const QAction *addBookmark = nullptr;
    const QAction *removeBookmark = nullptr;
    const QAction *fitPageWidth = nullptr;
    const QAction *pasteAnnotation = nullptr;
    bool hasPastePoint = false;
    Okular::NormalizedPoint pastePoint;
    if (page) {
        popup.addAction(new OKMenuTitle(&popup, i18n("Page %1", page->number() + 1)));
        if (m_thumbnailList->isVisible() && !Okular::Settings::syncThumbnailsViewport()) {
            const QIcon &syncIcon = QIcon::fromTheme(QStringLiteral("emblem-synchronizing"), QIcon::fromTheme(QStringLiteral("view-refresh")));
            popup.addAction(syncIcon, i18n("Sync Thumbnail with Page"), m_thumbnailList.data(), &ThumbnailList::syncThumbnail);
        }
        if ((!isCurrentPage && m_document->bookmarkManager()->isBookmarked(page->number())) || (isCurrentPage && m_document->bookmarkManager()->isBookmarked(m_document->viewport()))) {
            removeBookmark = popup.addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))), i18n("Remove Bookmark"));
        } else {
            addBookmark = popup.addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), i18n("Add Bookmark"));
        }
        if (m_pageView->canFitPageWidth()) {
            fitPageWidth = popup.addAction(QIcon::fromTheme(QStringLiteral("zoom-fit-best")), i18n("Fit Width"));
        }
        if (m_document->isAllowed(Okular::AllowNotes) && AnnotationPopup::clipboardHasAnnotations()) {
            int targetPageNumber = -1;
            hasPastePoint = m_pageView->mapGlobalPosToPagePoint(point, &targetPageNumber, &pastePoint) && targetPageNumber == page->number();
            pasteAnnotation = popup.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), i18n("Paste Annotation"));
        }
        if (!showTOCActions && m_document->canModifyPages()) {
            popup.addAction(QIcon::fromTheme(QStringLiteral("list-add")), i18n("Add Pages After"), this, [this, pageNumber = page->number()]() { slotInsertPageAfter(pageNumber); });
        }
        popup.addAction(m_prevBookmark);
        popup.addAction(m_nextBookmark);
        reallyShow = true;
    }

    const int amountOfActions = popup.actions().count();
    if (m_showMenuBarAction && !m_showMenuBarAction->isChecked()) {
        if (m_hamburgerMenuAction) {
            m_hamburgerMenuAction->addToMenu(&popup);
        } else {
            popup.addAction(m_showMenuBarAction);
        }
    }
    if (m_showFullScreenAction && m_showFullScreenAction->isChecked()) {
        popup.addAction(m_showFullScreenAction);
    }
    if (popup.actions().count() > amountOfActions && popup.actions().constLast()->isVisible()) {
        popup.insertAction(popup.actions().at(amountOfActions), new OKMenuTitle(&popup, i18n("Tools")));
        reallyShow = true;
    }

    if (reallyShow) {
        const QAction *res = popup.exec(point);
        if (res) {
            if (res == addBookmark) {
                if (isCurrentPage && bookmarkTitle.isEmpty()) {
                    m_document->bookmarkManager()->addBookmark(m_document->viewport());
                } else if (!bookmarkTitle.isEmpty()) {
                    m_document->bookmarkManager()->addBookmark(m_document->currentDocument(), vp, bookmarkTitle);
                } else {
                    m_document->bookmarkManager()->addBookmark(page->number());
                }
            } else if (res == removeBookmark) {
                if (isCurrentPage) {
                    m_document->bookmarkManager()->removeBookmark(m_document->viewport());
                } else {
                    m_document->bookmarkManager()->removeBookmark(page->number());
                }
            } else if (res == fitPageWidth) {
                m_pageView->fitPageWidth(page->number());
            } else if (res == pasteAnnotation) {
                AnnotationPopup annotPopup(m_document, AnnotationPopup::SingleAnnotationMode, widget());
                annotPopup.pasteAnnotationToPage(page->number(), hasPastePoint ? &pastePoint : nullptr);
            }
        }
    }
}

template<class Action> Action *Part::findActionInKPartHierarchy(const QString &actionName)
{
    static_assert(std::is_base_of<QAction, Action>::value, "Calling this method to find something other than an Action makes no sense.");
    if (factory()) {
        const QList<KXMLGUIClient *> clients(factory()->clients());
        for (auto client : clients) {
            if (QAction *act = client->actionCollection()->action(actionName)) {
                if (Action *castedAction = qobject_cast<Action *>(act)) {
                    return castedAction;
                }
            }
        }
    }
    return nullptr;
}

KMainWindow *Part::findMainWindow()
{
    auto *potentialMainWindow = parent();
    while (potentialMainWindow) {
        if (auto *mainWindow = qobject_cast<KMainWindow *>(potentialMainWindow)) {
            return mainWindow;
        }
        potentialMainWindow = potentialMainWindow->parent();
    }
    return nullptr;
}

void Part::slotShowProperties()
{
    PropertiesDialog *d = new PropertiesDialog(widget(), m_document);
    connect(d, &QDialog::finished, d, &QObject::deleteLater);
    d->open();
}

void Part::slotShowEmbeddedFiles()
{
    EmbeddedFilesDialog *d = new EmbeddedFilesDialog(widget(), m_document);
    connect(d, &QDialog::finished, d, &QObject::deleteLater);
    d->open();
}

void Part::slotShowPresentation()
{
    if (!m_presentationWidget) {
        m_presentationWidget = new PresentationWidget(widget(), m_document, m_presentationDrawingActions, actionCollection());
    } else {
        m_presentationWidget->activateWindow();
    }
}

void Part::slotHidePresentation()
{
    if (m_presentationWidget) {
        delete m_presentationWidget.data();
    }
}

void Part::slotUpdateHamburgerMenu()
{
    auto ac = actionCollection();

    auto menu = m_hamburgerMenuAction->menu();
    if (!menu) {
        menu = new QMenu(widget());
        m_hamburgerMenuAction->setMenu(menu);
        if (!m_showMenuBarAction) {
            m_showMenuBarAction = findActionInKPartHierarchy<KToggleAction>(KStandardAction::name(KStandardAction::ShowMenubar));
        }
        m_hamburgerMenuAction->setShowMenuBarAction(m_showMenuBarAction);
    } else {
        menu->clear();
    }

    QToolBar *visibleMainToolbar = nullptr;
    if (auto *mainWindow = findMainWindow()) {
        // Note: KMainWindow::toolBar() creates the toolbar when it does not exist yet,
        // so look the toolbar up in the list of existing ones instead.
        for (auto *toolbar : mainWindow->toolBars()) {
            if (toolbar->objectName() == QLatin1String("mainToolBar")) {
                visibleMainToolbar = toolbar->isVisible() ? toolbar : nullptr;
                break;
            }
        }
        const auto toolbars = mainWindow->toolBars();
        for (const auto &toolbar : toolbars) {
            m_hamburgerMenuAction->hideActionsOf(toolbar);
        }

        bool menuAvailable = false; // We already know the menu bar is hidden when this menu is opened.
        // If no menu is available, we want to add actions to the hamburger menu to show them again.
        // The hamburger menu serves as the fallback that is available through the right-click context menu.
        if (visibleMainToolbar && visibleMainToolbar->actions().contains(m_hamburgerMenuAction)) {
            menuAvailable = true;
        }
        if (!menuAvailable) {
            menu->addAction(m_showMenuBarAction);
            menu->addSeparator();
        }
    }

    // When changing actions, keep "Simple by default, powerful when needed" in mind.
    // To retrieve an action, it is fastest to use a direct pointer if available (m_action), otherwise use
    // ac->action(actionName) and if the action isn't in the actionCollection() of this part,
    // use findActionInKPartHierarchy(actionName).
    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::Open)));
    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::OpenRecent)));
    menu->addAction(m_save);
    menu->addAction(m_saveAs);
    menu->addSeparator();
    menu->addAction(ac->action(QStringLiteral("mouse_drag")));
    if (!visibleMainToolbar || !visibleMainToolbar->actions().contains(ac->action(QStringLiteral("mouse_selecttools")))) {
        menu->addAction(ac->action(QStringLiteral("drawing_select")));
    }
    menu->addAction(m_copy);
    menu->addAction(m_copyWithoutLineBreaks);
    menu->addAction(m_find);
    if (!visibleMainToolbar || visibleMainToolbar->actions().contains(ac->action(QStringLiteral("annotation_favorites")))) {
        menu->addAction(ac->action(QStringLiteral("mouse_toggle_annotate")));
    }
    menu->addAction(ac->action(KStandardAction::name(KStandardAction::Undo)));
    menu->addAction(ac->action(KStandardAction::name(KStandardAction::Redo)));
    menu->addSeparator();

    menu->addAction(findActionInKPartHierarchy(KStandardAction::name(KStandardAction::Print)));
    menu->addAction(m_printPreview);
    menu->addSeparator();
    menu->addAction(ac->action(QStringLiteral("add_digital_signature")));
    menu->addAction(m_showProperties);
    menu->addAction(m_openContainingFolder);
#if HAVE_PURPOSE
    menu->addAction(m_share);
#endif
    menu->addSeparator();

    menu->addAction(ac->action(QStringLiteral("zoom_to")));
    const QMenuBar *menuBar = m_hamburgerMenuAction->menuBar();
    if (menuBar && menuBar->actions().count() < 3) { // 3 to make sure none of the code below can crash.
        menuBar = nullptr;
    }
    auto curatedViewMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("page-2sides")), menuBar ? menuBar->actions().at(1)->text() : QStringLiteral("View"));
    if (!m_showFullScreenAction) {
        m_showFullScreenAction = findActionInKPartHierarchy<KToggleFullScreenAction>(KStandardAction::name(KStandardAction::FullScreen));
    }
    curatedViewMenu->addAction(m_showFullScreenAction);
    curatedViewMenu->addAction(m_showPresentation);
    curatedViewMenu->addSeparator();
    curatedViewMenu->addAction(findActionInKPartHierarchy(QStringLiteral("view_render_mode")));
    if (auto *viewOrientationMenu = qobject_cast<QMenu *>(factory()->container(QStringLiteral("view_orientation"), this))) {
        curatedViewMenu->addAction(viewOrientationMenu->menuAction());
    }
    curatedViewMenu->addAction(findActionInKPartHierarchy(QStringLiteral("view_trim_mode")));
    curatedViewMenu->addSeparator();
    curatedViewMenu->addAction(ac->action(QStringLiteral("view_toggle_forms")));
    m_hamburgerMenuAction->hideActionsOf(curatedViewMenu);

#if HAVE_SPEECH
    auto speakMenu = menu->addMenu(QIcon::fromTheme(QStringLiteral("text-speak")), i18nc("@action:inmenu menu that contains actions to control text to speach", "Speak"));
    speakMenu->addAction(ac->action(QStringLiteral("speak_document")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_from_current_page")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_current_page")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_stop_all")));
    speakMenu->addAction(ac->action(QStringLiteral("speak_pause_resume")));
    m_hamburgerMenuAction->hideActionsOf(speakMenu);
#endif

    // Add the "Settings" menu from the menu bar.
    if (menuBar) {
        menu->addAction(menuBar->actions().at(menuBar->actions().count() - 3));
    }
}

void Part::slotTogglePresentation()
{
    if (m_document->isOpened()) {
        if (!m_presentationWidget) {
            m_presentationWidget = new PresentationWidget(widget(), m_document, m_presentationDrawingActions, actionCollection());
        } else {
            delete m_presentationWidget.data();
        }
    }
}

void Part::reload()
{
    if (m_document->isOpened()) {
        slotReload();
    }
}

void Part::enableStartWithPrint()
{
    m_cliPrint = true;
}

void Part::enableExitAfterPrint()
{
    m_cliPrintAndExit = true;
}

#define kKPlugin QStringLiteral("KPlugin")

void Part::slotAboutBackend()
{
    const KPluginMetaData data = m_document->generatorInfo();
    if (!data.isValid()) {
        return;
    }

    // Here we do a bit of magic because KPluginMetaData doesn't have setters
    // so we get the json info from it, modify it and use that for the KAboutPluginDialog
    // in case the internals of KPluginMetaData change it won't be too bad, at most we're
    // missing the icon or the generator extra description
    QJsonObject rawData = data.rawData();
    const QIcon icon = QIcon::fromTheme(data.iconName());

    // fall back to mime type icon
    if (icon.isNull()) {
        const Okular::DocumentInfo documentInfo = m_document->documentInfo(QSet<DocumentInfo::Key>() << DocumentInfo::MimeType);
        const QString mimeTypeName = documentInfo.get(DocumentInfo::MimeType);
        if (!mimeTypeName.isEmpty()) {
            QMimeDatabase db;
            QMimeType type = db.mimeTypeForName(mimeTypeName);
            if (type.isValid()) {
                QJsonObject kplugin = rawData[kKPlugin].toObject();
                kplugin[QStringLiteral("Icon")] = type.iconName();
                rawData[kKPlugin] = kplugin;
            }
        }
    }

    const QString extraDescription = m_document->metaData(QStringLiteral("GeneratorExtraDescription")).toString();

    if (!extraDescription.isEmpty()) {
        const QString descriptionAndLang = QStringLiteral("Description[%1]").arg(QLocale().name());
        QJsonObject kplugin = rawData[kKPlugin].toObject();
        kplugin[descriptionAndLang] = QStringLiteral("%1\n\n%2").arg(data.description(), extraDescription);
        rawData[kKPlugin] = kplugin;
    }

    KAboutPluginDialog dlg(KPluginMetaData(rawData, data.fileName()), widget());
    dlg.exec();
}

void Part::slotExportAs(QAction *act)
{
    QList<QAction *> acts = m_exportAs->menu() ? m_exportAs->menu()->actions() : QList<QAction *>();
    int id = acts.indexOf(act);
    if ((id < 0) || (id >= acts.count())) {
        return;
    }

    QMimeDatabase mimeDatabase;
    QMimeType mimeType;
    switch (id) {
    case 0:
        mimeType = mimeDatabase.mimeTypeForName(QStringLiteral("text/plain"));
        break;
    default:
        mimeType = m_exportFormats.at(id - 1).mimeType();
        break;
    }
    QString filter = i18nc("File type name and pattern", "%1 (%2)", mimeType.comment(), mimeType.globPatterns().join(QLatin1Char(' ')));

    QString fileName = QFileDialog::getSaveFileName(widget(), QString(), QString(), filter);

    if (!fileName.isEmpty()) {
        bool saved = false;
        switch (id) {
        case 0:
            saved = m_document->exportToText(fileName);
            break;
        default:
            saved = m_document->exportTo(fileName, m_exportFormats.at(id - 1));
            break;
        }
        if (!saved) {
            KMessageBox::information(widget(), i18n("File could not be saved in '%1'. Try to save it to another location.", fileName));
        }
    }
}

void Part::slotReload()
{
    // stop the dirty handler timer, otherwise we may conflict with the
    // auto-refresh system
    m_dirtyHandler->stop();

    slotAttemptReload();
}

void Part::slotPrint()
{
    if (m_document->pages() == 0) {
        return;
    }

#ifdef Q_OS_WIN
    QPrinter printer(QPrinter::HighResolution);
#else
    QPrinter printer;
#endif
    QWidget *printConfigWidget = nullptr;

    // Must do certain QPrinter setup before creating QPrintDialog
    setupPrint(printer);

    // Create the Print Dialog with extra config widgets if required
    if (m_document->canConfigurePrinter()) {
        printConfigWidget = m_document->printConfigurationWidget();
    } else {
        printConfigWidget = new DefaultPrintOptionsWidget();
    }

    QPrintDialog printDialog(&printer, widget());
    printDialog.setWindowTitle(i18nc("@title:window", "Print"));
    QList<QWidget *> options;
    if (printConfigWidget) {
        options << printConfigWidget;
    }
    printDialog.setOptionTabs(options);

    // Set the available Print Range
    printDialog.setMinMax(1, m_document->pages());
    printDialog.setFromTo(1, m_document->pages());

    // If the user has bookmarked pages for printing, then enable Selection
    if (!m_document->bookmarkedPageRange().isEmpty()) {
        printDialog.setOption(QAbstractPrintDialog::PrintSelection);
    }

    // If the Document type doesn't support print to both PS & PDF then disable the Print Dialog option
    if (printDialog.testOption(QAbstractPrintDialog::PrintToFile) && !m_document->supportsPrintToFile()) {
        printDialog.setOption(QAbstractPrintDialog::PrintToFile, false);
    }

    // Enable the Current Page option in the dialog.
    if (m_document->pages() > 1 && currentPage() > 0) {
        printDialog.setOption(QAbstractPrintDialog::PrintCurrentPage);
    }

    bool success = true;
    if (printDialog.exec()) {
        // set option for margins if widget is of corresponding type that holds this information
        PrintOptionsWidget *optionWidget = dynamic_cast<PrintOptionsWidget *>(printConfigWidget);
        if (optionWidget != nullptr) {
            printer.setFullPage(optionWidget->ignorePrintMargins());
        } else {
            // printConfigurationWidget() method should always return an object of type Okular::PrintOptionsWidget,
            // (signature does not (yet) require it for ABI stability reasons), so Q_EMIT a warning if the object is of another type
            qWarning() << "printConfigurationWidget() method did not return an Okular::PrintOptionsWidget. This is strongly discouraged!";
        }

        success = doPrint(printer);
    }

    if (m_cliPrintAndExit) {
        exit(success ? EXIT_SUCCESS : EXIT_FAILURE);
    }
}

void Part::setupPrint(QPrinter &printer)
{
    printer.setPageOrientation(m_document->orientation());

    // title
    QString title = m_document->metaData(QStringLiteral("DocumentTitle")).toString();
    if (title.isEmpty()) {
        title = m_document->currentDocument().fileName();
    }
    if (!title.isEmpty()) {
        printer.setDocName(title);
    }
}

bool Part::doPrint(QPrinter &printer)
{
    if (!m_document->isAllowed(Okular::AllowPrint)) {
        KMessageBox::error(widget(), i18n("Printing this document is not allowed."));
        return false;
    }

    if (printer.printRange() == QPrinter::CurrentPage) {
        printer.setPrintRange(QPrinter::PageRange);
        printer.setFromTo(currentPage(), currentPage());
    }

    const Document::PrintError printError = m_document->print(printer);
    if (printError != Document::NoPrintError) {
        const QString error = Okular::Document::printErrorString(printError);
        if (error.isEmpty()) {
            KMessageBox::error(widget(), i18n("Could not print the document. Unknown error. Please report to bugs.kde.org"));
        } else {
            KMessageBox::error(widget(), i18n("Could not print the document. Detailed error is \"%1\". Please report to bugs.kde.org", error));
        }
        return false;
    }
    return true;
}

void Part::psTransformEnded(int exit, QProcess::ExitStatus status)
{
    Q_UNUSED(exit)
    if (status != QProcess::NormalExit) {
        return;
    }

    QProcess *senderobj = sender() ? qobject_cast<QProcess *>(sender()) : nullptr;
    if (senderobj) {
        senderobj->close();
        senderobj->deleteLater();
    }

    setLocalFilePath(m_temporaryLocalFile);
    openUrl(QUrl::fromLocalFile(m_temporaryLocalFile));
    m_temporaryLocalFile.clear();
}

void Part::displayInfoMessage(const QString &message, KMessageWidget::MessageType messageType, int duration)
{
    if (!Okular::Settings::showOSD()) {
        if (messageType == KMessageWidget::Error) {
            KMessageBox::error(widget(), message);
        }
        return;
    }

    // hide messageWindow if string is empty
    if (message.isEmpty()) {
        m_infoMessage->animatedHide();
    }

    // display message (duration is length dependent)
    if (duration < 0) {
        duration = 500 + 100 * message.length();
    }
    m_infoTimer->start(duration);
    m_infoMessage->setText(message);
    m_infoMessage->setMessageType(messageType);
    m_infoMessage->setVisible(true);
}

void Part::errorMessage(const QString &message, int duration)
{
    displayInfoMessage(message, KMessageWidget::Error, duration);
}

void Part::warningMessage(const QString &message, int duration)
{
    displayInfoMessage(message, KMessageWidget::Warning, duration);
}

void Part::noticeMessage(const QString &message, int duration)
{
    // less important message -> simpler display widget in the PageView
    m_pageView->displayMessage(message, QString(), PageViewMessage::Info, duration);
}

void Part::moveSplitter(int sideWidgetSize)
{
    m_sidebar->moveSplitter(sideWidgetSize);
}

#if HAVE_NEW_SIGNATURE_API
void Part::finishSigning()
{
    if (m_pageView->finishSigning() != PageView::FinishSigningResult::Cancelled) {
        m_signatureInProgressMessage->setVisible(false);
        m_saveAs->setEnabled(true);
        m_save->setEnabled(true);
        actionCollection()->action(QStringLiteral("add_digital_signature"))->setEnabled(true);
    }
}
#endif

void Part::unsetDummyMode()
{
    if (m_embedMode == PrintPreviewMode) {
        return;
    }

    // The legacy left sidebar is gone: its container stays hidden for good.
    m_sidebar->setSidebarVisibility(false);

    // add back and next in history
    m_historyBack = KStandardAction::documentBack(this, SLOT(slotHistoryBack()), actionCollection());
    m_historyBack->setWhatsThis(i18n("Go to the place you were before"));
    connect(m_pageView.data(), &PageView::mouseBackButtonClick, m_historyBack, &QAction::trigger);

    m_historyNext = KStandardAction::documentForward(this, SLOT(slotHistoryNext()), actionCollection());
    m_historyNext->setWhatsThis(i18n("Go to the place you were after"));
    connect(m_pageView.data(), &PageView::mouseForwardButtonClick, m_historyNext, &QAction::trigger);

    m_pageView->setupActions(actionCollection());

    if (!m_pageView->findChild<QWidget *>(QStringLiteral("zoomIsland"), Qt::FindDirectChildrenOnly)) {
        auto *zoomIsland = new ZoomIsland(m_pageView);
        connect(m_pageView, &PageView::zoomFactorChanged, zoomIsland, &ZoomIsland::setZoomFactor);
        zoomIsland->setZoomFactor(m_pageView->capability(Okular::View::Zoom).toDouble());
    }

    // attach the actions of the children widgets too
    m_formsMessage->addAction(m_pageView->toggleFormsAction());

    m_signatureMessage->addAction(m_showSignaturePanel);

    // ensure history actions are in the correct state
    updateViewActions();
}

bool Part::handleCompressed(QString &destpath, const QString &path, KCompressionDevice::CompressionType compressionType)
{
    m_tempfile = nullptr;

    // we are working with a compressed file, decompressing
    // temporary file for decompressing
    QTemporaryFile *newtempfile = new QTemporaryFile();
    newtempfile->setAutoRemove(true);

    if (!newtempfile->open()) {
        KMessageBox::error(widget(),
                           i18n("<qt><strong>File Error!</strong> Could not create temporary file "
                                "<nobr><strong>%1</strong></nobr>.</qt>",
                                newtempfile->errorString()));
        delete newtempfile;
        return false;
    }

    // decompression filer
    KCompressionDevice dev(path, compressionType);

    if (!dev.open(QIODevice::ReadOnly)) {
        KMessageBox::detailedError(widget(),
                                   i18n("<qt><strong>File Error!</strong> Could not open the file "
                                        "<nobr><strong>%1</strong></nobr> for uncompression. "
                                        "The file will not be loaded.</qt>",
                                        path),
                                   i18n("<qt>This error typically occurs if you do "
                                        "not have enough permissions to read the file. "
                                        "You can check ownership and permissions if you "
                                        "right-click on the file in the Dolphin "
                                        "file manager, then choose the 'Properties' option, "
                                        "and select 'Permissions' tab in the opened window.</qt>"));

        delete newtempfile;
        return false;
    }

    char buf[65536];
    int read = 0;

    while ((read = dev.read(buf, sizeof(buf))) > 0) {
        int wrtn = newtempfile->write(buf, read);
        if (read != wrtn) {
            break;
        }
    }
    if ((read != 0) || (newtempfile->size() == 0)) {
        KMessageBox::detailedError(widget(),
                                   i18n("<qt><strong>File Error!</strong> Could not uncompress "
                                        "the file <nobr><strong>%1</strong></nobr>. "
                                        "The file will not be loaded.</qt>",
                                        path),
                                   i18n("<qt>This error typically occurs if the file is corrupt. "
                                        "If you want to be sure, try to decompress the file manually "
                                        "using command-line tools.</qt>"));
        delete newtempfile;
        return false;
    }
    m_tempfile = newtempfile;
    destpath = m_tempfile->fileName();
    return true;
}

void Part::rebuildBookmarkMenu(bool unplugActions)
{
    if (unplugActions) {
        unplugActionList(QStringLiteral("bookmarks_currentdocument"));
        qDeleteAll(m_bookmarkActions);
        m_bookmarkActions.clear();
    }
    QUrl u = m_document->currentDocument();
    if (u.isValid()) {
        m_bookmarkActions = m_document->bookmarkManager()->actionsForUrl(u);
    }
    bool havebookmarks = true;
    if (m_bookmarkActions.isEmpty()) {
        havebookmarks = false;
        QAction *a = new QAction(nullptr);
        a->setText(i18n("No Bookmarks"));
        a->setEnabled(false);
        m_bookmarkActions.append(a);
    }
    plugActionList(QStringLiteral("bookmarks_currentdocument"), m_bookmarkActions);

    if (factory()) {
        const QList<KXMLGUIClient *> clients(factory()->clients());
        bool containerFound = false;
        for (int i = 0; !containerFound && i < clients.size(); ++i) {
            QMenu *container = dynamic_cast<QMenu *>(factory()->container(QStringLiteral("bookmarks"), clients[i]));
            if (container && container->actions().contains(m_bookmarkActions.first())) {
                container->installEventFilter(this);
                containerFound = true;
            }
        }
    }

    m_prevBookmark->setEnabled(havebookmarks);
    m_nextBookmark->setEnabled(havebookmarks);
}

bool Part::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::TabletPress:
    case QEvent::TabletRelease:
    case QEvent::KeyPress:
    case QEvent::TabletMove:
    case QEvent::Wheel:
        // a long stroke must count as activity all along; a pen merely hovering must not hold autosave off
        if (event->type() == QEvent::TabletMove && static_cast<QTabletEvent *>(event)->buttons() == Qt::NoButton) {
            break;
        }
        if (watched == m_pageView || watched == m_pageView->viewport()) {
            m_lastUserInteraction.restart();
        }
        break; // never consume
    case QEvent::ContextMenu: {
        // context menu events also reach the other widgets this part filters (page view, main window...),
        // for example when they bubble up from a child that ignored them: only menus are handled here
        QMenu *menu = qobject_cast<QMenu *>(watched);
        if (!menu) {
            break;
        }
        QContextMenuEvent *e = static_cast<QContextMenuEvent *>(event);

        QScopedPointer<QMenu> ctxMenu(new QMenu);

        QPoint pos;
        bool ret = false;
        if (e->reason() == QContextMenuEvent::Mouse) {
            pos = e->pos();
            ret = aboutToShowContextMenu(menu, menu->actionAt(e->pos()), ctxMenu.data());
        } else if (menu->activeAction()) {
            pos = menu->actionGeometry(menu->activeAction()).center();
            ret = aboutToShowContextMenu(menu, menu->activeAction(), ctxMenu.data());
        }
        ctxMenu->exec(menu->mapToGlobal(pos));

        if (ret) {
            event->accept();
        }
        return ret;
    }

    default:
        break;
    }

    return KParts::ReadWritePart::eventFilter(watched, event);
}

void Part::updateAboutBackendAction()
{
    const KPluginMetaData data = m_document->generatorInfo();
    m_aboutBackend->setEnabled(data.isValid());
}

void Part::resetStartArguments()
{
    m_cliPrint = false;
    m_cliPrintAndExit = false;
}

#if HAVE_PURPOSE
void Part::slotShareActionFinished(const QJsonObject &output, int error, const QString &message)
{
    if (error) {
        KMessageBox::error(widget(), i18n("There was a problem sharing the document: %1", message), i18n("Share"));
    } else {
        const QString url = output[QStringLiteral("url")].toString();
        if (url.isEmpty()) {
            m_pageView->displayMessage(i18n("Document shared successfully"));
        } else {
            KMessageBox::information(widget(), i18n("You can find the shared document at: <a href=\"%1\">%1</a>", url), i18n("Share"), QString(), KMessageBox::Notify | KMessageBox::AllowLink);
        }
    }
}
#endif

void Part::setReadWrite(bool readwrite)
{
    m_document->setAnnotationEditingEnabled(readwrite);
    ReadWritePart::setReadWrite(readwrite);
}

void Part::enableStartWithFind(const QString &text)
{
    m_textToFindOnOpen = QString(text);
}

void Part::setEditorCmd(const QString &editorCmd)
{
    m_document->setEditorCommandOverride(editorCmd);
}

void Part::slotOpenContainingFolder()
{
    KIO::highlightInFileManager({QUrl(localFilePath())});
}

void Part::slotCopyAnnotation()
{
    m_pageView->copySelectedAnnotations();
}

void Part::slotCopyTextSelectionOrAnnotation()
{
    if (m_pageView->copySelectedAnnotations()) {
        return;
    }

    m_pageView->copyTextSelection(PageView::TextCopyMode::AsProvided);
}

void Part::slotPasteAnnotation()
{
    if (!m_document->isAllowed(Okular::AllowNotes)) {
        return;
    }

    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    const bool hasAnnotations = AnnotationPopup::clipboardHasAnnotations();
    const bool hasImage = AnnotationPopup::clipboardHasImage();
    if (!hasAnnotations && !hasImage && mimeData && !mimeData->text().isEmpty()) {
        return;
    }

    int pageNumber = m_document->viewport().pageNumber;
    if (pageNumber < 0 || pageNumber >= static_cast<int>(m_document->pages())) {
        pageNumber = m_document->currentPage();
    }
    if (pageNumber < 0 || pageNumber >= static_cast<int>(m_document->pages())) {
        return;
    }

    Okular::NormalizedPoint targetPoint(0.5, 0.5);
    m_pageView->pasteTargetPointForPage(pageNumber, QCursor::pos(), &targetPoint);

    AnnotationPopup annotPopup(m_document, AnnotationPopup::SingleAnnotationMode, widget());
    const QList<Okular::Annotation *> pastedAnnotations = hasAnnotations ? annotPopup.pasteAnnotationToPage(pageNumber, &targetPoint)
                                                                         : annotPopup.pasteClipboardImageToPage(pageNumber, &targetPoint);
    if (!pastedAnnotations.isEmpty()) {
        m_pageView->setAnnotationSelectionMode(true);
        m_pageView->selectAnnotations(pastedAnnotations, pageNumber);
    }
}

// Document Builder Page Management Slots
void Part::slotDeletePages(const QList<int> &pageNumbers)
{
    if (!m_document || !m_document->canModifyPages() || pageNumbers.isEmpty()) {
        return;
    }

    if (pageNumbers.size() >= static_cast<int>(m_document->pages())) {
        KMessageBox::error(widget(), i18n("A document must keep at least one page."), i18n("Cannot Delete Pages"));
        return;
    }

    const QString message = i18np("Are you sure you want to delete this page?", "Are you sure you want to delete these %1 pages?", pageNumbers.size());
    if (KMessageBox::warningContinueCancel(widget(), message, i18n("Delete Pages"), KStandardGuiItem::del()) != KMessageBox::Continue) {
        return;
    }

    m_document->removePages(pageNumbers);
}

void Part::slotDuplicatePages(const QList<int> &pageNumbers)
{
    if (!m_document || !m_document->canModifyPages() || pageNumbers.isEmpty()) {
        return;
    }

    m_document->duplicatePages(pageNumbers);
}

void Part::insertBlankPages(int index, const NewPageDialog::NewPageData &data)
{
    if (!m_document || !m_document->canModifyPages() || index < 0 || index > static_cast<int>(m_document->pages())) {
        return;
    }

    const QSizeF pageSize = m_document->pageSizeFromPoints(QSizeF(data.width, data.height));
    QList<Okular::Page *> newPages;
    for (int i = 0; i < data.count; ++i) {
        auto *page = new Okular::Page(0, pageSize.width(), pageSize.height(), Okular::Rotation::Rotation0);
        page->setBlank(data.backgroundColor);
        newPages.append(page);
    }
    if (!m_document->insertPages(index, newPages)) {
        qDeleteAll(newPages);
    }
}

// The size in points of a page as it is when the document is not rotated; invalid if there is no such page
static QSizeF unrotatedPageSize(const Okular::Document *document, int pageNumber)
{
    const Okular::Page *page = (pageNumber >= 0 && pageNumber < static_cast<int>(document->pages())) ? document->page(pageNumber) : nullptr;
    if (!page) {
        return QSizeF();
    }
    const bool swapped = static_cast<int>(document->rotation()) % 2 != 0;
    const QSizeF size = swapped ? QSizeF(page->height(), page->width()) : QSizeF(page->width(), page->height());
    return document->pageSizeToPoints(size);
}

// Both slots open the same dialog; they only differ in the position it starts with, since the
// dialog lets the user change it.
void Part::slotInsertPageBefore(int pageNumber)
{
    NewPageDialog dialog(widget(), unrotatedPageSize(m_document, pageNumber), NewPageDialog::InsertBefore);
    if (dialog.exec() == QDialog::Accepted) {
        const NewPageDialog::NewPageData data = dialog.data();
        insertBlankPages(data.insertBefore ? pageNumber : pageNumber + 1, data);
    }
}

void Part::slotInsertPageAfter(int pageNumber)
{
    NewPageDialog dialog(widget(), unrotatedPageSize(m_document, pageNumber), NewPageDialog::InsertAfter);
    if (dialog.exec() == QDialog::Accepted) {
        const NewPageDialog::NewPageData data = dialog.data();
        insertBlankPages(data.insertBefore ? pageNumber : pageNumber + 1, data);
    }
}

void Part::slotAddPage(const NewPageDialog::NewPageData &data)
{
    if (!m_document) {
        return;
    }
    // new pages go to the end of the document
    insertBlankPages(static_cast<int>(m_document->pages()), data);
}

void Part::setUntitledDocument(const QString &tempPath)
{
    // Only the pending value is touched here: m_untitledDocument and the paths describe the
    // document that is open right now, and they must keep describing it until openUrl() adopts the
    // new one (otherwise closeUrl() would delete the file that is about to be opened).
    m_pendingUntitledPath = tempPath;
}

bool Part::isUntitledDocument() const
{
    return m_untitledDocument;
}

void Part::cleanupUntitledTempFile()
{
    if (m_untitledTempPath.isEmpty()) {
        return;
    }

    const QString path = m_untitledTempPath;
    m_untitledTempPath.clear();
    m_untitledTempDir.clear();
    m_untitledDocument = false;

    removeUntitledTempFile(path);
}

void Part::removeUntitledTempFile(const QString &path)
{
    if (path.isEmpty()) {
        return;
    }

    QFile::remove(path);

    // Remove a private directory of ours, never a directory the user chose
    const QFileInfo info(path);
    if (info.fileName() != QLatin1String("Untitled.pdf")) {
        return;
    }
    const QFileInfo dirInfo(info.absolutePath());
    if (dirInfo.absolutePath() != QDir::tempPath() || !dirInfo.fileName().startsWith(QLatin1String("charta-untitled-"))) {
        return;
    }
    QDir(dirInfo.absoluteFilePath()).removeRecursively();
}

void Part::slotCreateNewDocument()
{
    NewPageDialog dialog(widget(), QSizeF(), NewPageDialog::InsertAfter, NewPageDialog::CreateDocument);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const NewPageDialog::NewPageData data = dialog.data();

    // A private directory per document, so two untitled documents never collide and the file can be
    // called "Untitled.pdf" (that is the name the tab and the window title show for a nameless document)
    const QString dirPath = QDir(QDir::tempPath()).filePath(QStringLiteral("charta-untitled-%1").arg(QUuid::createUuid().toString(QUuid::Id128)));
    if (!QDir().mkpath(dirPath)) {
        KMessageBox::error(widget(), i18n("Could not create the temporary document."));
        return;
    }

    const QString path = QDir(dirPath).filePath(QStringLiteral("Untitled.pdf"));
    QString errorText;
    if (!Okular::writeBlankPagesPdf(path, data.count, QSizeF(data.width, data.height), data.backgroundColor, &errorText)) {
        QDir(dirPath).removeRecursively();
        KMessageBox::error(widget(), i18n("Could not create the document. %1", errorText));
        return;
    }

    Q_EMIT requestOpenNewUntitledDocument(path);
}

void Part::setDocumentBuilderVisible(bool visible)
{
    if (!m_mainStack || !m_documentBuilder) {
        return;
    }

    if (visible) {
        if (m_mainStack->currentWidget() == m_documentBuilder) {
            return;
        }

        // The find bar, the bottom bar and the message widgets are siblings of the stack: hide them
        // while the builder is up and put them back exactly as they were when it is left.
        m_builderSavedChrome.clear();
        const QList<QWidget *> chrome = {
            m_findBar,
            m_bottomBar,
            m_migrationMessage,
            m_topMessage,
            m_formsMessage,
            m_infoMessage,
            m_printMightDifferMessage,
            m_signatureMessage,
#if HAVE_NEW_SIGNATURE_API
            m_signatureInProgressMessage,
#endif
        };
        for (QWidget *widget : chrome) {
            if (widget) {
                m_builderSavedChrome.append(qMakePair(QPointer<QWidget>(widget), widget->isVisible()));
                widget->setVisible(false);
            }
        }

        m_mainStack->setCurrentWidget(m_documentBuilder);
        m_documentBuilderVisible = true;
        Q_EMIT requestDocumentBuilderVisibilityChanged(true);
    } else {
        if (m_mainStack->currentWidget() != m_documentBuilder) {
            return;
        }

        m_mainStack->setCurrentWidget(m_mainStack->widget(0));
        for (const auto &saved : std::as_const(m_builderSavedChrome)) {
            if (saved.first) {
                saved.first->setVisible(saved.second);
            }
        }
        m_builderSavedChrome.clear();
        m_documentBuilderVisible = false;
        Q_EMIT requestDocumentBuilderVisibilityChanged(false);
    }
}

void Part::slotOpenDocumentBuilder()
{
    if (!m_documentBuilder) {
        return;
    }

    // Seed the builder with the document that is on screen, once. A part that has no document open
    // (the shell's empty first tab) simply starts with an empty builder.
    //
    // Seeding reads the file the document was loaded from. Unsaved edits of the current document are
    // therefore not part of the builder yet: snapshotting them through a non-mutating
    // Document::saveChanges() is §1.6 of the plan and is still gated behind GATE 0.5b.
    if (!m_documentBuilder->isSeeded() && m_document && m_document->isOpened()) {
        const QUrl url = m_document->currentDocument();
        if (url.isLocalFile() && m_documentBuilder->seedFromPdf(url.toLocalFile())) {
            // Save writes back to the document this builder was opened from — but only for a real
            // file. An untitled document's private temp file is owned by the shell and must never
            // become a Save target. The canonical path keeps a symlinked document a symlink: the
            // rename replaces the file it points at, not the link itself.
            if (!m_untitledDocument) {
                const QString local = url.toLocalFile();
                const QString canonical = QFileInfo(local).canonicalFilePath();
                m_documentBuilder->setSaveTarget(canonical.isEmpty() ? local : canonical);
            }
        }
    }

    setDocumentBuilderVisible(true);
}

void Part::slotCloseDocumentBuilder()
{
    const bool wasEmpty = !m_documentBuilder || (m_documentBuilder->pageCount() == 0 && !(m_document && m_document->isOpened()));

    setDocumentBuilderVisible(false);
    if (m_pageView) {
        m_pageView->setFocus();
    }

    // Back on a builder that holds nothing: the shell closes the tab instead of leaving an empty tab.
    if (wasEmpty) {
        Q_EMIT requestCloseEmptyDocumentBuilder();
    }
}

bool Part::isDocumentBuilderVisible() const
{
    return m_documentBuilderVisible && m_mainStack && m_documentBuilder && m_mainStack->currentWidget() == m_documentBuilder;
}

void Part::slotDocumentBuilderSaved(const QString &path)
{
    if (!m_documentBuilder) {
        return;
    }

    // The file now holds exactly the pages the builder had. Its page numbers no longer describe the
    // builder's entries, so the next visit seeds from the saved document instead of keeping stale
    // references to the old content.
    m_documentBuilder->reset();
    setDocumentBuilderVisible(false);

    if (!m_document || !m_document->isOpened()) {
        return;
    }

    const QFileInfo saved(path);
    const QString openPath = m_document->currentDocument().toLocalFile();
    if (openPath.isEmpty() || saved.canonicalFilePath() != QFileInfo(openPath).canonicalFilePath()) {
        return; // the open document is not the file that was just replaced
    }

    // No close prompt: the Save confirmation already said the document is replaced and unsaved
    // changes are lost. If reopening fails, the new document is still complete on disk.
    slotAttemptReload(false, QUrl(), /*promptToSave=*/false);
    if (m_pageView) {
        m_pageView->setFocus();
    }
}

int Part::documentBuilderPageCount() const
{
    return m_documentBuilder ? m_documentBuilder->pageCount() : 0;
}

void Part::slotReorderPages(const QList<int> &pageNumbers, int toIndex)
{
    if (!m_document || !m_document->canModifyPages()) {
        return;
    }
    m_document->movePages(pageNumbers, toIndex);
}

void Part::slotThumbnailPageActivated(int pageNumber)
{
    // a click on a thumbnail shows that page, fitted to the width of the view
    m_pageView->fitPageWidth(pageNumber);
}

void Part::slotThumbnailMenu(QMenu *menu, const Okular::Page *page, const QPoint &globalPos)
{
    Q_UNUSED(globalPos)
    if (!menu || !page || m_embedMode == PrintPreviewMode) {
        return;
    }

    // the menu may outlive the page (the page can be deleted from the menu itself): only keep its number
    const int pageNumber = page->number();
    const bool isCurrentPage = pageNumber == m_document->viewport().pageNumber;

    menu->addSeparator();
    if (m_thumbnailList->isVisible() && !Okular::Settings::syncThumbnailsViewport()) {
        const QIcon &syncIcon = QIcon::fromTheme(QStringLiteral("emblem-synchronizing"), QIcon::fromTheme(QStringLiteral("view-refresh")));
        menu->addAction(syncIcon, i18n("Sync Thumbnail with Page"), m_thumbnailList.data(), &ThumbnailList::syncThumbnail);
    }
    if ((!isCurrentPage && m_document->bookmarkManager()->isBookmarked(pageNumber)) || (isCurrentPage && m_document->bookmarkManager()->isBookmarked(m_document->viewport()))) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove"), QIcon::fromTheme(QStringLiteral("edit-delete-bookmark"))), i18n("Remove Bookmark"), this, [this, pageNumber, isCurrentPage]() {
            if (isCurrentPage) {
                m_document->bookmarkManager()->removeBookmark(m_document->viewport());
            } else {
                m_document->bookmarkManager()->removeBookmark(pageNumber);
            }
        });
    } else {
        menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), i18n("Add Bookmark"), this, [this, pageNumber, isCurrentPage]() {
            if (isCurrentPage) {
                m_document->bookmarkManager()->addBookmark(m_document->viewport());
            } else {
                m_document->bookmarkManager()->addBookmark(pageNumber);
            }
        });
    }
    if (m_pageView->canFitPageWidth()) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("zoom-fit-best")), i18n("Fit Width"), this, [this, pageNumber]() { m_pageView->fitPageWidth(pageNumber); });
    }
}

QAbstractItemModel *Part::annotationsModel() const
{
    return m_reviewsWidget ? m_reviewsWidget->annotationsModel() : nullptr;
}

} // namespace Okular

#include "moc_part.cpp"
#include "part.moc"
