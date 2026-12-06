# Focus, Shortcuts, and Sample Folder Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make keyboard shortcuts reachable when a text field has focus, and let the person choose and remember the folder samples land in.

**Architecture:** A tiny `Settings` namespace wraps one `QSettings` key for the saved destination. `Backend` gains a writable destination and a `QUrl` view for the folder dialog, while `main.cpp` persists changes. `Main.qml` adds a background click surface, an `Esc` blur step, and a destination row with `FolderDialog`.

**Tech Stack:** C++17, Qt 6.12 (Core/Gui/Qml/Quick/QuickControls2), qmake, QtTest, QML Material.

**Spec:** `docs/superpowers/specs/2026-12-06-focus-and-destination-design.md`

## Global Constraints

- Qt 6.12 is the build target; `FolderDialog` is available without version imports.
- Destination precedence: explicit constructor path → `GRABBA_DESTINATION` → saved choice → `QDir::homePath() + "/Samples"`.
- Saved settings use `QSettings::IniFormat`, `QSettings::UserScope`, organization/application `grabba`.
- Typing in a text field keeps priority over printable shortcuts; `Esc` and clicking the background leave the field.
- Tests never read or write the real user config; redirect with `QSettings::setPath` first.
- Run `bin/test` from the repository root before each commit.

## Review Focus

- `Esc` while a download runs must still cancel, not merely blur. Test: Task 4, `escapeOutsideAFieldStillCancels`.
- A destination change during a download must not redirect the finished file. Test: Task 2, `destinationChangeIsIgnoredWhileDownloading`.
- Paths with spaces, Unicode, and Windows-style drive letters must survive the file-URL round trip. Test: Task 2, `destinationAcceptsAPlainPathAndAFileUrl`.
- A stale or empty saved destination must fall back to `~/Samples`, with `GRABBA_DESTINATION` still winning. Test: Task 1, `destinationPrecedenceExplicitThenEnvThenSavedThenDefault`.
- Choosing a new folder must keep the no-overwrite rule there. Test: Task 2, `downloadUsesTheNewDestinationAndRefusesAnExistingName`.

---

### Task 1: Settings Store and Destination Precedence

**Files:**
- Create: `src/settings.h`
- Create: `src/settings.cpp`
- Modify: `src/backend.cpp:83-88` (`resolveDestination`)
- Modify: `grabba.pro`
- Modify: `tests/grabba_tests.pro`, `tests/ui_tests.pro`
- Test: `tests/grabba_tests.cpp`

**Interfaces:**
- Produces: `namespace Settings { QString destination(); void setDestination(const QString &path); }`
- `Backend`'s existing constructor keeps its signature. A non-empty third argument still wins; otherwise the order above applies.

- [ ] **Step 1: Write the failing tests**

Add to `GrabbaTests` (near the other destination tests, after `downloadFailsEarlyWhenTheDestinationCannotBeCreated`):

```cpp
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
```

Add `#include <QSettings>` and `#include "settings.h"` to `tests/grabba_tests.cpp`.

- [ ] **Step 2: Run tests to verify they fail**

Run: `bin/build && mkdir -p build/grabba_tests && cd build/grabba_tests && qmake6 ../../tests/grabba_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./grabba_tests settingsDestinationRoundTrips destinationPrecedenceExplicitThenEnvThenSavedThenDefault`

Expected: build failure, `settings.h` not found.

- [ ] **Step 3: Create the settings helper**

`src/settings.h`:

```cpp
#pragma once
#include <QString>

namespace Settings {
QString destination();
void setDestination(const QString &path);
} // namespace Settings
```

`src/settings.cpp`: use a local `QSettings settings(QSettings::IniFormat, QSettings::UserScope, QStringLiteral("grabba"), QStringLiteral("grabba"));` in each function. `destination()` returns `settings.value(QStringLiteral("destination")).toString()`; `setDestination()` writes the key.

- [ ] **Step 4: Wire the saved value into `resolveDestination`**

In `src/backend.cpp`, keep the explicit path and `GRABBA_DESTINATION` checks, then insert `Settings::destination()` before the `homePath() + "/Samples"` fallback. Include `settings.h`.

- [ ] **Step 5: Add the new source to both build files**

Add `src/settings.h` to `HEADERS` and `src/settings.cpp` to `SOURCES` in `grabba.pro`; add `../src/settings.cpp` to `SOURCES` in `tests/grabba_tests.pro` and `tests/ui_tests.pro` (headers are found through `INCLUDEPATH += ../src`).

