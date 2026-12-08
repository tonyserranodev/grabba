#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickStyle>
#include <QTextStream>
#include <QUrl>

#ifdef Q_OS_WIN
#include <cstdio>
#include <windows.h>
#endif

#include "backend.h"
#include "cli.h"
#include "settings.h"
#include "theme.h"
#include "translator.h"

namespace {
constexpr char kVersion[] = "0.1.0";

#ifdef Q_OS_WIN
// A GUI-subsystem exe has no console of its own. Attach to the parent terminal
// so --help and download output are visible, but leave redirected files and
// pipes alone so `grabba.exe <url> --json > out.json` still writes the file.
void attachConsoleIfNeeded(int argc)
{
    if (argc <= 1)
        return;

    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    const DWORD outType = out ? GetFileType(out) : FILE_TYPE_UNKNOWN;
    const DWORD errType = err ? GetFileType(err) : FILE_TYPE_UNKNOWN;
    const bool outRedirected = outType == FILE_TYPE_DISK || outType == FILE_TYPE_PIPE;
    const bool errRedirected = errType == FILE_TYPE_DISK || errType == FILE_TYPE_PIPE;
    if (outRedirected && errRedirected)
        return;
    if (!GetConsoleWindow() && !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    if (!outRedirected)
        std::freopen("CONOUT$", "w", stdout);
    if (!errRedirected)
        std::freopen("CONOUT$", "w", stderr);
}
#endif
} // namespace

int main(int argc, char *argv[])
{
#ifdef Q_OS_WIN
    attachConsoleIfNeeded(argc);
#endif

    // Help, version and usage errors need no application (and must print
    // nothing extra), so the grammar is parsed before QGuiApplication exists.
    const CliOptions options = parseCli(argc, argv);
    if (!options.error.isEmpty()) {
        QTextStream err(stderr);
        err << "grabba: " << options.error << '\n';
        err.flush();
        printHelp(stderr);
        return 2;
    }

    switch (options.mode) {
    case CliOptions::Help:
        printHelp();
        return 0;
    case CliOptions::Version:
        QTextStream(stdout) << "grabba " << kVersion << '\n';
        return 0;
    case CliOptions::SkillInstall:
        return installSkill();
    case CliOptions::Download:
        qputenv("QT_QPA_PLATFORM", "offscreen");
        break;
    case CliOptions::Gui:
        break;
    }

    QGuiApplication app(argc, argv);
    app.setApplicationName("grabba");
    app.setApplicationVersion(kVersion);
    app.setDesktopFileName("grabba");

    if (options.mode == CliOptions::Download)
        return runDownload(options);

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;

    QObject::connect(&backend, &Backend::destinationChanged, &backend, [&backend] {
        Settings::setDestination(backend.destination());
    });

    // Lets QML bindings refer to Backend.Downloading and friends.
    qmlRegisterUncreatableType<Backend>("Grabba", 1, 0, "Backend", "Enums only");

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    if (!options.url.isEmpty()) {
        backend.setUrl(options.url);
        backend.resolve();
    }

    return app.exec();
}
