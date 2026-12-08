#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSettings>
#include <QStringList>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "backend.h"
#include "settings.h"
#include "theme.h"
#include "translator.h"

class GrabbaTests : public QObject {
    Q_OBJECT
    QTemporaryDir m_config;

private slots:
    void initTestCase()
    {
        // Keep every default Backend away from the developer's real settings.
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_config.path());
    }

    void backendConstructs()
    {
        Backend backend;
        QVERIFY(backend.status() == Backend::Empty);
    }

    void formatDefaultsToAudioWav()
    {
        Backend backend;
        QCOMPARE(backend.format(), QStringLiteral("audio-wav"));
    }

    void formatNotifiesWhenChanged()
    {
        Backend backend;
        QSignalSpy spy(&backend, &Backend::formatChanged);
        backend.setFormat(QStringLiteral("audio-flac"));
        QCOMPARE(backend.format(), QStringLiteral("audio-flac"));
        QCOMPARE(spy.count(), 1);
        backend.setFormat(QStringLiteral("audio-flac"));
        QCOMPARE(backend.format(), QStringLiteral("audio-flac"));
        QCOMPARE(spy.count(), 1);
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
        const QStringList args = Backend::downloadArguments("https://youtu.be/abc", "My Video",
                                                            "/tmp/cache", "video-best");
        QCOMPARE(args.mid(0, 4), QStringList({"--newline", "--no-playlist", "--no-warnings", "-f"}));
        QCOMPARE(args.at(4), QString("bestvideo*+bestaudio/best"));
        QVERIFY(!args.contains("--merge-output-format"));
        QCOMPARE(args.at(args.indexOf("-o") + 1), QString("/tmp/cache/My Video.%(ext)s"));
        QCOMPARE(args.mid(args.size() - 2), QStringList({"--", "https://youtu.be/abc"}));

        const QStringList percent = Backend::downloadArguments("https://youtu.be/abc", "100%",
                                                               "/tmp/cache", "video-best");
        QCOMPARE(percent.at(percent.indexOf("-o") + 1), QString("/tmp/cache/100%%.%(ext)s"));
    }

    void downloadArgumentsFollowTheFormat()
    {
        const QString url = "https://youtu.be/abc";
        const QString name = "My Video";
        const QString cache = "/tmp/cache";
        const QString progress = "download:grabba:%(progress.downloaded_bytes)s/"
                                 "%(progress.total_bytes_estimate)s/%(progress.speed)s/%(progress.eta)s";

        const auto expected = [&](const QString &selector, const QStringList &extra = {}) {
            QStringList args = {"--newline", "--no-playlist", "--no-warnings", "-f", selector};
            args << extra << "--progress-template" << progress << "-o"
                 << cache + "/" + name + ".%(ext)s" << "--" << url;
            return args;
        };

        QCOMPARE(Backend::downloadArguments(url, name, cache, "audio-wav"),
                 expected("bestaudio/best", {"-x", "--audio-format", "wav"}));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "audio-flac"),
                 expected("bestaudio/best", {"-x", "--audio-format", "flac"}));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-best"),
                 expected("bestvideo*+bestaudio/best"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-2160p"),
                 expected("bestvideo*[height<=2160]+bestaudio/best[height<=2160]"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-1440p"),
                 expected("bestvideo*[height<=1440]+bestaudio/best[height<=1440]"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-1080p"),
                 expected("bestvideo*[height<=1080]+bestaudio/best[height<=1080]"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-720p"),
                 expected("bestvideo*[height<=720]+bestaudio/best[height<=720]"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "video-480p"),
                 expected("bestvideo*[height<=480]+bestaudio/best[height<=480]"));
        QCOMPARE(Backend::downloadArguments(url, name, cache, "nonsense"),
                 Backend::downloadArguments(url, name, cache, "video-best"));
        QVERIFY(!Backend::downloadArguments(url, name, cache, "audio-wav")
                     .contains("--merge-output-format"));
    }

    void findBundledFindsAnExecutableBesideTheApp()
    {
        QTemporaryDir dir;
        const QString ytdlp = dir.filePath("yt-dlp");
        QVERIFY(writeFile(ytdlp, "#!/bin/sh\nexit 0\n", true));
        QCOMPARE(Backend::findBundled(dir.path(), "yt-dlp"), ytdlp);
        QCOMPARE(Backend::findBundled(dir.path(), "ffmpeg"), QString());
    }

    void downloadArgumentsAddFfmpegLocation()
    {
        const QString url = "https://youtu.be/abc";
        const QStringList args =
            Backend::downloadArguments(url, "My Video", "/tmp/cache", "audio-wav", "/app/ffmpeg");
        const int at = args.indexOf("--ffmpeg-location");
        QVERIFY(at >= 0);
        QCOMPARE(args.at(at + 1), QString("/app/ffmpeg"));
        QCOMPARE(args.mid(args.size() - 2), QStringList({"--", url}));

        QVERIFY(!Backend::downloadArguments(url, "My Video", "/tmp/cache", "audio-wav")
                     .contains("--ffmpeg-location"));
    }

    void updateYtdlpReportsUpToDate()
    {
        QTemporaryDir dir;
        const QString fake = fakeYtdlp(dir,
            "case \"$*\" in *-U*) echo 'yt-dlp is up to date (2026.12.01)'; exit 0;; esac\n"
            "exit 1\n");
        Backend backend(fake, "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        QSignalSpy spy(&backend, &Backend::updatingChanged);
        backend.updateYtdlp();
        QTRY_VERIFY(!backend.updating());
        QVERIFY(backend.updateMessage().contains("up to date"));
        QVERIFY(spy.count() >= 2);
    }

    void updateYtdlpReportsAnUpdate()
    {
        QTemporaryDir dir;
        const QString fake = fakeYtdlp(dir,
            "case \"$*\" in *-U*) echo 'Updated yt-dlp to version 2026.12.02'; exit 0;; esac\n"
            "exit 1\n");
        Backend backend(fake, "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        backend.updateYtdlp();
        QTRY_VERIFY(!backend.updating());
        QVERIFY(backend.updateMessage().contains("Updated yt-dlp"));
    }

    void updateYtdlpReportsFailure()
    {
        QTemporaryDir dir;
        const QString fake = fakeYtdlp(dir,
            "case \"$*\" in *-U*) echo 'ERROR: unable to update'; exit 1;; esac\n"
            "exit 1\n");
        Backend backend(fake, "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        backend.updateYtdlp();
        QTRY_VERIFY(!backend.updating());
        QVERIFY(backend.updateMessage().contains("unable to update"));
    }

    void updateYtdlpIsRefusedWhileDownloading()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeDownloader(dir, "sleep 5\n"), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);
        backend.updateYtdlp();
        QVERIFY(!backend.updating());
        QVERIFY(backend.updateMessage().isEmpty());
        backend.cancel();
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

    void downloadMovesTheFileIntoTheDestination()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        QSignalSpy spy(&backend, &Backend::finished);
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QCOMPARE(backend.outputPath(), out + "/My Video.mp4");
        QCOMPARE(readFile(out + "/My Video.mp4"), QByteArray("video-bytes"));
        QVERIFY(!QDir(dir.path() + "/cache").exists() || QDir(dir.path() + "/cache").isEmpty());
        QCOMPARE(spy.first().first().toBool(), true);
    }

    void downloadCreatesTheDestinationDirectory()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/fresh/out";
        QVERIFY(!QDir(out).exists());
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QCOMPARE(readFile(out + "/My Video.mp4"), QByteArray("video-bytes"));
    }

    void downloadFailsEarlyWhenTheDestinationCannotBeCreated()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + "/blocked", "not a directory"));
        const QString out = dir.path() + "/blocked/out";
        Backend backend(fakeDownloader(dir, "touch '" + dir.path().toUtf8() + "/ran'\n"), "/bin/true",
                        out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("destination", Qt::CaseInsensitive));
        QVERIFY(!QFile::exists(dir.path() + "/ran"));
    }

    void settingsDestinationRoundTrips()
    {
        QTemporaryDir config;
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
        QVERIFY(Settings::destination().isEmpty());
        Settings::setDestination("/tmp/My Samples");
        QCOMPARE(Settings::destination(), QString("/tmp/My Samples"));
        Settings::setDestination("/tmp/Other");
        QCOMPARE(Settings::destination(), QString("/tmp/Other"));
    }

    void destinationPrecedenceExplicitThenEnvThenSavedThenDefault()
    {
        QTemporaryDir config;
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
        QTemporaryDir explicitDir;
        QTemporaryDir envDir;
        QTemporaryDir savedDir;

        qunsetenv("GRABBA_DESTINATION");

        // Saved beats the built-in default.
        Settings::setDestination(savedDir.path());
        Backend saved;
        QCOMPARE(saved.destination(), savedDir.path());

        // The environment beats the saved value.
        qputenv("GRABBA_DESTINATION", envDir.path().toUtf8());
        Backend fromEnv;
        QCOMPARE(fromEnv.destination(), envDir.path());

        // An explicit constructor path beats the environment.
        Backend fromArgument({}, {}, explicitDir.path(), config.path() + "/cache");
        QCOMPARE(fromArgument.destination(), explicitDir.path());

        // Nothing set: the historical default.
        qunsetenv("GRABBA_DESTINATION");
        Settings::setDestination(QString());
        Backend fallback;
        QCOMPARE(fallback.destination(), QDir::homePath() + "/Samples");
    }

    void destinationAcceptsAPlainPathAndAFileUrl()
    {
        QTemporaryDir dir;
        Backend backend({}, {}, dir.path() + "/out", dir.path() + "/cache");
        QSignalSpy spy(&backend, &Backend::destinationChanged);

        const QString spaced = dir.path() + "/My Samples/Ünïcode";
        backend.setDestination(spaced);
        QCOMPARE(backend.destination(), spaced);
        QCOMPARE(backend.destinationUrl(), QUrl::fromLocalFile(spaced));
        QCOMPARE(spy.count(), 1);

        backend.setDestination(QUrl::fromLocalFile(spaced).toString());
        QCOMPARE(backend.destination(), spaced);
        QCOMPARE(spy.count(), 1); // same value, no notification

        backend.setDestination(QStringLiteral("C:/Music/Samples"));
        QCOMPARE(backend.destination(), QStringLiteral("C:/Music/Samples"));
        QCOMPARE(spy.count(), 2);
    }

    void destinationPropertyIsWritableLikeQmlAssignsIt()
    {
        // "backend.destination = selectedFolder" in QML goes through the
        // property system. A READ-only property fails with a TypeError and
        // the folder change is silently lost.
        QTemporaryDir dir;
        Backend backend({}, {}, dir.path() + "/out", dir.path() + "/cache");
        const int index = Backend::staticMetaObject.indexOfProperty("destination");
        QVERIFY(index >= 0);
        const QMetaProperty property = Backend::staticMetaObject.property(index);
        QVERIFY(property.isWritable());
        const QString folder = QUrl::fromLocalFile(dir.path() + "/Music").toString();
        QVERIFY(property.write(&backend, QVariant(folder)));
        QCOMPARE(backend.destination(), dir.path() + "/Music");
    }

    void destinationChangeIsIgnoredWhileDownloading()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeDownloader(dir, "sleep 5\n"), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);

        backend.setDestination(dir.path() + "/elsewhere");
        QCOMPARE(backend.destination(), out);
        backend.cancel();
    }

    void changingDestinationRecoversFromADuplicateNameError()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        const QString other = dir.path() + "/other";
        QVERIFY(QDir().mkpath(out));
        QVERIFY(QDir().mkpath(other));
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        QVERIFY(writeFile(out + "/My Video.mp4", "already here"));
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);

        backend.setDestination(other);
        QCOMPARE(backend.status(), Backend::Ready);
        QVERIFY(backend.errorMessage().isEmpty());

        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QVERIFY(QFile::exists(other + "/My Video.mp4"));
    }

    void downloadUsesTheNewDestinationAndRefusesAnExistingName()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeDownloader(dir), "/bin/true", dir.path() + "/start", dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.setDestination(out);
        QVERIFY(writeFile(out + "/My Video.mp4", "already here"));
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("already exists", Qt::CaseInsensitive));
        QCOMPARE(readFile(out + "/My Video.mp4"), QByteArray("already here"));
    }

    void downloadRefusesToReplaceAnExistingFile()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        QVERIFY(writeFile(out + "/My Video.mp4", "keep me"));
        Backend backend(fakeDownloader(dir, "touch '" + dir.path().toUtf8() + "/ran'\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("already exists"));
        QVERIFY(backend.errorMessage().contains(out));
        QCOMPARE(readFile(out + "/My Video.mp4"), QByteArray("keep me"));
        QVERIFY(!QFile::exists(dir.path() + "/ran"));
    }

    void downloadReportsYtdlpFailureAndLeavesNoFile()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'ERROR: disk full' >&2\nexit 1\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("disk full"));
        QVERIFY(QDir(out).isEmpty());
    }

    void downloadNeedsFfmpeg()
    {
        QTemporaryDir dir;
        Backend backend(fakeDownloader(dir), "/nonexistent/ffmpeg", dir.path() + "/out",
                        dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("ffmpeg"));
    }

    void downloadRequiresReady()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        const QString saved = backend.outputPath();

        QSignalSpy spy(&backend, &Backend::finished);
        backend.download(); // Enter after Done must not re-run
        QTest::qWait(100);
        QCOMPARE(backend.status(), Backend::Done);
        QCOMPARE(backend.outputPath(), saved);
        QCOMPARE(spy.count(), 0);
    }

    void downloadRejectsANameWithASeparator()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        Backend backend(fakeDownloader(dir, "touch '" + dir.path().toUtf8() + "/ran'\n"), "/bin/true",
                        out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("AC/DC");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("separator"));
        QVERIFY(!QFile::exists(dir.path() + "/ran"));
        QVERIFY(!QDir(out).exists());
        QVERIFY(!QDir(dir.path() + "/cache").exists());
    }

    void downloadRejectsAParentPathName()
    {
        QTemporaryDir dir;
        Backend backend(fakeDownloader(dir), "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("../escaped");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("separator"));
        QVERIFY(!QFile::exists(dir.path() + "/escaped.mp4"));
    }

    void downloadRejectsAnOverlongName()
    {
        QTemporaryDir dir;
        Backend backend(fakeDownloader(dir), "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName(QString(181, 'a'));
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("180"));
    }

    void downloadRejectsAControlCharacterName()
    {
        QTemporaryDir dir;
        Backend backend(fakeDownloader(dir), "/bin/true", dir.path() + "/out", dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("bad\nname");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("control"));
    }

    void fixingTheNameAfterADownloadErrorMakesItDownloadable()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));

        backend.setFileName("bad/name");
        backend.download();
        QCOMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("separator"));
        QVERIFY(!backend.canDownload());

        backend.setFileName("Good Name");
        QCOMPARE(backend.status(), Backend::Ready);
        QVERIFY(backend.canDownload());
        QVERIFY(backend.errorMessage().isEmpty());

        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QCOMPARE(backend.outputPath(), out + "/Good Name.mp4");
        QCOMPARE(readFile(out + "/Good Name.mp4"), QByteArray("video-bytes"));
    }

    void downloadPercentNameWritesTheLiteralFile()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        Backend backend(fakeDownloader(dir), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("100%");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QCOMPARE(backend.outputPath(), out + "/100%.mp4");
        QCOMPARE(readFile(out + "/100%.mp4"), QByteArray("video-bytes"));
    }

    void audioDownloadLandsAsWavWithoutReplacing()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "webm=$(printf '%s' \"$out\" | sed 's/%(ext)s/webm/')\n"
            "wav=$(printf '%s' \"$out\" | sed 's/%(ext)s/wav/')\n"
            "echo '[download] Destination: My Video.webm'\n"
            "printf 'webm-bytes' > \"$webm\"\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "printf 'wav-bytes' > \"$wav\"\n"
            "rm -f \"$webm\"\n"
            "echo 'grabba:11/11/0/0'\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        QCOMPARE(backend.format(), QStringLiteral("audio-wav"));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);
        QCOMPARE(backend.outputPath(), out + "/My Video.wav");
        QCOMPARE(readFile(out + "/My Video.wav"), QByteArray("wav-bytes"));
        QVERIFY(!QFile::exists(out + "/My Video.webm"));
        QVERIFY(!QDir(dir.path() + "/cache").exists() ||
                QDir(dir.path() + "/cache").isEmpty());

        // A target with the same base name but another extension still counts
        // as taken, so an audio download never overwrites it.
        QVERIFY(writeFile(out + "/My Video.flac", "keep me"));
        Backend second(fakeYtdlp(dir, "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                      "touch '" + dir.path().toUtf8() + "/ran'\n"),
                       "/bin/true", out, dir.path() + "/cache2");
        QVERIFY(resolveReady(second));
        second.setFileName("My Video");
        second.download();
        QTRY_COMPARE(second.status(), Backend::Error);
        QVERIFY(second.errorMessage().contains("already exists"));
        QCOMPARE(readFile(out + "/My Video.flac"), QByteArray("keep me"));
        QVERIFY(!QFile::exists(dir.path() + "/ran"));
    }

    void findDownloadedFileSkipsPartials()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + "/a.mp4", "0123456789"));
        QVERIFY(writeFile(dir.path() + "/a.part", "012345678901234567890123456789"));
        QVERIFY(writeFile(dir.path() + "/.hidden", "0123456789012345678901234567890123456789"));
        QCOMPARE(Backend::findDownloadedFile(dir.path()), dir.path() + "/a.mp4");
    }

    void moveWithoutReplacingKeepsTheTarget()
    {
        QTemporaryDir dir;
        QVERIFY(writeFile(dir.path() + "/source.mp4", "new"));
        QVERIFY(writeFile(dir.path() + "/target.mp4", "old"));
        QString error;
        QVERIFY(!Backend::moveWithoutReplacing(dir.path() + "/source.mp4", dir.path() + "/target.mp4", &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(readFile(dir.path() + "/target.mp4"), QByteArray("old"));
        QCOMPARE(readFile(dir.path() + "/source.mp4"), QByteArray("new"));
    }

    void parseProgressLineReadsTheTemplate()
    {
        const auto progress = Backend::parseProgressLine("grabba:500/1000/2048/12");
        QVERIFY(progress.valid);
        QCOMPARE(progress.downloaded, 500LL);
        QCOMPARE(progress.total, 1000LL);
        QCOMPARE(progress.speed, 2048.0);
        QCOMPARE(progress.eta, 12);
        QVERIFY(!Backend::parseProgressLine("grabba:500/NA/NA/NA").valid);
        QVERIFY(!Backend::parseProgressLine("download:500/1000/2048/12").valid);
        QVERIFY(!Backend::parseProgressLine("[download] Destination: a.mp4").valid);
    }

    void progressAndSpeedFollowTheRealTemplateShape()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'grabba:500/1000/2048/12'\n"
                                   "sleep 5\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);
        QTRY_COMPARE(backend.progress(), 0.5);
        QCOMPARE(backend.speed(), QString("2.0 KiB/s"));
        QCOMPARE(backend.eta(), QString("0:12"));
        backend.cancel();
        QCOMPARE(backend.status(), Backend::Ready);
    }

    void progressStaysIndeterminateWhenTheTotalIsUnknown()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'grabba:500/NA/NA/NA'\n"
                                   "sleep 5\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);
        QTest::qWait(300);
        QCOMPARE(backend.progress(), 0.0);
        QCOMPARE(backend.speed(), QString());
        QCOMPARE(backend.eta(), QString());
        backend.cancel();
    }

    void progressAndStagesFollowTheFake()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "out=$(printf '%s' \"$out\" | sed 's/%(ext)s/mp4/')\n"
            "echo '[download] Destination: video.f137.mp4'\n"
            "echo 'grabba:50/100/1000/10'\n"
            "echo '[download] Destination: audio.f140.m4a'\n"
            "echo 'grabba:50/50/1000/0'\n"
            "echo '[Merger] Merging formats into \"final.mp4\"'\n"
            "printf 'video-bytes' > \"$out\"\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        QSignalSpy spy(&backend, &Backend::progressChanged);
        backend.download();
        QTRY_COMPARE(backend.stage(), QString("merging"));
        QVERIFY(spy.count() >= 3);
        QCOMPARE(backend.progress(), 1.0);
        QTRY_COMPARE(backend.status(), Backend::Done);
    }

    void audioStageAndExtractAudioAreLabelled()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "wav=$(printf '%s' \"$out\" | sed 's/%(ext)s/wav/')\n"
            "echo '[download] Destination: My Video.webm'\n"
            "echo 'grabba:100/100/1000/0'\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "printf 'wav-bytes' > \"$wav\"\n"
            "echo 'grabba:1/1/0/0'\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFormat(QStringLiteral("audio-wav"));
        backend.setFileName("My Video");

        QVector<QPair<QString, double>> seen;
        connect(&backend, &Backend::progressChanged, &backend, [&backend, &seen] {
            if (!backend.stage().isEmpty())
                seen.append({backend.stage(), backend.progress()});
        });

        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Done);

        QVERIFY(!seen.isEmpty());
        QCOMPARE(seen.first().first, QStringLiteral("audio"));
        bool sawConverting = false;
        for (const auto &entry : seen) {
            if (entry.first == QStringLiteral("converting")) {
                sawConverting = true;
                QCOMPARE(entry.second, 1.0);
            }
        }
        QVERIFY(sawConverting);
        QCOMPARE(backend.stage(), QStringLiteral("converting"));
    }

    void formatChangeMidDownloadDoesNotRelabelTheStage()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QString marker = dir.path() + "/args";
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "printf '%s\\n' \"$*\" > '" + marker.toUtf8() + "'\n"
            "echo '[download] Destination: My Video.webm'\n"
            "sleep 5\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        QCOMPARE(backend.format(), QStringLiteral("audio-wav"));
        backend.setFileName("My Video");
        backend.download();
        QCOMPARE(backend.status(), Backend::Downloading);

        // Before the event loop can deliver the fake's first output, the
        // property changes. The run must keep the format it started with for
        // both its arguments and its stage labels.
        backend.setFormat(QStringLiteral("video-720p"));
        QCOMPARE(backend.format(), QStringLiteral("video-720p"));
        QCOMPARE(backend.downloadFormat(), QStringLiteral("audio-wav"));

        QTRY_VERIFY(!backend.stage().isEmpty());
        QCOMPARE(backend.stage(), QStringLiteral("audio"));

        QTRY_VERIFY(QFile::exists(marker));
        const QByteArray arguments = readFile(marker);
        QVERIFY(arguments.contains("--audio-format wav"));
        // video-best's selector also contains bestaudio/best, so the height
        // cap is the discriminator that cannot pass by accident.
        QVERIFY(!arguments.contains("height<=720"));
        backend.cancel();
    }

    void extractAudioClearsSpeedAndEta()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "echo '[download] Destination: My Video.webm'\n"
            "echo 'grabba:500/1000/2048/12'\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "sleep 5\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.stage(), QStringLiteral("converting"));
        QCOMPARE(backend.progress(), 1.0);
        QCOMPARE(backend.speed(), QString());
        QCOMPARE(backend.eta(), QString());
        backend.cancel();
    }

    void audioProgressLinesStillParse()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'grabba:500/1000/2048/12'\n"
                                   "sleep 5\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFormat(QStringLiteral("audio-wav"));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);
        QTRY_COMPARE(backend.progress(), 0.5);
        QCOMPARE(backend.speed(), QString("2.0 KiB/s"));
        QCOMPARE(backend.eta(), QString("0:12"));
        backend.cancel();
        QCOMPARE(backend.status(), Backend::Ready);
    }

    void aLongMergeIsNotTreatedAsAStall()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "out=$(printf '%s' \"$out\" | sed 's/%(ext)s/mp4/')\n"
            "echo '[Merger] Merging formats into \"final.mp4\"'\n"
            "sleep 0.5\n"
            "printf 'video-bytes' > \"$out\"\n";
        // 100 ms would kill this merge if it reused the network timeout.
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache", 20000, 100);
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE_WITH_TIMEOUT(backend.status(), Backend::Done, 5000);
    }

    void aLongConversionIsNotTreatedAsAStall()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "wav=$(printf '%s' \"$out\" | sed 's/%(ext)s/wav/')\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "sleep 0.5\n"
            "printf 'wav-bytes' > \"$wav\"\n";
        // 100 ms would kill this conversion if it reused the network timeout.
        Backend backend(fakeYtdlp(dir, body), "/bin/true", out, dir.path() + "/cache", 20000, 100);
        QVERIFY(resolveReady(backend));
        backend.setFormat(QStringLiteral("audio-wav"));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE_WITH_TIMEOUT(backend.status(), Backend::Done, 5000);
    }

    void cancelStopsTheDownloadAndCleansUp()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'grabba:1/10/1/9'\nsleep 5\n"),
                        "/bin/true", out, dir.path() + "/cache");
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Downloading);
        backend.cancel();
        QCOMPARE(backend.status(), Backend::Ready);
        QVERIFY(!QDir(dir.path() + "/cache").exists() || QDir(dir.path() + "/cache").isEmpty());
        QVERIFY(QDir(out).isEmpty());
    }

    void cancelDuringResolveEndsEmptyWithNoLateCallback()
    {
        QTemporaryDir dir;
        Backend backend(fakeYtdlp(dir, "sleep 5\necho 'Late Title'\n"), "/bin/true",
                        dir.path() + "/out", dir.path() + "/cache");
        backend.setUrl("https://youtu.be/abc");
        QSignalSpy spy(&backend, &Backend::resolved);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Resolving);
        backend.cancel();
        QCOMPARE(backend.status(), Backend::Empty);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toBool(), false);
        QVERIFY(backend.errorMessage().isEmpty());

        QTest::qWait(300); // the killed process must not report a title later
        QCOMPARE(backend.status(), Backend::Empty);
        QCOMPARE(backend.title(), QString());
        QCOMPARE(spy.count(), 1);
    }

    void newUrlDuringResolveStartsANewResolve()
    {
        QTemporaryDir dir;
        const QByteArray body = "case \"$*\" in *first*) sleep 5;; *) echo 'Second Title';; esac\n";
        Backend backend(fakeYtdlp(dir, body), "/bin/true", dir.path() + "/out",
                        dir.path() + "/cache");
        backend.setUrl("https://youtu.be/first");
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Resolving);

        backend.setUrl("https://youtu.be/second"); // must not be ignored
        QCOMPARE(backend.status(), Backend::Empty);
        backend.resolve();
        QTRY_COMPARE(backend.status(), Backend::Ready);
        QCOMPARE(backend.title(), QString("Second Title"));
    }

    void aSilentDownloadIsKilled()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        Backend backend(fakeYtdlp(dir,
                                   "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
                                   "echo 'grabba:1/10/1/9'\nsleep 5\n"),
                        "/bin/true", out, dir.path() + "/cache", 20000, 100);
        QVERIFY(resolveReady(backend));
        backend.setFileName("My Video");
        backend.download();
        QTRY_COMPARE(backend.status(), Backend::Error);
        QVERIFY(backend.errorMessage().contains("stalled"));
        QVERIFY(QDir(out).isEmpty());
    }

    void formatsSpeedAndEta()
    {
        QCOMPARE(Backend::formatSpeed(0), QString());
        QCOMPARE(Backend::formatSpeed(2048), QString("2.0 KiB/s"));
        QCOMPARE(Backend::formatSpeed(3 * 1024 * 1024), QString("3.0 MiB/s"));
        QCOMPARE(Backend::formatEta(0), QString());
        QCOMPARE(Backend::formatEta(62), QString("1:02"));
        QCOMPARE(Backend::formatEta(3723), QString("1:02:03"));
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

    void cliDownloadsAndPrintsJson()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QVERIFY(QDir().mkpath(out));
        const QString ytdlp = fakeDownloaderWithTitle(dir); // echoes "Cli Video" for --print
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GRABBA_YTDLP", ytdlp);
        env.insert("GRABBA_FFMPEG", "/bin/true");
        env.insert("GRABBA_DESTINATION", out);
        env.insert("GRABBA_CACHE", dir.path() + "/cache");
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationDirPath() + "/../grabba",
                      {"https://youtu.be/abc", "--name", "Cli Name", "--json"});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 0);
        const QJsonObject object = QJsonDocument::fromJson(process.readAllStandardOutput()).object();
        QCOMPARE(object.value("path").toString(), out + "/Cli Name.mp4");
        QCOMPARE(object.value("title").toString(), QString("Cli Video"));
        QCOMPARE(object.value("name").toString(), QString("Cli Name"));
        QVERIFY(QFile::exists(out + "/Cli Name.mp4"));
    }

    void cliFormatFlagsReachTheBackendAndJson()
    {
        // --flac: the fake records the audio conversion and the JSON names it.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--flac", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "flac", marker), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("audio-flac"));
            QCOMPARE(object.value("path").toString(), out + "/Cli Name.flac");
            const QByteArray recorded = readFile(marker);
            QVERIFY(recorded.contains("-x"));
            QVERIFY(recorded.contains("--audio-format flac"));
        }

        // --video 720: the height cap reaches yt-dlp and the JSON names the tier.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--video", "720", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", marker), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("video-720p"));
            QVERIFY(readFile(marker).contains(
                "bestvideo*[height<=720]+bestaudio/best[height<=720]"));
        }

        // The attached form selects the same tier.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--video=720", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", dir.path() + "/ran"), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("video-720p"));
        }

        // A bare --video followed by another option is Best, not a swallowed value.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--video", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", dir.path() + "/ran"), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("video-best"));
        }

        // Bare <url>: audio-wav is the default.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "wav", marker), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("audio-wav"));
            QVERIFY(readFile(marker).contains("--audio-format wav"));
        }

        // --wav is the explicit spelling of the default.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            QVERIFY(QDir().mkpath(out));
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--name", "Cli Name", "--wav", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "wav", dir.path() + "/ran"), out);
            QCOMPARE(result.exitCode, 0);
            const QJsonObject object = QJsonDocument::fromJson(result.output).object();
            QCOMPARE(object.value("format").toString(), QStringLiteral("audio-wav"));
        }
    }

    void cliRejectsBadFormatFlags()
    {
        // An unknown height is a usage error and no download starts.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--video", "999", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", marker), out);
            QCOMPARE(result.exitCode, 2);
            QVERIFY(result.errors.contains("Usage:"));
            QVERIFY(!QFile::exists(marker));
            QVERIFY(!QDir(out).exists());
        }

        // A second format flag conflicts, even when one would be the default.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--flac", "--video", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", marker), out);
            QCOMPARE(result.exitCode, 2);
            QVERIFY(result.errors.contains("Usage:"));
            QVERIFY(!QFile::exists(marker));
            QVERIFY(!QDir(out).exists());
        }

        // --wav and --flac conflict too.
        {
            QTemporaryDir dir;
            const QString out = dir.path() + "/out";
            const QString marker = dir.path() + "/ran";
            const CliResult result = runCli(
                dir, {"https://youtu.be/abc", "--wav", "--flac", "--json"},
                fakeRecordingDownloader(dir, "Cli Video", "mp4", marker), out);
            QCOMPARE(result.exitCode, 2);
            QVERIFY(result.errors.contains("Usage:"));
            QVERIFY(!QFile::exists(marker));
        }
    }

    void cliRejectsAPathAsTheName()
    {
        QTemporaryDir dir;
        const QString out = dir.path() + "/out";
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GRABBA_YTDLP", fakeDownloaderWithTitle(dir));
        env.insert("GRABBA_FFMPEG", "/bin/true");
        env.insert("GRABBA_DESTINATION", out);
        env.insert("GRABBA_CACHE", dir.path() + "/cache");
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationDirPath() + "/../grabba",
                      {"https://youtu.be/abc", "--name", "AC/DC", "--json"});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(process.readAllStandardError().contains("separator"));
        QVERIFY(!QDir(out).exists());
    }

    void cliFailsOnABadLink()
    {
        QTemporaryDir dir;
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GRABBA_YTDLP", fakeYtdlp(dir, "echo 'ERROR: Video unavailable' >&2\nexit 1\n"));
        env.insert("GRABBA_DESTINATION", dir.path() + "/out");
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationDirPath() + "/../grabba",
                      {"https://youtu.be/abc", "--json"});
        QVERIFY(process.waitForFinished(10000));
        QCOMPARE(process.exitCode(), 1);
        QVERIFY(process.readAllStandardError().contains("Video unavailable"));
    }

    void cliHelpAndVersion()
    {
        const QString binary = QCoreApplication::applicationDirPath() + "/../grabba";
        QProcess help;
        help.start(binary, {"--help"});
        QVERIFY(help.waitForFinished(5000));
        QCOMPARE(help.exitCode(), 0);
        const QByteArray helpOutput = help.readAllStandardOutput();
        QVERIFY(helpOutput.contains("grabba <url>"));
        QVERIFY(helpOutput.contains("--video"));
        QVERIFY(helpOutput.contains("--flac"));

        QProcess version;
        version.start(binary, {"--version"});
        QVERIFY(version.waitForFinished(5000));
        QCOMPARE(version.exitCode(), 0);
        QVERIFY(version.readAllStandardOutput().contains("0.1.0"));
    }

