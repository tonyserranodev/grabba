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

    void resolveSetsTitleAndSuggestedName()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "echo 'My Video'\n"), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache");
        backend.setUrl("https://youtu.be/abc");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Ready);
        QCOMPARE(backend.title(), QString("My Video"));
        QCOMPARE(backend.fileName(), QString("My Video"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toBool(), true);
    }

    void resolveKeepsAnEditedName()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "echo 'My Video'\n"), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache");
        backend.setUrl("https://youtu.be/abc");
        backend.setFileName("Mine");
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Ready);
        QCOMPARE(backend.fileName(), QString("Mine"));
    }

    void resolveReportsAFailure()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "echo 'ERROR: Video unavailable' >&2\nexit 1\n"), "/bin/true",
                        dir.path() + "/out", dir.path() + "/cache");
        backend.setUrl("https://youtu.be/abc");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("Video unavailable"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toBool(), false);
    }

    void resolveTimesOut()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "sleep 5\n"), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache", 100);
        backend.setUrl("https://youtu.be/abc");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("took too long"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toBool(), false);
    }

    void resolveRejectsTextThatIsNotALink()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "echo 'My Video'\n"), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache");
        backend.setUrl("not a link");
        backend.resolve();
        QCOMPARE(backend.status(), Backend::Error);
    }

    void resolveReportsMissingYtdlp()
    {
        QTemporaryDir dir;
        Backend backend("/nonexistent/yt-dlp", "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        backend.setUrl("https://youtu.be/abc");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("could not be started"));
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toBool(), false);
    }

    void resolveAfterTimeoutUsesTheNewUrl()
    {
        QTemporaryDir dir;
        const QByteArray script = "case \"$*\" in *first*) sleep 5;; *) echo 'Second Title';; esac\n";
        Backend backend(fakeYtdlp(dir, script), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache", 100);
        backend.setUrl("https://youtu.be/first");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("took too long"));

        backend.setUrl("https://youtu.be/second");
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Ready);
        QCOMPARE(backend.title(), QString("Second Title"));
        QCOMPARE(spy.count(), 2);
        QCOMPARE(spy.at(0).first().toBool(), false);
        QCOMPARE(spy.at(1).first().toBool(), true);
    }

    void resolveRetryFromResolvedSlotUsesTheNewUrl()
    {
        QTemporaryDir dir;
        const QByteArray script = "case \"$*\" in *first*) sleep 5;; *) echo 'Second Title';; esac\n";
        int retries = 0;
        Backend backend(fakeYtdlp(dir, script), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache", 100);
        backend.setUrl("https://youtu.be/first");
        QSignalSpy spy(&backend, &Backend::resolved);
        connect(&backend, &Backend::resolved, &backend, [&backend, &retries](bool ok) {
            if (!ok && retries++ == 0) {
                backend.setUrl("https://youtu.be/second");
                backend.resolve();
            }
        });
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Ready);
        QCOMPARE(backend.title(), QString("Second Title"));
        QCOMPARE(spy.count(), 2);
    }

    void parseTitleTakesTheFirstNonEmptyLine()
    {
        QCOMPARE(Backend::parseTitle("\n  My Video \nsecond\n"), QString("My Video"));
        QCOMPARE(Backend::parseTitle("\n\n"), QString());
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
    static QString fakeYtdlp(const QTemporaryDir &dir, const QByteArray &body)
    {
        const QString path = dir.filePath("yt-dlp");
        writeFile(path, "#!/bin/sh\n" + body, true);
        return path;
    }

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
