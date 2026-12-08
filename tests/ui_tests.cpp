#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

class UiTests : public QObject {
    Q_OBJECT

    static bool invoke(QObject *object, const char *method)
    {
        return QMetaObject::invokeMethod(object, method, Qt::DirectConnection, QGenericArgument());
    }

    static bool activate(QObject *object, int index)
    {
        return QMetaObject::invokeMethod(object, "activated", Qt::DirectConnection,
                                         Q_ARG(int, index));
    }

    static void type(QQuickWindow *window, const QString &text)
    {
        for (QChar ch : text)
            QTest::keyClick(window, ch.unicode());
    }

    // A whole window per case: temp destination/cache, a fake yt-dlp that
    // answers --print with a single-word title, records the download arguments
    // when they carry -o, then runs the download body (a sleep by default).
    struct Fixture {
        QTemporaryDir dir;
        QString marker = dir.filePath("marker");
        QString pidFile = dir.filePath("pid");
        QString destination;
        QString screenshot = QCoreApplication::applicationDirPath() + "/../screenshot.png";
        QString titleAnswer;
        QString downloadBody;
        QString updateAnswer;
        Backend backend;
        Theme theme;
        Translator translator;
        QQmlApplicationEngine engine;
        QQuickWindow *window = nullptr;

        // neutralDestination is only used for the screenshot: no file is written
        // there, so the window can show a readable ~/Samples-style path.
        Fixture(const QString &answer = QStringLiteral("echo 'Video'"),
                bool neutralDestination = false,
                const QString &download = QStringLiteral("sleep 5"),
                const QString &update = QStringLiteral("echo 'yt-dlp is up to date (2026.12.01)'"))
            : destination(neutralDestination ? QStringLiteral("/home/you/Samples")
                                             : dir.filePath("out")),
              titleAnswer(answer.isEmpty() ? QStringLiteral("echo 'Video'") : answer),
              downloadBody(download.isEmpty() ? QStringLiteral("sleep 5") : download),
              updateAnswer(update.isEmpty() ? QStringLiteral("echo 'yt-dlp is up to date (2026.12.01)'")
                                            : update),
              backend(fakeYtdlp(), "/bin/true", destination, dir.filePath("cache")),
              theme(dir.filePath("current")),
              translator(dir.filePath("language"), dir.path())
        {
            if (!neutralDestination)
                QDir().mkpath(destination);
            engine.rootContext()->setContextProperty("backend", &backend);
            engine.rootContext()->setContextProperty("theme", &theme);
            engine.rootContext()->setContextProperty("translator", &translator);
            engine.load(QUrl("qrc:/Main.qml"));
            window = qobject_cast<QQuickWindow *>(engine.rootObjects().value(0));
        }

        void resolveReady()
        {
            backend.setUrl("https://youtu.be/abc");
            backend.resolve();
            QTRY_COMPARE(backend.status(), Backend::Ready);
        }

        QObject *find(const char *name) const
        {
            return window ? window->findChild<QObject *>(name) : nullptr;
        }

        void startDownload()
        {
            QObject *button = find("downloadButton");
            QVERIFY(button);
            QVERIFY(invoke(button, "clicked"));
            QTRY_COMPARE(backend.status(), Backend::Downloading);
            QTRY_VERIFY(QFile::exists(marker));
        }

    private:
        QString fakeYtdlp() const
        {
            const QString body = QStringLiteral(
                                     "#!/bin/sh\n"
                                     "for a in \"$@\"; do\n"
                                     "  if [ \"$a\" = '-U' ]; then %5; exit 0; fi\n"
                                     "done\n"
                                     "case \"$*\" in *--print*) %1; exit 0;; esac\n"
                                     "prev=''\n"
                                     "for a in \"$@\"; do\n"
                                     "  if [ \"$prev\" = '-o' ]; then printf '%s\\n' \"$*\" > '%2'; echo $$ > '%3'; fi\n"
                                     "  prev=\"$a\"\n"
                                     "done\n"
                                     "%4\n")
                                     .arg(titleAnswer, marker, pidFile, downloadBody, updateAnswer);
            const QString path = dir.filePath("yt-dlp");
            QFile file(path);
            if (file.open(QIODevice::WriteOnly)) {
                file.write(body.toUtf8());
                file.close();
            }
            QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
            return path;
        }
    };

private slots:
    void initTestCase()
    {
        QQuickStyle::setStyle("Material");
        qmlRegisterUncreatableType<Backend>("Grabba", 1, 0, "Backend", "Enums only");
    }

