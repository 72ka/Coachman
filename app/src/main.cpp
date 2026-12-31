// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "Controller.h"
#include "Navigator.h"
#include "ScreenPreview.h"
#include "VoiceStore.h"

#include <sailfishapp.h>

#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLocale>
#include <QQmlContext>
#include <QQuickView>
#include <QScopedPointer>
#include <QTranslator>
#include <qqml.h>

// One engine at a time. The background service runs us with --daemon (no window,
// not suspended by lipstick, so the ~12 s auto-connect keeps reaching for the car).
// Tapping the app icon starts a second copy; it just asks the running one to show
// its window and exits, so there are never two engines fighting over Bluetooth.
static const char *kIpcName = "harbour-coachman.ui";

int main(int argc, char *argv[])
{
    QScopedPointer<QGuiApplication> app(SailfishApp::application(argc, argv));
    app->setOrganizationName(QStringLiteral("org.isaakrichards"));
    app->setApplicationName(QStringLiteral("harbour-coachman"));
    const bool daemon = app->arguments().contains(QStringLiteral("--daemon"));

    // If an instance is already running, hand off to it (show its UI) and quit.
    {
        QLocalSocket probe;
        probe.connectToServer(QString::fromLatin1(kIpcName));
        if (probe.waitForConnected(300)) {
            if (!daemon) {
                probe.write("show\n");
                probe.flush();
                probe.waitForBytesWritten(300);
            }
            return 0;
        }
    }

    QTranslator translator;
    if (translator.load(QLocale(), QStringLiteral("harbour-coachman"), QStringLiteral("-"),
                        SailfishApp::pathTo(QStringLiteral("translations")).toLocalFile()))
        app->installTranslator(&translator);

    qmlRegisterType<ScreenPreview>("harbour.coachman", 1, 0, "ScreenPreview");
    Controller controller;
    ScreenPreview::setScreen(controller.screen());
    VoiceStore voiceStore;

    // The window is created on demand, so the daemon can run headless.
    QScopedPointer<QQuickView> view;
    auto showUi = [&] {
        if (view.isNull()) {
            view.reset(SailfishApp::createView());
            view->rootContext()->setContextProperty(QStringLiteral("coachman"), &controller);
            view->rootContext()->setContextProperty(QStringLiteral("navigator"), controller.navigator());
            view->rootContext()->setContextProperty(QStringLiteral("voiceStore"), &voiceStore);
            view->setSource(SailfishApp::pathToMainQml());
        }
        view->show();
        view->raise();
    };

    // Listen for "show" from later launches.
    QLocalServer::removeServer(QString::fromLatin1(kIpcName));
    QLocalServer server;
    server.listen(QString::fromLatin1(kIpcName));
    QObject::connect(&server, &QLocalServer::newConnection, [&] {
        QLocalSocket *c = server.nextPendingConnection();
        QObject::connect(c, &QLocalSocket::readyRead, [c, &showUi] {
            if (c->readAll().contains("show"))
                showUi();
            c->deleteLater();
        });
    });

    // Daemon keeps running headless; the normal app quits when its window closes.
    app->setQuitOnLastWindowClosed(!daemon);

    // When the foreground app is closed and background mode is on, hand duty back
    // to the service so auto-connect keeps working.
    if (!daemon)
        QObject::connect(app.data(), &QGuiApplication::aboutToQuit, [&controller] {
            if (controller.backgroundService())
                controller.startBackgroundService();
        });

    if (!daemon)
        showUi();
    return app->exec();
}