private:
    struct CliResult {
        int exitCode = -1;
        QByteArray output;
        QByteArray errors;
    };

    static CliResult runCli(const QTemporaryDir &dir, const QStringList &arguments,
                            const QString &ytdlp, const QString &destination)
    {
        CliResult result;
        QProcess process;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("GRABBA_YTDLP", ytdlp);
        env.insert("GRABBA_FFMPEG", "/bin/true");
        env.insert("GRABBA_DESTINATION", destination);
        env.insert("GRABBA_CACHE", dir.path() + "/cache");
        process.setProcessEnvironment(env);
        process.start(QCoreApplication::applicationDirPath() + "/../grabba", arguments);
        if (!process.waitForFinished(10000))
            return result;
        result.exitCode = process.exitCode();
        result.output = process.readAllStandardOutput();
        result.errors = process.readAllStandardError();
        return result;
    }

    static bool waitForStatus(Backend &backend, Backend::Status status, int timeout = 5000)
    {
        return QTest::qWaitFor([&backend, status] { return backend.status() == status; }, timeout);
    }

    static bool resolveReady(Backend &backend, const QString &url = QStringLiteral("https://youtu.be/abc"))
    {
        backend.setUrl(url);
        backend.resolve();
        return waitForStatus(backend, Backend::Ready);
    }

    static QString fakeYtdlp(const QTemporaryDir &dir, const QByteArray &body)
    {
        const QString path = dir.filePath("yt-dlp");
        writeFile(path, "#!/bin/sh\n" + body, true);
        return path;
    }

    static QString fakeDownloader(const QTemporaryDir &dir, const QByteArray &extra = {})
    {
        const QByteArray body =
            "case \"$*\" in *--print*) echo 'My Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "out=$(printf '%s' \"$out\" | sed 's/%(ext)s/mp4/; s/%%/%/g')\n"
            "printf 'video-bytes' > \"$out\"\n"
            "echo 'grabba:11/11/0/0'\n" + extra;
        return fakeYtdlp(dir, body);
    }

    static QString fakeDownloaderWithTitle(const QTemporaryDir &dir)
    {
        return fakeYtdlp(dir,
            "case \"$*\" in *--print*) echo 'Cli Video'; exit 0;; esac\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "out=$(printf '%s' \"$out\" | sed 's/%(ext)s/mp4/; s/%%/%/g')\n"
            "printf 'video-bytes' > \"$out\"\n"
            "echo 'grabba:11/11/0/0'\n");
    }

    // Records the download invocation in `marker` so a test can assert which
    // yt-dlp arguments the CLI produced.
    static QString fakeRecordingDownloader(const QTemporaryDir &dir, const QByteArray &title,
                                           const QByteArray &extension, const QString &marker)
    {
        return fakeYtdlp(dir,
            "case \"$*\" in *--print*) echo '" + title + "'; exit 0;; esac\n"
            "printf '%s\\n' \"$*\" > '" + marker.toUtf8() + "'\n"
            "out=''\nprev=''\nfor a in \"$@\"; do [ \"$prev\" = '-o' ] && out=\"$a\"; prev=\"$a\"; done\n"
            "out=$(printf '%s' \"$out\" | sed 's/%(ext)s/" + extension + "/; s/%%/%/g')\n"
            "printf 'bytes' > \"$out\"\n"
            "echo 'grabba:11/11/0/0'\n");
    }

    static QByteArray readFile(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return file.readAll();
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