- [ ] **Step 6: Run the tests to verify they pass**

Run the same command as Step 2. Expected: both tests PASS.

- [ ] **Step 7: Commit**

```bash
git add src/settings.h src/settings.cpp src/backend.cpp grabba.pro tests/grabba_tests.pro tests/ui_tests.pro tests/grabba_tests.cpp
git commit -m "Add remembered sample destination"
```

---

### Task 2: Writable Destination on the Backend

**Files:**
- Modify: `src/backend.h:9-25,44-70,86-100`
- Modify: `src/backend.cpp` (`setDestination`)
- Test: `tests/grabba_tests.cpp`

**Interfaces:**
- Produces: `Q_PROPERTY(QString destination READ destination WRITE setDestination NOTIFY destinationChanged)`
- Produces: `Q_PROPERTY(QUrl destinationUrl READ destinationUrl NOTIFY destinationChanged)`
- Produces: `void Backend::setDestination(const QString &path)`; ignores calls while `busy()`, ignores an empty result and a same-value assignment, converts a `file:` URL with `QUrl::toLocalFile()`.
- Produces: `QUrl Backend::destinationUrl() const { return QUrl::fromLocalFile(m_destination); }`

- [ ] **Step 1: Write the failing tests**

Add to `GrabbaTests`:

```cpp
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
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `bin/build && cd build/grabba_tests && qmake6 ../../tests/grabba_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./grabba_tests destinationAcceptsAPlainPathAndAFileUrl destinationChangeIsIgnoredWhileDownloading downloadUsesTheNewDestinationAndRefusesAnExistingName`

Expected: compile errors, `setDestination`/`destinationUrl` missing.

- [ ] **Step 3: Implement the property and setter**

In `src/backend.h`, add the two `Q_PROPERTY` lines, a `#include <QUrl>`, `QUrl destinationUrl() const`, and the `setDestination` declaration. In `src/backend.cpp`:

```cpp
void Backend::setDestination(const QString &path)
{
    if (busy())
        return;
    QString normalized = path.trimmed();
    if (normalized.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
        normalized = QUrl(normalized).toLocalFile();
    if (normalized.isEmpty() || normalized == m_destination)
        return;
    m_destination = normalized;
    emit destinationChanged();
}
```

- [ ] **Step 4: Run the tests to verify they pass**

Run the command from Step 2. Expected: all three PASS.

- [ ] **Step 5: Commit**

```bash
git add src/backend.h src/backend.cpp tests/grabba_tests.cpp
git commit -m "Make the sample destination writable"
```

---

### Task 3: Destination Row, Folder Dialog, and Saving the Choice

**Files:**
- Modify: `src/Main.qml:6-7` (import), `:155-162` (row), `:284+` (dialog)
- Modify: `src/main.cpp:62-75`
- Test: `tests/ui_tests.cpp`

**Interfaces:**
- Consumes: `Backend::destination`, `Backend::destinationUrl`, `Backend::setDestination`, `Backend::busy`.
- Consumes: `Settings::setDestination` from Task 1.
- Produces QML object names: `destinationLabel`, `destinationButton`, `destinationDialog`.

- [ ] **Step 1: Write the failing UI tests**

Add to `UiTests`:

```cpp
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
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `bin/build && mkdir -p build/ui_tests && cd build/ui_tests && qmake6 ../../tests/ui_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./ui_tests destinationRowShowsAndFollowsTheBackend destinationButtonIsDisabledWhileBusy`

Expected: FAIL, the objects are null.

- [ ] **Step 3: Add the row and dialog**

In `src/Main.qml` add `import QtQuick.Dialogs`. Replace the "Saving to" `Label` with:

```qml
RowLayout {
    Layout.fillWidth: true
    Layout.topMargin: 2
    spacing: 8

    Label {
        id: destinationLabel
        objectName: "destinationLabel"
        text: qsTr("Saving to %1").arg(backend.destination)
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: "#a0a0a8"
        font.pixelSize: 13
    }

    Button {
        id: destinationButton
        objectName: "destinationButton"
        text: qsTr("Change…")
        flat: true
        enabled: !backend.busy
        onClicked: destinationDialog.open()
    }
}

