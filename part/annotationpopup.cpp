/*
    SPDX-FileCopyrightText: 2006 Tobias Koenig <tokoe@kde.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "annotationpopup.h"

#include <KLocalizedString>
#include <QApplication>
#include <QClipboard>
#include <QDomDocument>
#include <QImage>
#include <QIcon>
#include <QMenu>
#include <QMimeData>
#include <QPixmap>

#include "annotationpropertiesdialog.h"

#include "core/annotations.h"
#include "core/bookmarkmanager.h"
#include "core/document.h"
#include "core/page.h"
#include "gui/guiutils.h"
#include "okmenutitle.h"

#include <KIO/JobUiDelegateFactory>
#include <KIO/OpenUrlJob>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QUuid>
#include <QUrl>
#include <QStandardPaths>

#include <cmath>
#include <limits>

Q_DECLARE_METATYPE(AnnotationPopup::AnnotPagePair)

namespace
{
QSizeF unrotatedPageSize(const Okular::Page *page)
{
    if (!page) {
        return {};
    }

    if (static_cast<int>(page->rotation()) % 2) {
        return QSizeF(page->height(), page->width());
    }
    return QSizeF(page->width(), page->height());
}

bool validPageSize(const QSizeF &size)
{
    return std::isfinite(size.width()) && std::isfinite(size.height()) && size.width() > 0.0 && size.height() > 0.0;
}

bool resizeAnnotationToPageSize(Okular::Annotation *annotation, const QSizeF &sourceSize, const QSizeF &targetSize)
{
    if (!annotation || !validPageSize(sourceSize) || !validPageSize(targetSize)) {
        return false;
    }

    Okular::AnnotationFrame frame = annotation->frame();
    frame.center.x *= sourceSize.width() / targetSize.width();
    frame.center.y *= sourceSize.height() / targetSize.height();
    frame.size.setWidth(frame.size.width() * sourceSize.width() / targetSize.width());
    frame.size.setHeight(frame.size.height() * sourceSize.height() / targetSize.height());
    return annotation->resizeFrame(frame);
}

bool fitAnnotationsOnPage(QList<Okular::Annotation *> &annotations)
{
    if (annotations.isEmpty()) {
        return false;
    }

    Okular::NormalizedRect bounds;
    bool hasBounds = false;
    for (const Okular::Annotation *annotation : std::as_const(annotations)) {
        const Okular::NormalizedRect rect = annotation->boundingRectangle();
        bounds = hasBounds ? bounds | rect : rect;
        hasBounds = true;
    }
    if (!hasBounds || bounds.isNull()) {
        return false;
    }

    const double scale = qMin(1.0, qMin(1.0 / bounds.width(), 1.0 / bounds.height()));
    if (scale < 1.0) {
        const Okular::NormalizedPoint center((bounds.left + bounds.right) / 2.0, (bounds.top + bounds.bottom) / 2.0);
        for (Okular::Annotation *annotation : std::as_const(annotations)) {
            Okular::AnnotationFrame frame = annotation->frame();
            frame.center.x = center.x + (frame.center.x - center.x) * scale;
            frame.center.y = center.y + (frame.center.y - center.y) * scale;
            frame.size *= scale;
            if (!annotation->resizeFrame(frame)) {
                return false;
            }
            annotation->style().setWidth(annotation->style().width() * scale);
        }

        bounds = {};
        hasBounds = false;
        for (const Okular::Annotation *annotation : std::as_const(annotations)) {
            const Okular::NormalizedRect rect = annotation->boundingRectangle();
            bounds = hasBounds ? bounds | rect : rect;
            hasBounds = true;
        }
    }

    const double offsetX = bounds.left < 0.0 ? -bounds.left : (bounds.right > 1.0 ? 1.0 - bounds.right : 0.0);
    const double offsetY = bounds.top < 0.0 ? -bounds.top : (bounds.bottom > 1.0 ? 1.0 - bounds.bottom : 0.0);
    if (!qFuzzyIsNull(offsetX) || !qFuzzyIsNull(offsetY)) {
        const Okular::NormalizedPoint offset(offsetX, offsetY);
        for (Okular::Annotation *annotation : std::as_const(annotations)) {
            annotation->translate(offset);
        }
    }
    return true;
}

class ClipboardImageStampAnnotation final : public Okular::StampAnnotation
{
public:
    explicit ClipboardImageStampAnnotation(const QImage &image)
    {
        setStampIconName(QString());
        setUniqueName(QStringLiteral("charta-clipboard-image-") + QUuid::createUuid().toString(QUuid::WithoutBraces));

        // Create cache directory for clipboard stamp images
        const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QLatin1String("/charta/clipboard-stamps/");
        QDir dir(cacheDir);
        if (!dir.exists()) {
            dir.mkpath(cacheDir);
        }

        // Clean up clipboard stamp images that have not been used for a month.
        // Do not limit the number of files: an image that is still on a page of
        // an open document must stay available for drawing and regenerating its stamp.
        // (A document can always recover the picture from its PDF if a file is gone.)
        const QStringList filters = QStringList() << QStringLiteral("charta-clipboard-*.png");
        const QDateTime cutoff = QDateTime::currentDateTime().addDays(-30);
        const QFileInfoList files = dir.entryInfoList(filters, QDir::Files | QDir::Readable);
        for (const QFileInfo &fileInfo : files) {
            if (fileInfo.lastModified() < cutoff) {
                QFile::remove(fileInfo.absoluteFilePath());
            }
        }

        // Generate unique filename
        const QString fileName = QStringLiteral("charta-clipboard-%1.png").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        const QString filePath = cacheDir + fileName;
        m_imageFilePath = filePath;

        // Save image to persistent cache file
        if (image.save(m_imageFilePath, "PNG")) {
            setStampIconName(m_imageFilePath);
        }

        Okular::Annotation::Style &style = this->style();
        style.setWidth(0);
    }

    bool isValid() const
    {
        return !stampIconName().isEmpty() && QFile::exists(stampIconName());
    }

private:
    QString m_imageFilePath;
};

QImage clipboardImage(const QMimeData *mimeData)
{
    if (!mimeData) {
        return {};
    }

    const QVariant imageData = mimeData->imageData();
    QImage image;
    if (imageData.canConvert<QImage>()) {
        image = imageData.value<QImage>();
    }
    if (image.isNull() && imageData.canConvert<QPixmap>()) {
        image = imageData.value<QPixmap>().toImage();
    }
    if (!image.isNull()) {
        return image;
    }

    for (const QString &format : mimeData->formats()) {
        if (format.startsWith(QLatin1String("image/"))) {
            image = QImage::fromData(mimeData->data(format));
            if (!image.isNull()) {
                return image;
            }
        }
    }

    return {};
}

bool clipboardContainsImageFormat(const QMimeData *mimeData)
{
    if (!mimeData) {
        return false;
    }
    if (mimeData->hasImage()) {
        return true;
    }
    for (const QString &format : mimeData->formats()) {
        if (format.startsWith(QLatin1String("image/")) || format == QLatin1String("application/x-qt-image")) {
            return true;
        }
    }
    return false;
}

bool annotationHasFileAttachment(Okular::Annotation *annotation)
{
    return (annotation->subType() == Okular::Annotation::AFileAttachment || annotation->subType() == Okular::Annotation::ARichMedia);
}

Okular::EmbeddedFile *embeddedFileFromAnnotation(Okular::Annotation *annotation)
{
    if (annotation->subType() == Okular::Annotation::AFileAttachment) {
        const Okular::FileAttachmentAnnotation *fileAttachAnnot = static_cast<Okular::FileAttachmentAnnotation *>(annotation);
        return fileAttachAnnot->embeddedFile();
    } else if (annotation->subType() == Okular::Annotation::ARichMedia) {
        const Okular::RichMediaAnnotation *richMediaAnnot = static_cast<Okular::RichMediaAnnotation *>(annotation);
        return richMediaAnnot->embeddedFile();
    } else {
        return nullptr;
    }
}

bool annotationSupportsCopy(const Okular::Annotation *annotation)
{
    if (!annotation) {
        return false;
    }

    switch (annotation->subType()) {
    case Okular::Annotation::AGeom:
    case Okular::Annotation::AInk:
    case Okular::Annotation::ALine:
    case Okular::Annotation::AText:
        return true;
        break;

    default:
        return false;
        break;
    }
    return false;
}

// Session-only ink appearance data is not part of Annotation::store(), so it has to travel in the clipboard separately.
constexpr const char *inkAppearanceAttribute = "ink-appearance";
constexpr const char *inkAppearanceBoundsAttribute = "ink-appearance-bounds";

QString clipboardNumber(double value)
{
    return QString::number(value, 'g', std::numeric_limits<double>::max_digits10);
}

void storeInkAppearance(const Okular::Annotation *annotation, QDomElement &element)
{
    if (annotation->subType() != Okular::Annotation::AInk) {
        return;
    }
    const auto *ink = static_cast<const Okular::InkAnnotation *>(annotation);
    const QByteArray stream = ink->appearanceStream();
    const QRectF bounds = ink->appearanceBoundingBox();
    if (stream.isEmpty() || bounds.isNull()) {
        return;
    }
    element.setAttribute(QLatin1String(inkAppearanceAttribute), QString::fromLatin1(stream.toBase64()));
    element.setAttribute(QLatin1String(inkAppearanceBoundsAttribute),
                         clipboardNumber(bounds.x()) + QLatin1Char(' ') + clipboardNumber(bounds.y()) + QLatin1Char(' ') + clipboardNumber(bounds.width()) + QLatin1Char(' ') + clipboardNumber(bounds.height()));
}

void restoreInkAppearance(const QDomElement &element, Okular::Annotation *annotation)
{
    if (annotation->subType() != Okular::Annotation::AInk || !element.hasAttribute(QLatin1String(inkAppearanceAttribute)) || !element.hasAttribute(QLatin1String(inkAppearanceBoundsAttribute))) {
        return;
    }
    const QByteArray stream = QByteArray::fromBase64(element.attribute(QLatin1String(inkAppearanceAttribute)).toLatin1());
    const QStringList values = element.attribute(QLatin1String(inkAppearanceBoundsAttribute)).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (stream.isEmpty() || values.size() != 4) {
        return;
    }
    double numbers[4];
    for (int i = 0; i < 4; ++i) {
        bool ok = false;
        numbers[i] = values.at(i).toDouble(&ok);
        if (!ok || !std::isfinite(numbers[i])) {
            return;
        }
    }
    const QRectF bounds(numbers[0], numbers[1], numbers[2], numbers[3]);
    if (bounds.isNull()) {
        return;
    }
    // The stream is stored in the source page's point units; when the target page has another size, the exporter
    // rescales it to the pasted annotation's frame, so the bounds are kept as they were drawn.
    static_cast<Okular::InkAnnotation *>(annotation)->setAppearanceStream(stream, bounds);
}

bool clipboardFormatVersionSupported(const QDomElement &root)
{
    const QString versionAttributeName = QStringLiteral("version");
    if (!root.hasAttribute(versionAttributeName)) {
        return false;
    }

    bool versionIsNumber = false;
    const int clipboardFormatVersion = root.attribute(versionAttributeName).toInt(&versionIsNumber);
    return versionIsNumber && clipboardFormatVersion >= 1 && clipboardFormatVersion <= AnnotationPopup::annotationClipboardFormatVersion;
}

}

AnnotationPopup::AnnotationPopup(Okular::Document *document, MenuMode mode, QWidget *parent)
    : mParent(parent)
    , mDocument(document)
    , mMenuMode(mode)
{
}

void AnnotationPopup::addAnnotation(Okular::Annotation *annotation, int pageNumber)
{
    AnnotPagePair pair(annotation, pageNumber);
    if (!mAnnotations.contains(pair)) {
        mAnnotations.append(pair);
    }
}

void AnnotationPopup::exec(const QPoint point)
{
    if (mAnnotations.isEmpty()) {
        return;
    }

    QMenu menu(mParent);

    addActionsToMenu(&menu);

    menu.exec(point.isNull() ? QCursor::pos() : point);
}

void AnnotationPopup::addActionsToMenu(QMenu *menu)
{
    QAction *action = nullptr;

    if (mMenuMode == SingleAnnotationMode) {
        const bool onlyOne = (mAnnotations.count() == 1);

        const AnnotPagePair &pair = mAnnotations.at(0);

        menu->addAction(new OKMenuTitle(menu, i18ncp("Menu title", "Annotation", "%1 Annotations", mAnnotations.count())));

        action = menu->addAction(QIcon::fromTheme(QStringLiteral("comment")), i18n("&Open Pop-up Note"));
        action->setEnabled(onlyOne);
        connect(action, &QAction::triggered, menu, [this, pair] { doOpenAnnotationWindow(pair); });

        Okular::DocumentViewport vp = calculateAnnotationViewport(pair);
        bool isBookmarked = mDocument->bookmarkManager()->isBookmarked(vp);

        if (isBookmarked) {
            action = menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove")), i18n("Remove Bookmark"));
            action->setEnabled(onlyOne);
            connect(action, &QAction::triggered, menu, [this, pair] { doRemoveAnnotationBookmark(pair); });
        } else {
            action = menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), i18n("Add Bookmark"));
            action->setEnabled(onlyOne);
            connect(action, &QAction::triggered, menu, [this, pair] { doAddAnnotationBookmark(pair); });
        }

        action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action", "Copy"));
        action->setEnabled(onlyOne && annotationSupportsCopy(pair.annotation));
        connect(action, &QAction::triggered, menu, [this, pair] { doCopyAnnotation(pair); });

        action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), i18n("Paste"));
        action->setEnabled(onlyOne && mDocument->isAllowed(Okular::AllowNotes) && clipboardHasAnnotations());
        connect(action, &QAction::triggered, menu, [this, pair] { doPasteAnnotation(pair); });

        if (!pair.annotation->contents().isEmpty()) {
            action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Copy Text to Clipboard"));
            const bool copyAllowed = mDocument->isAllowed(Okular::AllowCopy);
            if (!copyAllowed) {
                action->setEnabled(false);
                action->setText(i18n("Copy forbidden by DRM"));
            }
            connect(action, &QAction::triggered, menu, [this, pair] { doCopyAnnotationText(pair); });
        }

        action = menu->addAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("&Delete"));
        action->setEnabled(mDocument->isAllowed(Okular::AllowNotes));
        connect(action, &QAction::triggered, menu, [this] {
            for (const AnnotPagePair &pair : std::as_const(mAnnotations)) {
                doRemovePageAnnotation(pair);
            }
        });

        for (const AnnotPagePair &annot : std::as_const(mAnnotations)) {
            if (!mDocument->canRemovePageAnnotation(annot.annotation)) {
                action->setEnabled(false);
            }
        }

        const Okular::Page *annotationPage = pair.pageNumber >= 0 ? mDocument->page(pair.pageNumber) : nullptr;
        const int annotationStackIndex = annotationPage ? mDocument->annotationIndex(pair.pageNumber, pair.annotation) : -1;
        const int annotationStackLastIndex = annotationPage ? annotationPage->annotations().size() - 1 : -1;
        const bool canStackAnnotation = onlyOne && annotationStackIndex >= 0 && mDocument->canModifyPageAnnotation(pair.annotation);
        QMenu *stackingMenu = menu->addMenu(i18n("Stacking"));
        action = stackingMenu->addAction(QIcon::fromTheme(QStringLiteral("arrow-up")), i18n("Move Up"));
        action->setEnabled(canStackAnnotation && annotationStackIndex < annotationStackLastIndex);
        connect(action, &QAction::triggered, menu, [this, pair] { mDocument->movePageAnnotationUp(pair.pageNumber, pair.annotation); });

        action = stackingMenu->addAction(QIcon::fromTheme(QStringLiteral("arrow-down")), i18n("Move Down"));
        action->setEnabled(canStackAnnotation && annotationStackIndex > 0);
        connect(action, &QAction::triggered, menu, [this, pair] { mDocument->movePageAnnotationDown(pair.pageNumber, pair.annotation); });

        action = stackingMenu->addAction(QIcon::fromTheme(QStringLiteral("go-top")), i18n("Move to Topmost"));
        action->setEnabled(canStackAnnotation && annotationStackIndex < annotationStackLastIndex);
        connect(action, &QAction::triggered, menu, [this, pair] { mDocument->movePageAnnotationToTop(pair.pageNumber, pair.annotation); });

        action = stackingMenu->addAction(QIcon::fromTheme(QStringLiteral("go-bottom")), i18n("Move to Bottommost"));
        action->setEnabled(canStackAnnotation && annotationStackIndex > 0);
        connect(action, &QAction::triggered, menu, [this, pair] { mDocument->movePageAnnotationToBottom(pair.pageNumber, pair.annotation); });

        action = menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18n("&Properties"));
        action->setEnabled(onlyOne);
        connect(action, &QAction::triggered, menu, [this, pair] { doOpenPropertiesDialog(pair); });

        if (onlyOne && annotationHasFileAttachment(pair.annotation)) {
            const Okular::EmbeddedFile *embeddedFile = embeddedFileFromAnnotation(pair.annotation);
            if (embeddedFile) {
                const QString openText = i18nc("%1 is the name of the file to open", "&Open '%1'…", embeddedFile->name());
                action = menu->addAction(QIcon::fromTheme(QStringLiteral("document-open")), openText);
                connect(action, &QAction::triggered, menu, [this, pair] { doOpenEmbeddedFile(pair); });

                const QString saveText = i18nc("%1 is the name of the file to save", "&Save '%1'…", embeddedFile->name());
                menu->addSeparator();
                action = menu->addAction(QIcon::fromTheme(QStringLiteral("document-save")), saveText);
                connect(action, &QAction::triggered, menu, [this, pair] { doSaveEmbeddedFile(pair); });
            }
        }
    } else {
        for (const AnnotPagePair &pair : std::as_const(mAnnotations)) {
            menu->addAction(new OKMenuTitle(menu, GuiUtils::captionForAnnotation(pair.annotation)));

            action = menu->addAction(QIcon::fromTheme(QStringLiteral("comment")), i18n("&Open Pop-up Note"));
            connect(action, &QAction::triggered, menu, [this, pair] { doOpenAnnotationWindow(pair); });

            Okular::DocumentViewport vp = calculateAnnotationViewport(pair);
            bool isBookmarked = mDocument->bookmarkManager()->isBookmarked(vp);

            if (isBookmarked) {
                action = menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-remove")), i18n("Remove Bookmark"));
                connect(action, &QAction::triggered, menu, [this, pair] { doRemoveAnnotationBookmark(pair); });
            } else {
                action = menu->addAction(QIcon::fromTheme(QStringLiteral("bookmark-new")), i18n("Add Bookmark"));
                connect(action, &QAction::triggered, menu, [this, pair] { doAddAnnotationBookmark(pair); });
            }

            action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18nc("@action", "Copy"));
            action->setEnabled(annotationSupportsCopy(pair.annotation));
            connect(action, &QAction::triggered, menu, [this, pair] { doCopyAnnotation(pair); });

            action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), i18n("Paste"));
            action->setEnabled(mDocument->isAllowed(Okular::AllowNotes) && clipboardHasAnnotations());
            connect(action, &QAction::triggered, menu, [this, pair] { doPasteAnnotation(pair); });

            if (!pair.annotation->contents().isEmpty()) {
                action = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), i18n("Copy Text to Clipboard"));
                const bool copyAllowed = mDocument->isAllowed(Okular::AllowCopy);
                if (!copyAllowed) {
                    action->setEnabled(false);
                    action->setText(i18n("Copy forbidden by DRM"));
                }
                connect(action, &QAction::triggered, menu, [this, pair] { doCopyAnnotationText(pair); });
            }

            action = menu->addAction(QIcon::fromTheme(QStringLiteral("list-remove")), i18n("&Delete"));
            action->setEnabled(mDocument->isAllowed(Okular::AllowNotes) && mDocument->canRemovePageAnnotation(pair.annotation));
            connect(action, &QAction::triggered, menu, [this, pair] { doRemovePageAnnotation(pair); });

            action = menu->addAction(QIcon::fromTheme(QStringLiteral("configure")), i18n("&Properties"));
            connect(action, &QAction::triggered, menu, [this, pair] { doOpenPropertiesDialog(pair); });

            if (annotationHasFileAttachment(pair.annotation)) {
                const Okular::EmbeddedFile *embeddedFile = embeddedFileFromAnnotation(pair.annotation);
                if (embeddedFile) {
                    const QString openText = i18nc("%1 is the name of the file to open", "&Open '%1'…", embeddedFile->name());
                    action = menu->addAction(QIcon::fromTheme(QStringLiteral("document-open")), openText);
                    connect(action, &QAction::triggered, menu, [this, pair] { doOpenEmbeddedFile(pair); });

                    const QString saveText = i18nc("%1 is the name of the file to save", "&Save '%1'…", embeddedFile->name());
                    menu->addSeparator();
                    action = menu->addAction(QIcon::fromTheme(QStringLiteral("document-save")), saveText);
                    connect(action, &QAction::triggered, menu, [this, pair] { doSaveEmbeddedFile(pair); });
                }
            }
        }
    }
}

void AnnotationPopup::doCopyAnnotation(AnnotPagePair pair)
{
    if (mAnnotations.isEmpty() || !annotationSupportsCopy(pair.annotation)) {
        return;
    }

    doCopyAnnotations();
}

void AnnotationPopup::doCopyAnnotations()
{
    if (mAnnotations.isEmpty() || std::any_of(mAnnotations.cbegin(), mAnnotations.cend(), [](const AnnotPagePair &pair) { return !annotationSupportsCopy(pair.annotation); })) {
        return;
    }

    QDomDocument document(QStringLiteral("okular-annotations"));
    QDomElement root = document.createElement(QStringLiteral("annotations"));
    root.setAttribute(QStringLiteral("version"), AnnotationPopup::annotationClipboardFormatVersion);
    document.appendChild(root);

    for (const AnnotPagePair &pair : std::as_const(mAnnotations)) {
        QDomElement annotationElement = document.createElement(QStringLiteral("annotation"));
        Okular::AnnotationUtils::storeAnnotation(pair.annotation, annotationElement, document);
        storeInkAppearance(pair.annotation, annotationElement);
        const QSizeF pageSize = unrotatedPageSize(mDocument->page(pair.pageNumber));
        if (!validPageSize(pageSize)) {
            return;
        }
        annotationElement.setAttribute(QStringLiteral("source-page-width"), QString::number(pageSize.width(), 'g', std::numeric_limits<double>::max_digits10));
        annotationElement.setAttribute(QStringLiteral("source-page-height"), QString::number(pageSize.height(), 'g', std::numeric_limits<double>::max_digits10));
        root.appendChild(annotationElement);
    }

    auto *mimeData = new QMimeData();
    mimeData->setData(QLatin1String(annotationClipboardMimeType), document.toByteArray());
    QApplication::clipboard()->setMimeData(mimeData, QClipboard::Clipboard);
}

void AnnotationPopup::doPasteAnnotation(AnnotPagePair pair)
{
    pasteAnnotationToPage(pair.pageNumber);
}

void AnnotationPopup::doCopyAnnotationText(AnnotPagePair pair)
{
    const QString text = pair.annotation->contents();
    if (!text.isEmpty()) {
        QClipboard *cb = QApplication::clipboard();
        cb->setText(text, QClipboard::Clipboard);
    }
}

QList<Okular::Annotation *> AnnotationPopup::pasteAnnotationToPage(int pageNumber, const Okular::NormalizedPoint *targetPoint)
{
    if (pageNumber == -1 || !mDocument->isAllowed(Okular::AllowNotes)) {
        return {};
    }

    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    if (!mimeData || !mimeData->hasFormat(QLatin1String(annotationClipboardMimeType))) {
        return {};
    }

    QDomDocument document;
    if (!document.setContent(mimeData->data(QLatin1String(annotationClipboardMimeType)))) {
        return {};
    }

    QDomElement root = document.documentElement();
    if (root.tagName() != QLatin1String("annotations")) {
        return {};
    }
    if (!clipboardFormatVersionSupported(root)) {
        return {};
    }
    const int formatVersion = root.attribute(QStringLiteral("version")).toInt();
    const Okular::Page *targetPage = mDocument->page(pageNumber);
    const QSizeF targetPageSize = unrotatedPageSize(targetPage);
    if (!validPageSize(targetPageSize)) {
        return {};
    }

    QList<Okular::Annotation *> annotations;
    Okular::NormalizedRect unionRect;
    bool hasUnionRect = false;
    for (QDomElement element = root.firstChildElement(QStringLiteral("annotation")); !element.isNull(); element = element.nextSiblingElement(QStringLiteral("annotation"))) {
        Okular::Annotation *annotation = Okular::AnnotationUtils::createAnnotation(element);
        if (!annotation) {
            continue;
        }

        if (formatVersion >= 2) {
            bool widthOk = false;
            bool heightOk = false;
            const double sourceWidth = element.attribute(QStringLiteral("source-page-width")).toDouble(&widthOk);
            const double sourceHeight = element.attribute(QStringLiteral("source-page-height")).toDouble(&heightOk);
            const QSizeF sourcePageSize(sourceWidth, sourceHeight);
            if (!widthOk || !heightOk || !validPageSize(sourcePageSize) || !resizeAnnotationToPageSize(annotation, sourcePageSize, targetPageSize)) {
                delete annotation;
                qDeleteAll(annotations);
                return {};
            }
        }

        if (formatVersion >= 3) {
            restoreInkAppearance(element, annotation);
        }

        // Avoid duplicate uniqueName collisions when pasting annotations.
        annotation->setUniqueName(QString());

        annotations.append(annotation);
    }

    if (annotations.isEmpty()) {
        return {};
    }

    if (!fitAnnotationsOnPage(annotations)) {
        qDeleteAll(annotations);
        return {};
    }
    for (const Okular::Annotation *annotation : std::as_const(annotations)) {
        const Okular::NormalizedRect rect = annotation->boundingRectangle();
        if (!rect.isNull()) {
            unionRect = hasUnionRect ? (unionRect | rect) : rect;
            hasUnionRect = true;
        }
    }

    Okular::NormalizedPoint offset(0.02, 0.02);
    if (targetPoint && hasUnionRect) {
        const double centerX = (unionRect.left + unionRect.right) / 2.0;
        const double centerY = (unionRect.top + unionRect.bottom) / 2.0;
        offset = Okular::NormalizedPoint(targetPoint->x - centerX, targetPoint->y - centerY);
    }
    if (hasUnionRect) {
        offset.x = qBound(-unionRect.left, offset.x, 1.0 - unionRect.right);
        offset.y = qBound(-unionRect.top, offset.y, 1.0 - unionRect.bottom);
    }

    if (annotations.size() > 1) {
        mDocument->beginUndoMacro(i18n("paste annotations"));
    }
    for (Okular::Annotation *annotation : std::as_const(annotations)) {
        annotation->translate(offset);
        mDocument->addPageAnnotation(pageNumber, annotation);
    }
    if (annotations.size() > 1) {
        mDocument->endUndoMacro();
    }

    return annotations;
}

QList<Okular::Annotation *> AnnotationPopup::pasteClipboardImageToPage(int pageNumber, const Okular::NormalizedPoint *targetPoint)
{
    if (pageNumber == -1 || !mDocument->isAllowed(Okular::AllowNotes)) {
        return {};
    }

    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    const QImage image = clipboardImage(mimeData);
    if (image.isNull()) {
        if (clipboardContainsImageFormat(mimeData)) {
            qWarning() << "Clipboard image data is in an unsupported or unreadable format";
        }
        return {};
    }

    const Okular::Page *page = mDocument->page(pageNumber);
    if (!page || page->width() <= 0 || page->height() <= 0) {
        return {};
    }

    const double imageAspectRatio = static_cast<double>(image.width()) / image.height();
    const double targetWidthPoints = qMin(page->width() * 0.25, page->height() * 0.4 * imageAspectRatio);
    const double width = targetWidthPoints / page->width();
    const double height = targetWidthPoints / imageAspectRatio / page->height();
    const Okular::NormalizedPoint center = targetPoint ? *targetPoint : Okular::NormalizedPoint(0.5, 0.5);
    const double centerX = qBound(width / 2.0, center.x, 1.0 - width / 2.0);
    const double centerY = qBound(height / 2.0, center.y, 1.0 - height / 2.0);

    auto *annotation = new ClipboardImageStampAnnotation(image);
    if (!annotation->isValid()) {
        delete annotation;
        qWarning() << "Unable to create a temporary image for clipboard paste";
        return {};
    }

    annotation->setBoundingRectangle(Okular::NormalizedRect(centerX - width / 2.0, centerY - height / 2.0, centerX + width / 2.0, centerY + height / 2.0));
    annotation->setFlags(annotation->flags() & ~Okular::Annotation::DenyWrite);
    mDocument->addPageAnnotation(pageNumber, annotation);
    return {annotation};
}

bool AnnotationPopup::clipboardHasAnnotations()
{
    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    return mimeData && mimeData->hasFormat(QLatin1String(annotationClipboardMimeType));
}

bool AnnotationPopup::clipboardHasImage()
{
    return clipboardContainsImageFormat(QApplication::clipboard()->mimeData());
}

void AnnotationPopup::doRemovePageAnnotation(AnnotPagePair pair)
{
    if (pair.pageNumber != -1) {
        mDocument->removePageAnnotation(pair.pageNumber, pair.annotation);
    }
}

void AnnotationPopup::doOpenAnnotationWindow(AnnotPagePair pair)
{
    Q_EMIT openAnnotationWindow(pair.annotation, pair.pageNumber);
}

void AnnotationPopup::doOpenPropertiesDialog(AnnotPagePair pair)
{
    if (pair.pageNumber != -1) {
        AnnotsPropertiesDialog propdialog(mParent, mDocument, pair.pageNumber, pair.annotation);
        propdialog.exec();
    }
}

void AnnotationPopup::doSaveEmbeddedFile(AnnotPagePair pair)
{
    Okular::EmbeddedFile *embeddedFile = embeddedFileFromAnnotation(pair.annotation);
    GuiUtils::saveEmbeddedFile(embeddedFile, mParent);
}

void AnnotationPopup::doOpenEmbeddedFile(AnnotPagePair pair)
{
    Okular::EmbeddedFile *embeddedFile = embeddedFileFromAnnotation(pair.annotation);
    if (!embeddedFile) {
        return;
    }
    // preserve the file extension so the OS knows which app to use
    const QString name = embeddedFile->name();
    const QString extension = QFileInfo(name).suffix();
    const QString templateName = QDir::tempPath() + QLatin1Char('/') + QFileInfo(name).baseName() + QStringLiteral(".XXXXXX.") + extension;
    QTemporaryFile tempFile(templateName);
    tempFile.setAutoRemove(false);

    if (tempFile.open()) {
        tempFile.write(embeddedFile->data());
        tempFile.setPermissions(QFile::ReadOwner);
        const QString fileName = tempFile.fileName();
        tempFile.close();
        auto *job = new KIO::OpenUrlJob(QUrl::fromLocalFile(fileName));
        job->setUiDelegate(KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, mParent));
        job->start();
    }
}

// This code comes from Reviews::activated in side_reviews.cpp
Okular::DocumentViewport AnnotationPopup::calculateAnnotationViewport(AnnotPagePair pair) const
{
    Okular::DocumentViewport vp;

    const Okular::Page *page = mDocument->page(pair.pageNumber);
    if (!page || !pair.annotation) {
        return vp; // Return empty viewport on error
    }

    QRect rect = Okular::AnnotationUtils::annotationGeometry(pair.annotation, page->width(), page->height());
    Okular::NormalizedRect nr(rect, (int)page->width(), (int)page->height());

    vp.pageNumber = pair.pageNumber;
    vp.rePos.enabled = true;
    vp.rePos.pos = Okular::DocumentViewport::Center;
    vp.rePos.normalizedX = (nr.right + nr.left) / 2.0;
    vp.rePos.normalizedY = (nr.bottom + nr.top) / 2.0;

    return vp;
}

void AnnotationPopup::doAddAnnotationBookmark(AnnotPagePair pair)
{
    if (pair.pageNumber != -1) {
        Okular::DocumentViewport vp = calculateAnnotationViewport(pair);
        QString title = pair.annotation->contents();
        if (title.isEmpty()) {
            mDocument->bookmarkManager()->addBookmark(mDocument->currentDocument(), vp);
        } else {
            mDocument->bookmarkManager()->addBookmark(mDocument->currentDocument(), vp, title);
        }
    }
}

void AnnotationPopup::doRemoveAnnotationBookmark(AnnotPagePair pair)
{
    if (pair.pageNumber != -1) {
        Okular::DocumentViewport vp = calculateAnnotationViewport(pair);
        mDocument->bookmarkManager()->removeBookmark(vp);
    }
}

#include "moc_annotationpopup.cpp"
