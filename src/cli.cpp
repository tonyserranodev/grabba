#include "cli.h"

#include "backend.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QTextStream>
#include <QTimer>

#include <cstdio>

namespace {
void reportError(const QString &message)
{
    QTextStream err(stderr);
    err << "grabba: " << message << '\n';
}
} // namespace

CliOptions parseCli(int argc, char *argv[])
{
    CliOptions options;
    if (argc <= 1)
        return options;

    const QString first = QString::fromLocal8Bit(argv[1]);

    if (first == QStringLiteral("-h") || first == QStringLiteral("--help")) {
        if (argc != 2) {
            options.error = QStringLiteral("--help takes no arguments.");
            return options;
        }
        options.mode = CliOptions::Help;
        return options;
    }
    if (first == QStringLiteral("-v") || first == QStringLiteral("--version")) {
        if (argc != 2) {
            options.error = QStringLiteral("--version takes no arguments.");
            return options;
        }
        options.mode = CliOptions::Version;
        return options;
    }
    if (first == QStringLiteral("skill")) {
        if (argc != 3 || QString::fromLocal8Bit(argv[2]) != QStringLiteral("install")) {
            options.error = QStringLiteral("Use 'grabba skill install'.");
            return options;
        }
        options.mode = CliOptions::SkillInstall;
        return options;
    }
    if (first == QStringLiteral("open")) {
        if (argc > 3) {
            options.error = QStringLiteral("open takes at most one URL.");
            return options;
        }
        options.mode = CliOptions::Gui;
        if (argc == 3)
            options.url = QString::fromLocal8Bit(argv[2]);
        return options;
    }
    if (first.startsWith(QLatin1Char('-'))) {
        options.error = QStringLiteral("Unknown option: ") + first;
        return options;
    }

    options.mode = CliOptions::Download;
    options.url = first;
    for (int i = 2; i < argc; ++i) {
        const QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg == QStringLiteral("--json")) {
            options.json = true;
        } else if (arg == QStringLiteral("--name")) {
            if (i + 1 >= argc) {
                options.error = QStringLiteral("--name needs a value.");
                return options;
            }
            options.name = QString::fromLocal8Bit(argv[++i]);
        } else if (arg.startsWith(QLatin1Char('-'))) {
            options.error = QStringLiteral("Unknown option: ") + arg;
            return options;
        } else {
            options.error = QStringLiteral("Unexpected argument: ") + arg;
            return options;
        }
    }
    return options;
}

void printHelp()
{
    QTextStream out(stdout);
    out << "Download a YouTube link at the best quality into ~/Samples.\n"
           "\n"
           "Usage:\n"
           "  grabba <url> [--name NAME] [--json]   download headlessly\n"
           "  grabba open [url]                     open the window, optionally filled in\n"
           "  grabba skill install                  install the bundled agent skill\n"
           "  grabba --help                         show this help\n"
           "  grabba --version                      show the version\n"
           "\n"
           "Options:\n"
           "  --name NAME   file name to save (without extension); defaults to the title\n"
           "  --json        print {\"path\":...,\"title\":...,\"name\":...} instead of the path\n"
           "  -h, --help    show this help\n"
           "  -v, --version show the version\n";
}

int installSkill()
{
    QFile source(QStringLiteral(":/skill/SKILL.md"));
    if (!source.open(QIODevice::ReadOnly)) {
        reportError(QStringLiteral("Could not read the bundled skill."));
        return 1;
    }
    const QByteArray contents = source.readAll();
    source.close();

    const QString directory = QDir::homePath() + QStringLiteral("/.agents/skills/grabba");
    if (!QDir().mkpath(directory)) {
        reportError(QStringLiteral("Could not create the skill directory."));
        return 1;
    }

    QFile target(directory + QStringLiteral("/SKILL.md"));
    if (!target.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
        target.write(contents) != static_cast<qint64>(contents.size())) {
        reportError(QStringLiteral("Could not write the skill file."));
        return 1;
    }
    target.close();

    QTextStream out(stdout);
    out << "Installed " << target.fileName() << '\n';
    return 0;
}

int runDownload(const CliOptions &options)
{
    Backend backend;
    backend.setUrl(options.url);
    if (!options.name.isEmpty())
        backend.setFileName(options.name);

    QEventLoop loop;
    bool done = false;
    int result = 1;

    // Only the first terminal signal wins: resolve(false) and finished(false)
    // can race when a synchronous download error follows a resolve, and a
    // double quit would make the outcome depend on which one landed last.
    const auto quit = [&](int code) {
        if (done)
            return;
        done = true;
        result = code;
        loop.quit();
    };

    QObject::connect(&backend, &Backend::resolved, &backend, [&](bool ok) {
        if (ok)
            backend.download();
        else
            quit(1);
    });
    QObject::connect(&backend, &Backend::finished, &backend, [&](bool ok) {
        quit(ok ? 0 : 1);
    });

    // Resolve from a zero-timer so the event loop is already running when its
    // signals arrive. A bad URL fails synchronously inside resolve().
    QTimer::singleShot(0, &backend, [&backend] { backend.resolve(); });
    loop.exec();

    if (result != 0) {
        reportError(backend.errorMessage());
        return 1;
    }

    QJsonObject object;
    object.insert(QStringLiteral("path"), backend.outputPath());
    object.insert(QStringLiteral("title"), backend.title());
    object.insert(QStringLiteral("name"), backend.fileName());

    const QByteArray output = options.json
        ? QJsonDocument(object).toJson(QJsonDocument::Compact)
        : backend.outputPath().toUtf8();
    std::fwrite(output.constData(), 1, output.size(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
    return 0;
}