    void nameFieldAcceptsSpaces()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *nameField = ui.find("nameField");
        QVERIFY(nameField);
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());

        QTest::keyClick(ui.window, Qt::Key_Space);
        QTest::qWait(100);
        QTRY_VERIFY(!QFile::exists(ui.marker));
        QVERIFY(ui.backend.fileName().endsWith(' '));
    }

    void spaceOutsideTextFieldsDownloads()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *urlField = ui.find("urlField");
        QObject *nameField = ui.find("nameField");
        QVERIFY(urlField);
        QVERIFY(nameField);
        QVERIFY(urlField->setProperty("focus", false));
        QVERIFY(nameField->setProperty("focus", false));
        QVERIFY(invoke(ui.window->contentItem(), "forceActiveFocus"));

        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(QFile::exists(ui.marker));
        QCOMPARE(ui.backend.status(), Backend::Downloading);
    }

    void destinationRowShowsAndFollowsTheBackend()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *label = ui.find("destinationLabel");
        QVERIFY(label);
        QVERIFY(label->property("text").toString().contains(ui.destination));

        const QString other = ui.dir.filePath("other samples");
        ui.backend.setDestination(other);
        QTRY_VERIFY(label->property("text").toString().contains(other));
    }

    void destinationButtonIsDisabledWhileBusy()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *button = ui.find("destinationButton");
        QObject *dialog = ui.find("destinationDialog");
        QVERIFY(button);
        QVERIFY(dialog);
        QVERIFY(button->property("enabled").toBool());

        ui.resolveReady();
        ui.startDownload();
        QVERIFY(!button->property("enabled").toBool());
    }

    void escapeLeavesTheNameFieldThenSpaceDownloads()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *nameField = ui.find("nameField");
        QVERIFY(nameField);
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());

        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!nameField->property("activeFocus").toBool());
        QTRY_VERIFY(!QFile::exists(ui.marker));

        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(QFile::exists(ui.marker));
        QCOMPARE(ui.backend.status(), Backend::Downloading);
    }

    void escapeOutsideAFieldStillCancels()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        ui.startDownload();

        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(ui.backend.status() != Backend::Downloading);
        QVERIFY(QDir(ui.destination).isEmpty());
    }

    void clickingTheBackgroundLeavesTheField()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *nameField = ui.find("nameField");
        QObject *background = ui.find("backgroundClick");
        QVERIFY(nameField);
        QVERIFY(background);
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());

        QTest::mouseClick(ui.window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
        QTRY_VERIFY(!nameField->property("activeFocus").toBool());
    }

    void escapeInUrlFieldWhileResolvingLeavesTheField()
    {
        Fixture ui(QStringLiteral("sleep 0.6; echo 'Late Title'"));
        QVERIFY(ui.window);
        QObject *urlField = ui.find("urlField");
        QVERIFY(urlField);
        QVERIFY(urlField->property("activeFocus").toBool());

        ui.backend.setUrl("https://youtu.be/slow");
        ui.backend.resolve();
        QCOMPARE(ui.backend.status(), Backend::Resolving);

        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!urlField->property("activeFocus").toBool());
        QCOMPARE(ui.backend.status(), Backend::Resolving);
        QTRY_COMPARE(ui.backend.status(), Backend::Ready);
        QCOMPARE(ui.backend.title(), QStringLiteral("Late Title"));
    }

    void spaceDoesNotStealTheDestinationButton()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *button = ui.find("destinationButton");
        QObject *shortcut = ui.find("spaceShortcut");
        QVERIFY(button);
        QVERIFY(shortcut);
        QVERIFY(button->setProperty("focus", true));
        QTRY_VERIFY(button->property("activeFocus").toBool());
        QVERIFY(!shortcut->property("enabled").toBool());
    }

    void updateYtdlpButtonShowsTheResult()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *button = ui.find("updateYtdlpButton");
        QObject *message = ui.find("updateMessageLabel");
        QVERIFY(button);
        QVERIFY(message);
        QVERIFY(invoke(button, "clicked"));
        QTRY_VERIFY(message->property("visible").toBool());
        QTRY_VERIFY(message->property("text").toString().contains("up to date"));
    }

    void updateYtdlpButtonIsDisabledWhileDownloading()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        ui.startDownload();
        QObject *button = ui.find("updateYtdlpButton");
        QVERIFY(button);
        QVERIFY(!button->property("enabled").toBool());
    }

    void downloadIsDisabledWhileUpdating()
    {
        Fixture ui(QStringLiteral("echo 'Video'"), false, QStringLiteral("sleep 5"),
                   QStringLiteral("sleep 0.6; echo 'yt-dlp is up to date (2026.12.01)'"));
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *update = ui.find("updateYtdlpButton");
        QObject *download = ui.find("downloadButton");
        QVERIFY(update);
        QVERIFY(download);
        QVERIFY(invoke(update, "clicked"));
        QTRY_VERIFY(ui.backend.updating());
        QVERIFY(!download->property("enabled").toBool());
        QTRY_VERIFY(!ui.backend.updating());
        QTRY_VERIFY(download->property("enabled").toBool());
    }

    void spaceDoesNotStealTheUpdateButton()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *button = ui.find("updateYtdlpButton");
        QObject *shortcut = ui.find("spaceShortcut");
        QVERIFY(button);
        QVERIFY(shortcut);
        QVERIFY(button->setProperty("focus", true));
        QTRY_VERIFY(button->property("activeFocus").toBool());
        QVERIFY(!shortcut->property("enabled").toBool());
    }

    void closingIsBlockedWhileUpdating()
    {
        Fixture ui(QStringLiteral("echo 'Video'"), false, QStringLiteral("sleep 5"),
                   QStringLiteral("sleep 0.8; echo 'yt-dlp is up to date (2026.12.01)'"));
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *update = ui.find("updateYtdlpButton");
        QVERIFY(update);
        QVERIFY(invoke(update, "clicked"));
        QTRY_VERIFY(ui.backend.updating());
        QVERIFY(!ui.window->close());
        QVERIFY(ui.window->isVisible());
        QTRY_VERIFY(!ui.backend.updating());
    }

    void enterInNameFieldDownloads()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *nameField = ui.find("nameField");
        QVERIFY(nameField);
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());

        QTest::keyClick(ui.window, Qt::Key_Enter);
        QTRY_VERIFY(QFile::exists(ui.marker));
    }

    void enterInUrlFieldDownloadsWhenReady()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *urlField = ui.find("urlField");
        QVERIFY(urlField);
        QVERIFY(urlField->setProperty("focus", true));
        QTRY_VERIFY(urlField->property("activeFocus").toBool());

        QTest::keyClick(ui.window, Qt::Key_Enter);
        QTRY_VERIFY(QFile::exists(ui.marker));
        QCOMPARE(ui.backend.status(), Backend::Downloading);
    }

    void urlFieldStaysEditableWhileResolving()
    {
        Fixture ui(QStringLiteral(
            "case \"$*\" in *first*) sleep 0.6; echo First;; *) echo Second;; esac"));
        QVERIFY(ui.window);

        QObject *urlField = ui.find("urlField");
        QVERIFY(urlField);
        QTRY_VERIFY(urlField->property("activeFocus").toBool());

        type(ui.window, QStringLiteral("https://youtu.be/first"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.backend.status(), Backend::Resolving, 4000);
        QVERIFY(urlField->property("enabled").toBool());

        // A new link typed during the resolve replaces it instead of being
        // swallowed by a locked field.
        QVERIFY(invoke(urlField, "selectAll"));
        type(ui.window, QStringLiteral("https://youtu.be/second"));
        QTRY_COMPARE_WITH_TIMEOUT(ui.backend.status(), Backend::Ready, 6000);
        QCOMPARE(ui.backend.title(), QStringLiteral("Second"));
        QCOMPARE(ui.backend.url(), QStringLiteral("https://youtu.be/second"));
    }

    void helpOverlayToggles()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *help = ui.find("helpOverlay");
        QVERIFY(help);
        QVERIFY(!help->property("visible").toBool());

        // A printable shortcut needs focus out of the text fields.
        QObject *urlField = ui.find("urlField");
        QObject *nameField = ui.find("nameField");
        QVERIFY(urlField);
        QVERIFY(nameField);
        auto focusOut = [&]() {
            urlField->setProperty("focus", false);
            nameField->setProperty("focus", false);
            invoke(ui.window->contentItem(), "forceActiveFocus");
        };

        focusOut();
        QTest::keyClick(ui.window, Qt::Key_Question);
        QTRY_VERIFY(help->property("visible").toBool());
        focusOut();
        QTest::keyClick(ui.window, Qt::Key_Question);
        QTRY_VERIFY(!help->property("visible").toBool());

        focusOut();
        QTest::keyClick(ui.window, Qt::Key_Question);
        QTRY_VERIFY(help->property("visible").toBool());
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        // Esc must not destroy the visible binding: ? still opens the overlay.
        focusOut();
        QTest::keyClick(ui.window, Qt::Key_Question);
        QTRY_VERIFY(help->property("visible").toBool());
    }

    void nameFieldResyncsAfterASecondResolve()
    {
        Fixture ui(QStringLiteral("case \"$*\" in *abc*) echo First;; *def*) echo Second;; esac"));
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *nameField = ui.find("nameField");
        QVERIFY(nameField);
        QCOMPARE(nameField->property("text").toString(), QStringLiteral("First"));

        // Type a name the way a person would; the Binding yields while focused.
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());
        QVERIFY(invoke(nameField, "selectAll"));
        type(ui.window, QStringLiteral("Mine"));
        QCOMPARE(ui.backend.fileName(), QStringLiteral("Mine"));
        QCOMPARE(nameField->property("text").toString(), QStringLiteral("Mine"));

        // While editing, an external backend change must not clobber the text.
        ui.backend.setFileName(QStringLiteral("Elsewhere"));
        QCOMPARE(nameField->property("text").toString(), QStringLiteral("Mine"));
        ui.backend.setFileName(QStringLiteral("Mine"));

        // Leaving the field lets the Binding push the edited value back.
        QVERIFY(nameField->setProperty("focus", false));
        QVERIFY(invoke(ui.window->contentItem(), "forceActiveFocus"));

        // A second link resets nameEdited; the new suggestion must be visible.
        ui.backend.setUrl("https://youtu.be/def");
        QCOMPARE(ui.backend.status(), Backend::Empty);
        QCOMPARE(ui.find("urlField")->property("text").toString(),
                 QStringLiteral("https://youtu.be/def"));
        ui.backend.resolve();
        QTRY_COMPARE(ui.backend.status(), Backend::Ready);
        QCOMPARE(ui.backend.title(), QStringLiteral("Second"));
        QCOMPARE(ui.backend.fileName(), QStringLiteral("Second"));
        QCOMPARE(nameField->property("text").toString(), QStringLiteral("Second"));
    }

    void enterDoesNotReResolveAfterTheTimerInterval()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *urlField = ui.find("urlField");
        QVERIFY(urlField);
        QTRY_VERIFY(urlField->property("activeFocus").toBool());

        QSignalSpy resolved(&ui.backend, &Backend::resolved);
        type(ui.window, QStringLiteral("https://youtu.be/abc"));
        QTest::keyClick(ui.window, Qt::Key_Enter);
        QTRY_COMPARE(ui.backend.status(), Backend::Ready);
        QCOMPARE(ui.backend.title(), QStringLiteral("Video"));
        QCOMPARE(resolved.count(), 1);

        QTest::qWait(900); // well past the 700 ms debounce
        QCOMPARE(ui.backend.status(), Backend::Ready);
        QCOMPARE(ui.backend.title(), QStringLiteral("Video"));
        QCOMPARE(resolved.count(), 1);
    }

    void helpOpensFromF1AndButtonButNotQuestionWhileTyping()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *help = ui.find("helpOverlay");
        QObject *urlField = ui.find("urlField");
        QVERIFY(help);
        QVERIFY(urlField);
        QTRY_VERIFY(urlField->property("activeFocus").toBool());

        QTest::keyClick(ui.window, Qt::Key_Question);
        QVERIFY(!help->property("visible").toBool());
        QVERIFY(urlField->property("text").toString().contains('?'));

        QTest::keyClick(ui.window, Qt::Key_F1);
        QTRY_VERIFY(help->property("visible").toBool());
        QTest::keyClick(ui.window, Qt::Key_F1);
        QTRY_VERIFY(!help->property("visible").toBool());

        QObject *helpButton = ui.find("helpButton");
        QVERIFY(helpButton);
        QVERIFY(invoke(helpButton, "clicked"));
        QTRY_VERIFY(help->property("visible").toBool());
    }

    void quitDialogKeepsDownloadingOnCancel()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        ui.startDownload();

        QTest::keyClick(ui.window, Qt::Key_Q);
        QObject *dialog = ui.find("quitDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(ui.backend.busy());
        QVERIFY(QDir(ui.destination).isEmpty());

        QObject *keep = ui.find("keepDownloadingButton");
        QVERIFY(keep);
        QVERIFY(invoke(keep, "clicked"));
        QTRY_VERIFY(!dialog->property("opened").toBool());
        QCOMPARE(ui.backend.status(), Backend::Downloading);

        QTest::keyClick(ui.window, Qt::Key_Q);
        QTRY_VERIFY(dialog->property("opened").toBool());
    }

    void closingTheWindowAsksBeforeStopping()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        ui.startDownload();
        QTRY_VERIFY(QFile::exists(ui.pidFile));

        QFile pidFile(ui.pidFile);
        QVERIFY(pidFile.open(QIODevice::ReadOnly));
        const int pid = pidFile.readAll().trimmed().toInt();
        QVERIFY(pid > 0);

        QVERIFY(ui.window->isVisible());
        ui.window->close();
        QObject *dialog = ui.find("quitDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());
        QVERIFY(ui.window->isVisible());
        QCOMPARE(ui.backend.status(), Backend::Downloading);

        // Stopping from the dialog kills the fake before it exits.
        ui.backend.cancel();
        QTRY_COMPARE(ui.backend.status(), Backend::Ready);
        QTRY_VERIFY(!QFile::exists(QStringLiteral("/proc/%1").arg(pid)));
        QVERIFY(QDir(ui.destination).isEmpty());
    }

    void programmaticUrlAppearsWhileTheFieldIsFocused()
    {
        Fixture ui;
        QVERIFY(ui.window);
        QObject *urlField = ui.find("urlField");
        QVERIFY(urlField);
        QTRY_VERIFY(urlField->property("activeFocus").toBool());

        // grabba open <url> sets the URL after the engine loads, while the
        // field already has focus.
        ui.backend.setUrl(QStringLiteral("https://youtu.be/programmatic"));
        QCOMPARE(urlField->property("text").toString(),
                 QStringLiteral("https://youtu.be/programmatic"));
        QVERIFY(urlField->property("activeFocus").toBool());
    }

    void programmaticNameAppearsWhileTheFieldIsFocused()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *nameField = ui.find("nameField");
        QVERIFY(nameField);
        QVERIFY(nameField->setProperty("focus", true));
        QTRY_VERIFY(nameField->property("activeFocus").toBool());

        ui.backend.setFileName(QStringLiteral("Programmatic Name"));
        QCOMPARE(nameField->property("text").toString(), QStringLiteral("Programmatic Name"));
    }

    void formatPickerDefaultsToAudioWav()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *picker = ui.find("formatPicker");
        QVERIFY(picker);
        QCOMPARE(picker->property("count").toInt(), 8);
        QCOMPARE(picker->property("currentIndex").toInt(), 0);
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("Audio · WAV"));
        QCOMPARE(ui.backend.format(), QStringLiteral("audio-wav"));

        QString seventh;
        QVERIFY(QMetaObject::invokeMethod(picker, "textAt", Qt::DirectConnection,
                                          Q_RETURN_ARG(QString, seventh), Q_ARG(int, 6)));
        QCOMPARE(seventh, QStringLiteral("Video · 720p"));
    }

    void formatPickerChoosesTheCappedVideo()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *picker = ui.find("formatPicker");
        QVERIFY(picker);
        QCOMPARE(picker->property("currentIndex").toInt(), 0);

        // "Video · 720p" is the seventh entry; activating it is the same
        // signal a person's pick emits.
        QVERIFY(activate(picker, 6));
        QCOMPARE(ui.backend.format(), QStringLiteral("video-720p"));
        QCOMPARE(picker->property("displayText").toString(), QStringLiteral("Video · 720p"));

        // Space outside the text fields starts the download with that format.
        QObject *urlField = ui.find("urlField");
        QObject *nameField = ui.find("nameField");
        QVERIFY(urlField);
        QVERIFY(nameField);
        QVERIFY(urlField->setProperty("focus", false));
        QVERIFY(nameField->setProperty("focus", false));
        QVERIFY(invoke(ui.window->contentItem(), "forceActiveFocus"));

        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(QFile::exists(ui.marker));
        QCOMPARE(ui.backend.status(), Backend::Downloading);

        QFile marker(ui.marker);
        QVERIFY(marker.open(QIODevice::ReadOnly));
        const QByteArray arguments = marker.readAll();
        QVERIFY(arguments.contains("bestvideo*[height<=720]+bestaudio/best[height<=720]"));
    }

    void convertingStatusNamesTheTargetFormat()
    {
        const QString body = QStringLiteral(
            "echo '[download] Destination: My Video.webm'\n"
            "echo 'grabba:100/100/2048/12'\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "sleep 5\n");

        {
            Fixture ui(QStringLiteral("echo 'My Video'"), false, body);
            QVERIFY(ui.window);
            ui.resolveReady();
            QObject *status = ui.find("statusLabel");
            QObject *picker = ui.find("formatPicker");
            QVERIFY(status);
            QVERIFY(picker);

            ui.backend.download();
            QTRY_COMPARE(status->property("text").toString(),
                         QStringLiteral("Converting to WAV"));
            // A stale speed or ETA must not sit behind the converting label.
            QVERIFY(!status->property("text").toString().contains(QStringLiteral("Speed:")));
            QVERIFY(!status->property("text").toString().contains(QStringLiteral("ETA:")));
            // The format is fixed for the whole run.
            QCOMPARE(ui.backend.status(), Backend::Downloading);
            QVERIFY(!picker->property("enabled").toBool());
            ui.backend.cancel();
        }

        {
            Fixture ui(QStringLiteral("echo 'My Video'"), false, body);
            QVERIFY(ui.window);
            ui.resolveReady();
            QObject *status = ui.find("statusLabel");
            QVERIFY(status);

            ui.backend.setFormat(QStringLiteral("audio-flac"));
            ui.backend.download();
            QTRY_COMPARE(status->property("text").toString(),
                         QStringLiteral("Converting to FLAC"));
            ui.backend.cancel();
        }
    }

    void convertingStatusKeepsTheStartedFormat()
    {
        const QString body = QStringLiteral(
            "echo '[download] Destination: My Video.webm'\n"
            "echo 'grabba:100/100/2048/12'\n"
            "echo '[ExtractAudio] Destination: My Video.wav'\n"
            "sleep 5\n");
        Fixture ui(QStringLiteral("echo 'My Video'"), false, body);
        QVERIFY(ui.window);
        ui.resolveReady();
        QObject *status = ui.find("statusLabel");
        QVERIFY(status);
        QCOMPARE(ui.backend.format(), QStringLiteral("audio-wav"));

        ui.backend.download(); // starts as WAV
        QCOMPARE(ui.backend.status(), Backend::Downloading);
        // The property may move mid-run; the visible stage must not follow it.
        ui.backend.setFormat(QStringLiteral("audio-flac"));
        QCOMPARE(ui.backend.format(), QStringLiteral("audio-flac"));
        QCOMPARE(ui.backend.downloadFormat(), QStringLiteral("audio-wav"));

        QTRY_COMPARE(status->property("text").toString(),
                     QStringLiteral("Converting to WAV"));
        ui.backend.cancel();
    }

    void formatPickerKeyboardFlowAndShortcutGuards()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();

        QObject *urlField = ui.find("urlField");
        QObject *nameField = ui.find("nameField");
        QObject *picker = ui.find("formatPicker");
        QVERIFY(urlField);
        QVERIFY(nameField);
        QVERIFY(picker);
        QObject *popup = picker->property("popup").value<QObject *>();
        QVERIFY(popup);
        QVERIFY(urlField->property("activeFocus").toBool());

        // Tab out of the link field, through the name field, into the picker.
        QTest::keyClick(ui.window, Qt::Key_Tab);
        QTest::keyClick(ui.window, Qt::Key_Tab);
        QTRY_VERIFY(picker->property("activeFocus").toBool());

        // Space opens the dropdown instead of downloading.
        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(popup->property("opened").toBool());
        QCOMPARE(ui.backend.status(), Backend::Ready);
        QVERIFY(!QFile::exists(ui.marker));

        // Down moves to Audio · FLAC; Space selects it and must not download.
        QTest::keyClick(ui.window, Qt::Key_Down);
        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(!popup->property("opened").toBool());
        QTRY_VERIFY(!popup->property("visible").toBool());
        QTRY_COMPARE(ui.backend.format(), QStringLiteral("audio-flac"));
        QCOMPARE(ui.backend.status(), Backend::Ready);
        QVERIFY(!QFile::exists(ui.marker));

        // Esc closes an open dropdown without cancelling; the backend is
        // still Ready, so a cancel would be invisible, hence the download
        // check below covers the other branch.
        QTRY_VERIFY(picker->property("activeFocus").toBool());
        QTest::keyClick(ui.window, Qt::Key_Space);
        QTRY_VERIFY(popup->property("opened").toBool());
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_VERIFY(!popup->property("opened").toBool());
        QCOMPARE(ui.backend.status(), Backend::Ready);
        QVERIFY(!QFile::exists(ui.marker));

        // With no popup open, Esc still cancels a running download.
        ui.startDownload();
        QCOMPARE(ui.backend.status(), Backend::Downloading);
        QTest::keyClick(ui.window, Qt::Key_Escape);
        QTRY_COMPARE(ui.backend.status(), Backend::Ready);
    }

    void windowRenders()
    {
        Fixture ui(QString(), true);
        QVERIFY(ui.window);
        ui.resolveReady();
        QTRY_VERIFY(ui.window->isExposed());
        QTest::qWait(300);

        // The screenshot must show a filled link and title, not an empty box.
        QObject *urlField = ui.find("urlField");
        QObject *nameField = ui.find("nameField");
        QVERIFY(urlField);
        QVERIFY(nameField);
        QVERIFY(!urlField->property("text").toString().isEmpty());
        QVERIFY(!nameField->property("text").toString().isEmpty());

        const QImage frame = ui.window->grabWindow();
        QVERIFY(frame.save(ui.screenshot));
        QVERIFY(QFileInfo(ui.screenshot).size() > 0);

        // Size alone would also pass for a black frame.
        bool hasContent = false;
        const QColor background(0x0e, 0x0e, 0x10);
        for (int y = 8; y < frame.height() && !hasContent; y += 16) {
            for (int x = 8; x < frame.width(); x += 16) {
                if (frame.pixelColor(x, y) != background) {
                    hasContent = true;
                    break;
                }
            }
        }
        QVERIFY(hasContent);
    }

    // Keep last: the Stop button quits the app once it has cancelled.
    void quitDialogStopCancelsTheDownload()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        ui.startDownload();

        QTest::keyClick(ui.window, Qt::Key_Q);
        QObject *dialog = ui.find("quitDialog");
        QVERIFY(dialog);
        QTRY_VERIFY(dialog->property("opened").toBool());

        QObject *stop = ui.find("stopAndQuitButton");
        QVERIFY(stop);
        QVERIFY(invoke(stop, "clicked"));
        QCOMPARE(ui.backend.status(), Backend::Ready);
        QVERIFY(QDir(ui.destination).isEmpty());
    }
};

QTEST_MAIN(UiTests)
#include "ui_tests.moc"