FolderDialog {
    id: destinationDialog
    objectName: "destinationDialog"
    title: qsTr("Choose where to save samples")
    currentFolder: backend.destinationUrl
    onAccepted: backend.destination = selectedFolder
}
```

- [ ] **Step 4: Persist changes from `main.cpp`**

Include `settings.h`, and after the `Backend backend;` construction:

```cpp
QObject::connect(&backend, &Backend::destinationChanged, &backend, [&backend] {
    Settings::setDestination(backend.destination());
});
```

- [ ] **Step 5: Run the tests and the rest of the suite**

Run: `bin/test`. Expected: both test binaries build and pass.

- [ ] **Step 6: Commit**

```bash
git add src/Main.qml src/main.cpp tests/ui_tests.cpp
git commit -m "Add a sample folder chooser"
```

---

### Task 4: Leave a Field with Esc or a Background Click

**Files:**
- Modify: `src/Main.qml:35-42` (background), `:312-325` (help copy), `:462-475` (Esc)
- Test: `tests/ui_tests.cpp`

**Interfaces:**
- Produces QML object name: `backgroundClick`.
- `Esc` order stays: help → quit dialog → format popup → text field → cancel.

- [ ] **Step 1: Write the failing tests**

Add to `UiTests`:

```cpp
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
    QObject *nameField = ui.find("nameField");
    QObject *background = ui.find("backgroundClick");
    QVERIFY(nameField);
    QVERIFY(background);
    QVERIFY(nameField->setProperty("focus", true));
    QTRY_VERIFY(nameField->property("activeFocus").toBool());

    QTest::mouseClick(ui.window, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
    QTRY_VERIFY(!nameField->property("activeFocus").toBool());
}
```

- [ ] **Step 2: Run tests to verify they fail**

Run: `bin/build && cd build/ui_tests && qmake6 ../../tests/ui_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./ui_tests escapeLeavesTheNameFieldThenSpaceDownloads escapeOutsideAFieldStillCancels clickingTheBackgroundLeavesTheField`

Expected: the Esc tests fail because focus stays; the background test fails because `backgroundClick` is null.

- [ ] **Step 3: Add the background click surface**

As the first child of `ApplicationWindow`, before the existing full-size `Item`:

```qml
MouseArea {
    id: backgroundClick
    objectName: "backgroundClick"
    anchors.fill: parent
    acceptedButtons: Qt.LeftButton
    onClicked: win.contentItem.forceActiveFocus()
}
```

It sits beneath the content, so controls above it keep their own clicks.

- [ ] **Step 4: Add the Esc blur branch**

In the `Esc` shortcut, after the format-popup branch and before `backend.cancel()`:

```qml
else if (!backend.busy && (urlField.activeFocus || nameField.activeFocus)) {
    urlField.focus = false
    nameField.focus = false
    win.contentItem.forceActiveFocus()
}
```

The `!backend.busy` guard keeps `Esc` cancelling during a download even if a disabled field somehow still reports active focus.

Update the help row for `Esc` to `qsTr("Leave a field, close the overlay, or cancel")`.

- [ ] **Step 5: Run the whole suite**

Run: `bin/test`. Expected: all tests pass, including the existing `nameFieldAcceptsSpaces` and overlay tests.

- [ ] **Step 6: Commit**

```bash
git add src/Main.qml tests/ui_tests.cpp
git commit -m "Leave a field with Esc or a background click"
```

---

### Task 5: Documentation

**Files:**
- Modify: `README.md`
- Modify: `src/skill/SKILL.md`
- Modify: `src/cli.cpp:154` (help first line)

**Interfaces:**
- No code interfaces; copy only.

- [ ] **Step 1: Update the README**

- The opening paragraph: samples default to `~/Samples` and the folder can be changed in the window.
- `Where files go`: the chosen folder is remembered, `GRABBA_DESTINATION` still overrides, the CLI uses the remembered folder.
- Shortcut table: `Esc` = "Leave a text field, close the overlay, or cancel".

- [ ] **Step 2: Update the bundled skill**

In `src/skill/SKILL.md`, say `~/Samples` is the default and that the GUI's chosen folder and `GRABBA_DESTINATION` are honoured.

- [ ] **Step 3: Update CLI help**

Change the first line of `printHelp` to say the sample folder defaults to `~/Samples`.

- [ ] **Step 4: Run the full suite**

Run: `bin/test`. Expected: all tests pass.

- [ ] **Step 5: Commit**

```bash
git add README.md src/skill/SKILL.md src/cli.cpp
git commit -m "Document the sample folder and Esc behavior"
```
