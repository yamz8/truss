// truss — a construction scheduler: tasks, dependencies, the critical path,
// baseline against actual, and a three-week look-ahead.

#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QUrl>
#include <cstdio>

#include "backend.h"
#include "cli.h"
#include "ganttview.h"
#include "portalfilepicker.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        arguments << QString::fromLocal8Bit(argv[i]);
    const QString command = arguments.value(1);
    const bool window = command.isEmpty() || command == "open" || (!isCliCommand(command) && !command.startsWith('-'));
    if (command == "--version") {
        puts("truss 0.1.0");
        return 0;
    }
    // Commands print and exit, so they must work without a display.
    if (!window)
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName("truss");
    app.setApplicationVersion("0.1.0");

    // Matches the window to truss.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("truss");
    app.setWindowIcon(QIcon::fromTheme("truss"));

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    if (!window)
        return runCli(arguments);

    QQuickStyle::setStyle("Material");
    qmlRegisterType<GanttView>("Truss", 1, 0, "GanttView");
    qmlRegisterUncreatableType<Backend>("Truss", 1, 0, "Backend", "Use the backend context property");

    Theme theme;
    PortalFilePicker picker;
    Backend backend(&picker);
    const QString file = command == "open" ? arguments.value(2) : command;
    if (!file.isEmpty())
        backend.openPath(file);

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    return app.exec();
}
