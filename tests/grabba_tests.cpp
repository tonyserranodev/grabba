#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

class GrabbaTests : public QObject {
    Q_OBJECT
private slots:
    void backendConstructs()
    {
        Backend backend;
        QVERIFY(backend.status() == Backend::Empty);
    }

    void normalizeUrlFindsTheLinkInPastedText()
    {
        QCOMPARE(Backend::normalizeUrl("  https://youtu.be/abc?t=1 \n"), QString("https://youtu.be/abc?t=1"));
        QCOMPARE(Backend::normalizeUrl("watch this: https://youtu.be/abc)."), QString("https://youtu.be/abc"));
        QCOMPARE(Backend::normalizeUrl("not a link"), QString("not a link"));
    }

    void sanitizeNameRemovesForbiddenCharacters()
    {
        QCOMPARE(Backend::sanitizeName("  AC/DC: Live? <2024>  "), QString("ACDC Live 2024"));
        QCOMPARE(Backend::sanitizeName("a\\b|c*d\"e<f>g"), QString("abcdefg"));
        QCOMPARE(Backend::sanitizeName("...   "), QString("video"));
        QCOMPARE(Backend::sanitizeName("🎬 Video"), QString("🎬 Video"));
    }

    void sanitizeNameCapsAt180BytesWithoutSplittingCharacters()
    {
        QCOMPARE(Backend::sanitizeName(QString(300, 'a')).toUtf8().size(), 180);
        const QString accented = Backend::sanitizeName(QString(200, QChar(0x00E9)));
        QCOMPARE(accented.toUtf8().size(), 180);
        QVERIFY(accented.size() < 200);
    }

    void targetExistsComparesBaseNames()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + "/My Video.mp4", "x"));
        QVERIFY(Backend::targetExists(dir.path(), "My Video"));
        QVERIFY(!Backend::targetExists(dir.path(), "My Video 2"));
    }

    void resolveArgumentsAreExact()
    {
        const QStringList args = Backend::resolveArguments("https://youtu.be/abc");
        QCOMPARE(args, QStringList({"--no-playlist", "--skip-download", "--no-warnings",
                                    "--print", "%(title)s", "--", "https://youtu.be/abc"}));
    }

    void downloadArgumentsAskForBestAndNeverReencode()
    {
        const QStringList args = Backend::downloadArguments("https://youtu.be/abc", "My Video", "/tmp/cache");
        QCOMPARE(args.mid(0, 4), QStringList({"--newline", "--no-playlist", "--no-warnings", "-f"}));
        QCOMPARE(args.at(4), QString("bestvideo*+bestaudio/best"));
        QVERIFY(!args.contains("--merge-output-format"));
        QCOMPARE(args.at(args.indexOf("-o") + 1), QString("/tmp/cache/My Video.%(ext)s"));
        QCOMPARE(args.mid(args.size() - 2), QStringList({"--", "https://youtu.be/abc"}));
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write("accent = \"#112233\"\n");
        colors.close();

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeFollowsHyprlandRounding()
    {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json");
        const QString command = dir.filePath("hyprctl");
        writeFile(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n", true);
        writeFile(response, "{\"int\":0}");

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        writeFile(response, "{\"int\":6}");
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile()
    {
        QTemporaryDir dir;
        writeFile(dir.path() + "/language", "pt-BR\n");
        writeFile(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})");
        writeFile(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

private:
    static bool writeFile(const QString &path, const QByteArray &contents, bool executable = false)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        const bool written = file.write(contents) == contents.size();
        file.close();
        if (!written)
            return false;
        return !executable || QFile::setPermissions(
            path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
};

QTEST_MAIN(GrabbaTests)
#include "grabba_tests.moc"
