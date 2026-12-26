/*
    SPDX-FileCopyrightText: 2002 Wilco Greven <greven@kde.org>
    SPDX-FileCopyrightText: 2003 Christophe Devriese <Christophe.Devriese@student.kuleuven.ac.be>
    SPDX-FileCopyrightText: 2003 Laurent Montel <montel@kde.org>
    SPDX-FileCopyrightText: 2003-2007 Albert Astals Cid <aacid@kde.org>
    SPDX-FileCopyrightText: 2004 Andy Goossens <andygoossens@telenet.be>

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "shell.h"

#include "aboutdata.h"
#include "okular_main.h"
#include "shellutils.h"
#include <KAboutData>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>
#include <KMessageBox>
#include <KWindowSystem>
#include "core/latencylog.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QThread>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QObject>
#include <QStandardPaths>
#include <QStringList>
#include <QTextStream>
#include <QtGlobal>

#define HAVE_STYLE_MANAGER __has_include(<KStyleManager>)
#if HAVE_STYLE_MANAGER
#include <KStyleManager>
#endif

/**
 * Event handler for macOS file opening via QFileOpenEvent.
 * Should not do anything on Windows/Linux as QFileOpenEvent is never fired there.
 */

class FileOpenEventHandler : public QObject
{
    Q_OBJECT
protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        if (event->type() == QEvent::FileOpen) {
            auto *foe = static_cast<QFileOpenEvent *>(event);
            // Find existing Shell window
            const auto widgets = QApplication::topLevelWidgets();
            for (QWidget *widget : widgets) {
                if (Shell *shell = qobject_cast<Shell *>(widget)) {
                    QString serializedOptions = ShellUtils::serializeOptions(false, false, false, false, false, QString(), QString(), QString());
                    shell->openDocument(foe->url(), serializedOptions);
                    shell->raise();
                    shell->activateWindow();
                    return true;
                }
            }
            return false;
        }
        return QObject::eventFilter(obj, event);
    }
};

namespace
{
// Times every event the GUI thread handles, so that whatever blocks it shows up in the latency log.
class LatencyApplication : public QApplication
{
public:
    using QApplication::QApplication;

    bool notify(QObject *receiver, QEvent *event) override
    {
        if (!Okular::LatencyLog::enabled() || QThread::currentThread() != thread()) {
            return QApplication::notify(receiver, event);
        }
        // read these first: the event may delete the receiver
        const char *className = receiver->metaObject()->className();
        const int type = event->type();
        QElapsedTimer timer;
        timer.start();
        const bool result = QApplication::notify(receiver, event);
        if (timer.elapsed() >= 50) {
            Okular::LatencyLog::write("SLOW-EVENT", QStringLiteral("event type %1 for %2 took %3ms").arg(type).arg(QLatin1String(className)).arg(timer.elapsed()));
        }
        return result;
    }
};
}

int main(int argc, char **argv)
{
    QStringList pluginPaths;
    const QString executablePath = QStandardPaths::findExecutable(QString::fromLocal8Bit(argv[0]));
    if (!executablePath.isEmpty()) {
        pluginPaths.append(QFileInfo(executablePath).absolutePath());
    }
    pluginPaths.append(QStringLiteral(CHARTA_PLUGIN_INSTALL_DIR));
    pluginPaths.append(qEnvironmentVariable("QT_PLUGIN_PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts));
    pluginPaths.removeDuplicates();
    qputenv("QT_PLUGIN_PATH", pluginPaths.join(QDir::listSeparator()).toLocal8Bit());

    /**
     * trigger initialisation of proper icon theme
     */
#if KICONTHEMES_VERSION >= QT_VERSION_CHECK(6, 3, 0)
    KIconTheme::initTheme();
#endif

    QCoreApplication::setAttribute(Qt::AA_CompressTabletEvents);

    LatencyApplication app(argc, argv);
    Okular::LatencyLog::start();

    /**
     * Install event filter to handle macOS file opening.
     * This enables double-click and "Open With" on macOS.
     */
    FileOpenEventHandler eventHandler;
    app.installEventFilter(&eventHandler);
    KLocalizedString::setApplicationDomain("charta");

#if HAVE_STYLE_MANAGER
    /**
     * trigger initialisation of proper application style
     */
    KStyleManager::initStyle();
#else
    /**
     * For Windows and macOS: use Breeze if available
     * Of all tested styles that works the best for us
     */
#if defined(Q_OS_MACOS) || defined(Q_OS_WIN)
    QApplication::setStyle(QStringLiteral("breeze"));
#endif
#endif

    KAboutData aboutData = okularAboutData();
    KAboutData::setApplicationData(aboutData);
    // set icon for shells which do not use desktop file metadata
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/branding/charta.svg")));

    KCrash::initialize();

    QCommandLineParser parser;
    // The KDE4 version accepted flags such as -unique with a single dash -> preserve compatibility
    parser.setSingleDashWordOptionMode(QCommandLineParser::ParseAsLongOptions);
    aboutData.setupCommandLine(&parser);

    parser.addOption(QCommandLineOption({QStringLiteral("p"), QStringLiteral("page")}, i18n("Page of the document to be shown"), QStringLiteral("number")));
    parser.addOption(QCommandLineOption({QStringLiteral("presentation")}, i18n("Start the document in presentation mode")));
    parser.addOption(QCommandLineOption({QStringLiteral("print")}, i18n("Start with print dialog")));
    parser.addOption(QCommandLineOption({QStringLiteral("print-and-exit")}, i18n("Start with print dialog and exit after printing")));
    parser.addOption(QCommandLineOption({QStringLiteral("unique")}, i18n("\"Unique instance\" control")));
    parser.addOption(QCommandLineOption({QStringLiteral("noraise")}, i18n("Not raise window")));
    parser.addOption(QCommandLineOption({QStringLiteral("find")}, i18n("Find a string on the text"), QStringLiteral("string")));
    parser.addOption(QCommandLineOption({QStringLiteral("editor-cmd")}, i18n("Sets the external editor command"), QStringLiteral("string")));
    parser.addPositionalArgument(QStringLiteral("urls"), i18n("Documents to open. Specify '-' to read from stdin."));

    parser.process(app);
    aboutData.processCommandLine(&parser);

    // see if we are starting with session management
    if (app.isSessionRestored()) {
        kRestoreMainWindows<Shell>();
    } else {
        // no session.. just start up normally
        QStringList paths;
        for (int i = 0; i < parser.positionalArguments().count(); ++i) {
            paths << parser.positionalArguments().at(i);
        }
        Okular::Status status = Okular::main(paths, ShellUtils::serializeOptions(parser));
        switch (status) {
        case Okular::Error:
            return -1;
        case Okular::AttachedOtherProcess:
            return 0;
        case Okular::Success:
            // Do nothing
            break;
        }
    }

    return app.exec();
}
#include "main.moc"
