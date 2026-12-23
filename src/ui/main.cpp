// SPDX-License-Identifier: MIT
/// @file main.cpp
/// @brief Entry point of the tray application.
#include "ui/FirstRunWizard.h"
#include "ui/MainWindow.h"

#include "core/Logger.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMessageBox>
#include <unistd.h>

using namespace aam;

int main(int argc, char** argv) {
    QApplication application(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("AI Agent Manager"));
    QCoreApplication::setApplicationVersion(QStringLiteral(AAM_VERSION));
    QGuiApplication::setDesktopFileName(QStringLiteral("ai-agent-manager"));
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("System tray manager for AI agents."));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption tray(QStringLiteral("tray"), QStringLiteral("Start in the notification area, without opening the window."));
    const QCommandLineOption page(QStringLiteral("page"), QStringLiteral("Open the given page (dashboard, agents, sessions, ...)."), QStringLiteral("id"));
    const QCommandLineOption debug(QStringLiteral("debug"), QStringLiteral("Write detailed messages on the error output and in the log."));
    parser.addOptions({tray, page, debug});
    parser.process(application);

    const Paths paths = Paths::forCurrentUser();
    // A single instance per user and per configuration: a second launch shows the first one.
    const QString server = QStringLiteral("ai-agent-manager-%1-%2").arg(getuid()).arg(qHash(paths.config, 0), 0, 16);
    QLocalSocket socket;
    socket.connectToServer(server);
    if (socket.waitForConnected(500)) {
        socket.write(parser.isSet(tray) ? "tray\n" : ("show " + parser.value(page) + '\n').toUtf8());
        socket.waitForBytesWritten(1000);
        return 0;
    }

    const bool verbose = parser.isSet(debug) || qEnvironmentVariableIntValue("AAM_DEBUG") > 0;
    Logger::instance().open(paths.logFile(), verbose ? Logger::Level::Debug : Logger::Level::Info);
    Logger::instance().captureQtMessages();
    logDebug("ui", QCoreApplication::applicationVersion() + " on " + QGuiApplication::platformName());
    const auto context = AppContext::create(paths);
    if (!context) {
        QMessageBox::critical(nullptr, QStringLiteral("AI Agent Manager"), context.error().describe());
        return 1;
    }

    MainWindow window(*context);
    QLocalServer::removeServer(server);
    QLocalServer listener;
    listener.setSocketOptions(QLocalServer::UserAccessOption);
    if (!listener.listen(server))
        logWarning("ui", "Single instance server: " + listener.errorString());
    QObject::connect(&listener, &QLocalServer::newConnection, &window, [&] {
        QLocalSocket* client = listener.nextPendingConnection();
        QObject::connect(client, &QLocalSocket::readyRead, &window, [&window, client] {
            const QString message = QString::fromUtf8(client->readLine(200)).trimmed();
            client->deleteLater();
            if (!message.startsWith(QStringLiteral("show")))
                return;
            window.present();
            if (const QString id = message.section(u' ', 1); !id.isEmpty())
                window.navigate(id);
        });
    });

    if ((*context)->settings.profile.isEmpty()) {
        window.present();
        FirstRunWizard wizard(window);
        wizard.exec();
        window.start();
    } else {
        const bool hidden = window.hasTray() && (parser.isSet(tray) || ((*context)->settings.startMinimized && !parser.isSet(page)));
        if (!hidden) {
            window.present();
            if (parser.isSet(page))
                window.navigate(parser.value(page));
        }
        window.start();
    }
    return QApplication::exec();
}
