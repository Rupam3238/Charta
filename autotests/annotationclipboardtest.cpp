/*
    SPDX-FileCopyrightText: 2013 Peter Grasch <me@bedahr.org>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include <QClipboard>
#include <cmath>
#include <QDomDocument>
#include <QMimeData>
#include <QMimeDatabase>
#include <QTest>

#include "../core/annotations.h"
#include "../core/document.h"
#include "../core/page.h"
#include "../part/annotationpopup.h"
#include "../settings_core.h"

class AnnotationClipboardTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void testCopy();
    void testCopyPaste();
    void testCopyPasteAcrossDocuments();
    void testCopyPastePreservesInkAppearance();
    void testCopyPasteLegacyClipboard();
    void testCopyPasteWrongVersion();
    void testClipboardMimetype();
    void cleanup();
    void cleanupTestCase();

private:
    Okular::Document *m_document;
};

void AnnotationClipboardTest::initTestCase()
{
    Okular::SettingsCore::instance(QStringLiteral("annotationclipboardtest"));
    m_document = new Okular::Document(nullptr);
    const QString testFile = QStringLiteral(KDESRCDIR "data/file1.pdf");
    QMimeDatabase db;
    const QMimeType mime = db.mimeTypeForFile(testFile);
    QCOMPARE(m_document->openDocument(testFile, QUrl(), mime), Okular::Document::OpenSuccess);
}

void AnnotationClipboardTest::cleanup()
{
    const QList<Okular::Annotation *> annotations = m_document->page(0)->annotations();
    for (Okular::Annotation *annotation : annotations) {
        m_document->removePageAnnotation(0, annotation);
    }
}

void AnnotationClipboardTest::cleanupTestCase()
{
    delete m_document;
}

void AnnotationClipboardTest::testCopy()
{
    Okular::TextAnnotation *ta = new Okular::TextAnnotation();
    ta->setFlags(ta->flags() | Okular::Annotation::FixedRotation);
    ta->setTextType(Okular::TextAnnotation::InPlace);
    ta->setInplaceIntent(Okular::TextAnnotation::TypeWriter);
    ta->style().setWidth(0.0);
    ta->style().setColor(QColor(255, 255, 255, 0));
    ta->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.5, 0.5));
    ta->setContents(QStringLiteral("annot contents"));

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    popup.addAnnotation(ta, 0);
    popup.doCopyAnnotation({ta, 0});

    const QMimeData *clipData = QApplication::clipboard()->mimeData();
    QVERIFY(clipData && clipData->hasFormat(QLatin1String(AnnotationPopup::annotationClipboardMimeType)));

    QDomDocument document;
    document.setContent(clipData->data(QLatin1String(AnnotationPopup::annotationClipboardMimeType)));
    const QDomElement root = document.documentElement();

    QCOMPARE(root.tagName(), QStringLiteral("annotations"));
    QVERIFY(root.hasAttribute(QStringLiteral("version")));
    QCOMPARE(root.attribute(QStringLiteral("version")).toInt(), AnnotationPopup::annotationClipboardFormatVersion);

    const QDomElement annEl = root.firstChildElement(QStringLiteral("annotation"));
    QVERIFY(!annEl.isNull());
    QCOMPARE(annEl.attribute(QStringLiteral("type")).toInt(), (int)Okular::Annotation::AText);

    delete ta;
}

void AnnotationClipboardTest::testCopyPaste()
{
    // Copy a known annotation to the clipboard
    Okular::TextAnnotation *original = new Okular::TextAnnotation();
    original->setFlags(original->flags() | Okular::Annotation::FixedRotation);
    original->setTextType(Okular::TextAnnotation::InPlace);
    original->setInplaceIntent(Okular::TextAnnotation::TypeWriter);
    original->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.5, 0.5));
    original->setContents(QStringLiteral("test contents"));

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    popup.addAnnotation(original, 0);
    popup.doCopyAnnotation({original, 0});
    QVERIFY(AnnotationPopup::clipboardHasAnnotations());

    // Paste onto page 0 and verify the annotation was deserialized correctly
    popup.pasteAnnotationToPage(0);

    const QList<Okular::Annotation *> annotations = m_document->page(0)->annotations();
    QCOMPARE(annotations.size(), 1);

    const auto *loaded = dynamic_cast<const Okular::TextAnnotation *>(annotations.first());
    QVERIFY(loaded != nullptr);
    QCOMPARE(loaded->contents(), QStringLiteral("test contents"));
    QCOMPARE(loaded->textType(), Okular::TextAnnotation::InPlace);
    QCOMPARE(loaded->inplaceIntent(), Okular::TextAnnotation::TypeWriter);

    delete original;
}

void AnnotationClipboardTest::testCopyPasteAcrossDocuments()
{
    auto *original = new Okular::TextAnnotation();
    original->setTextType(Okular::TextAnnotation::InPlace);
    original->setInplaceIntent(Okular::TextAnnotation::TypeWriter);
    original->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.3, 0.3));
    original->setContents(QStringLiteral("cross-document clipboard"));

    auto *originalInk = new Okular::InkAnnotation();
    originalInk->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.3, 0.3));
    originalInk->setInkPaths({{Okular::NormalizedPoint(0.1, 0.1), Okular::NormalizedPoint(0.2, 0.25), Okular::NormalizedPoint(0.3, 0.3)}});

    AnnotationPopup copyPopup(m_document, AnnotationPopup::SingleAnnotationMode);
    copyPopup.addAnnotation(original, 0);
    copyPopup.addAnnotation(originalInk, 0);
    copyPopup.doCopyAnnotations();
    delete original;
    delete originalInk;

    Okular::Document destination(nullptr);
    const QString destinationFile = QStringLiteral(KDESRCDIR "data/file2.pdf");
    const QMimeType destinationMime = QMimeDatabase().mimeTypeForFile(destinationFile);
    QCOMPARE(destination.openDocument(destinationFile, QUrl(), destinationMime), Okular::Document::OpenSuccess);

    AnnotationPopup pastePopup(&destination, AnnotationPopup::SingleAnnotationMode);
    const Okular::NormalizedPoint target(0.65, 0.55);
    const QList<Okular::Annotation *> pasted = pastePopup.pasteAnnotationToPage(0, &target);
    QCOMPARE(pasted.size(), 2);

    const Okular::Annotation *pastedText = nullptr;
    const Okular::InkAnnotation *pastedInk = nullptr;
    for (const Okular::Annotation *annotation : pasted) {
        if (annotation->subType() == Okular::Annotation::AText) {
            pastedText = annotation;
        } else if (annotation->subType() == Okular::Annotation::AInk) {
            pastedInk = static_cast<const Okular::InkAnnotation *>(annotation);
        }
    }
    QVERIFY(pastedText);
    QCOMPARE(pastedText->contents(), QStringLiteral("cross-document clipboard"));
    QVERIFY(pastedInk);

    const Okular::NormalizedRect bounds = pastedText->boundingRectangle();
    QVERIFY(std::abs((bounds.left + bounds.right) / 2.0 - target.x) < 1e-9);
    QVERIFY(std::abs((bounds.top + bounds.bottom) / 2.0 - target.y) < 1e-9);
    QVERIFY(std::abs(bounds.width() * destination.page(0)->width() - 0.2 * m_document->page(0)->width()) < 1e-8);
    QVERIFY(std::abs(bounds.height() * destination.page(0)->height() - 0.2 * m_document->page(0)->height()) < 1e-8);

    const auto sourcePath = QList<Okular::NormalizedPoint>{Okular::NormalizedPoint(0.1, 0.1), Okular::NormalizedPoint(0.2, 0.25), Okular::NormalizedPoint(0.3, 0.3)};
    const QList<Okular::NormalizedPoint> pastedPath = pastedInk->inkPaths().constFirst();
    QVERIFY(std::abs((pastedPath.constLast().x - pastedPath.constFirst().x) * destination.page(0)->width()
                     - (sourcePath.constLast().x - sourcePath.constFirst().x) * m_document->page(0)->width())
            < 1e-8);
    QVERIFY(std::abs((pastedPath.constLast().y - pastedPath.constFirst().y) * destination.page(0)->height()
                     - (sourcePath.constLast().y - sourcePath.constFirst().y) * m_document->page(0)->height())
            < 1e-8);
}

void AnnotationClipboardTest::testCopyPastePreservesInkAppearance()
{
    const QByteArray stream("q\n0 0 0 rg\n0 0 m\n10 0 l\n10 5 l\nf\nQ\n");
    const QRectF streamBounds(0, 0, 12.5, 7.25);

    auto *originalInk = new Okular::InkAnnotation();
    originalInk->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.3, 0.3));
    originalInk->setInkPaths({{Okular::NormalizedPoint(0.1, 0.1), Okular::NormalizedPoint(0.2, 0.25), Okular::NormalizedPoint(0.3, 0.3)}});
    originalInk->setSessionPressures({{0.25, 0.5, 1.0}}, 2.0);
    originalInk->setAppearanceStream(stream, streamBounds);

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    popup.addAnnotation(originalInk, 0);
    popup.doCopyAnnotations();
    delete originalInk;

    const QList<Okular::Annotation *> pasted = popup.pasteAnnotationToPage(0);
    QCOMPARE(pasted.size(), 1);
    QCOMPARE(pasted.constFirst()->subType(), Okular::Annotation::AInk);
    const auto *pastedInk = static_cast<const Okular::InkAnnotation *>(pasted.constFirst());
    QCOMPARE(pastedInk->appearanceStream(), stream);
    QCOMPARE(pastedInk->appearanceBoundingBox(), streamBounds);
    QCOMPARE(pastedInk->sessionPressures().size(), 1);
    QCOMPARE(pastedInk->sessionPressures().constFirst().size(), 3);
}

void AnnotationClipboardTest::testCopyPasteLegacyClipboard()
{
    Okular::TextAnnotation original;
    original.setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.3, 0.3));
    original.setContents(QStringLiteral("legacy clipboard"));

    QDomDocument document(QStringLiteral("okular-annotations"));
    QDomElement root = document.createElement(QStringLiteral("annotations"));
    root.setAttribute(QStringLiteral("version"), 1);
    document.appendChild(root);
    QDomElement annotationElement = document.createElement(QStringLiteral("annotation"));
    Okular::AnnotationUtils::storeAnnotation(&original, annotationElement, document);
    root.appendChild(annotationElement);

    auto *mimeData = new QMimeData();
    mimeData->setData(QLatin1String(AnnotationPopup::annotationClipboardMimeType), document.toByteArray());
    QApplication::clipboard()->setMimeData(mimeData);

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    const QList<Okular::Annotation *> pasted = popup.pasteAnnotationToPage(0);
    QCOMPARE(pasted.size(), 1);
    QCOMPARE(pasted.constFirst()->contents(), QStringLiteral("legacy clipboard"));
}

void AnnotationClipboardTest::testCopyPasteWrongVersion()
{
    // Build clipboard data with an unsupported version
    Okular::TextAnnotation ta;
    ta.setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.5, 0.5));
    ta.setContents(QStringLiteral("should not be pasted"));

    QDomDocument document(QStringLiteral("okular-annotations"));
    QDomElement root = document.createElement(QStringLiteral("annotations"));
    root.setAttribute(QStringLiteral("version"), AnnotationPopup::annotationClipboardFormatVersion + 1);
    document.appendChild(root);
    QDomElement annotationElement = document.createElement(QStringLiteral("annotation"));
    Okular::AnnotationUtils::storeAnnotation(&ta, annotationElement, document);
    root.appendChild(annotationElement);

    auto *mimeData = new QMimeData();
    mimeData->setData(QLatin1String(AnnotationPopup::annotationClipboardMimeType), document.toByteArray());
    QApplication::clipboard()->setMimeData(mimeData);

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    popup.pasteAnnotationToPage(0);

    // Version mismatch → nothing should have been pasted
    QCOMPARE(m_document->page(0)->annotations().size(), 0);
}

void AnnotationClipboardTest::testClipboardMimetype()
{
    Okular::TextAnnotation *ta = new Okular::TextAnnotation();
    ta->setTextType(Okular::TextAnnotation::InPlace);
    ta->setBoundingRectangle(Okular::NormalizedRect(0.1, 0.1, 0.5, 0.5));
    ta->setContents(QStringLiteral("annot contents"));

    AnnotationPopup popup(m_document, AnnotationPopup::SingleAnnotationMode);
    popup.addAnnotation(ta, 0);
    popup.doCopyAnnotation({ta, 0});

    const QMimeData *clipData = QApplication::clipboard()->mimeData();
    QVERIFY(clipData && clipData->hasFormat(QLatin1String(AnnotationPopup::annotationClipboardMimeType)));

    delete ta;
}

QTEST_MAIN(AnnotationClipboardTest)
#include "annotationclipboardtest.moc"
