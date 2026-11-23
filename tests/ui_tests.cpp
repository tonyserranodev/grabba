#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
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

    // A whole window per case: temp destination/cache, a fake yt-dlp that
    // answers --print with a single-word title and touches a marker when the
    // download arguments carry -o, then sleeps so the window stays busy.
    struct Fixture {
        QTemporaryDir dir;
        QString marker = dir.filePath("marker");
        QString destination = dir.filePath("out");
        QString screenshot = QCoreApplication::applicationDirPath() + "/../screenshot.png";
        Backend backend;
        Theme theme;
        Translator translator;
        QQmlApplicationEngine engine;
        QQuickWindow *window = nullptr;

        Fixture()
            : backend(fakeYtdlp(), "/bin/true", destination, dir.filePath("cache")),
              theme(dir.filePath("current")),
              translator(dir.filePath("language"), dir.path())
        {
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
                                     "case \"$*\" in *--print*) echo 'Video'; exit 0;; esac\n"
                                     "prev=''\n"
                                     "for a in \"$@\"; do\n"
                                     "  if [ \"$prev\" = '-o' ]; then touch '%1'; fi\n"
                                     "  prev=\"$a\"\n"
                                     "done\n"
                                     "sleep 5\n")
                                     .arg(marker);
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

    void windowRenders()
    {
        Fixture ui;
        QVERIFY(ui.window);
        ui.resolveReady();
        QTRY_VERIFY(ui.window->isExposed());
        QTest::qWait(300);

        QVERIFY(ui.window->grabWindow().save(ui.screenshot));
        QVERIFY(QFileInfo(ui.screenshot).size() > 0);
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
