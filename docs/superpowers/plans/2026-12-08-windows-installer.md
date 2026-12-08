# Windows Installer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship a per-user Windows installer that includes Qt, `yt-dlp`, and `ffmpeg`, updates `yt-dlp` from inside the app, and is published as a GitHub Release asset.

**Architecture:** Extend the existing `windows-latest` workflow to stage verified dependency binaries and licences, compile an Inno Setup installer, and upload it. App-side changes make the bundled binaries win over PATH, teach yt-dlp where ffmpeg is, add an in-app `yt-dlp -U` action, repair console output, and give the exe an icon.

**Tech Stack:** C++17/Qt 6.12, qmake, QML, QtTest, GitHub Actions (`windows-latest`), Inno Setup 6, PowerShell, `innoextract` for local verification.

**Spec:** `docs/superpowers/specs/2026-12-08-windows-installer-design.md`

## Global Constraints

- Inno Setup 6, `PrivilegesRequired=lowest`, install to `%LOCALAPPDATA%\Programs\Grabba`; no admin/UAC, no machine-wide install.
- Bundled `yt-dlp.exe` and `ffmpeg.exe`/`ffprobe.exe` are verified against publisher checksums; a mismatch fails the build.
- Bundled lookup order: explicit constructor path → `GRABBA_YTDLP`/`GRABBA_FFMPEG` → next to `grabba.exe` → PATH.
- The app version has one source of truth: `kVersion` in `src/main.cpp`; the workflow extracts it.
- Unsigned installer; SmartScreen is documented, not bypassed.
- Linux `bin/test` is the logic gate and must stay green after every task.
- No Windows unit tests; the installer and exe are compiled and asserted in CI.
- A GitHub Release is created only from a `v*` tag, and tagging is the person's call — never tag during this plan.
- Run `bin/test` before every commit.

## Review Focus

- The installer must install per-user without UAC; an admin default prompts or fails. Task 6's `.iss` sets `PrivilegesRequired=lowest`.
- A clean Windows machine has no yt-dlp/ffmpeg on PATH; the installed app must find the bundled ones. Task 1 tests the lookup, Task 9 asserts the files ship.
- `grabba.exe <url> --json > out.json` must write the file, not the console. Task 3 only reopens a console when no usable inherited handle exists; Task 9's checklist covers the redirect.
- The updater must not run while a download is in flight, and must show yt-dlp's own failure text. Task 2 tests both.
- Qt, ffmpeg, and yt-dlp licences must be in the release. Tasks 5 and 8 stage and assert them.

---

### Task 1: Bundled Binaries and ffmpeg Location

**Files:**
- Modify: `src/backend.h` (static helpers, `downloadArguments` signature)
- Modify: `src/backend.cpp` (`resolveYtdlp`, `resolveFfmpeg`, `downloadArguments`, `download()`)
- Test: `tests/grabba_tests.cpp`

**Interfaces:**
- Produces: `static QString Backend::findBundled(const QString &directory, const QString &name)` — `QStandardPaths::findExecutable(name, {directory})`, empty when absent.
- Produces: `static QStringList Backend::downloadArguments(const QString &url, const QString &name, const QString &cacheDir, const QString &format, const QString &ffmpegLocation = {})`; when `ffmpegLocation` is non-empty, insert `--ffmpeg-location <path>` before `-- <url>`.
- `resolveYtdlp`/`resolveFfmpeg` become: explicit path → `GRABBA_*` → `findBundled(QCoreApplication::applicationDirPath(), name)` → PATH.
- `download()` passes `m_ffmpeg` as `ffmpegLocation`.

- [ ] **Step 1: Write the failing tests**

Add to `GrabbaTests`:

```cpp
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
```

Drop the tautological `QVERIFY` line; it is there only to show the executable helper writes a runnable file.

- [ ] **Step 2: Run tests to verify they fail**

Run: `bin/build && cd build/grabba_tests && qmake6 ../../tests/grabba_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./grabba_tests findBundledFindsAnExecutableBesideTheApp downloadArgumentsAddFfmpegLocation`

Expected: compile errors, `findBundled` missing and `downloadArguments` takes four arguments.

- [ ] **Step 3: Implement the helpers**

In `src/backend.h` add `#include <QStandardPaths>` only in the `.cpp`; declare `findBundled` and the fifth `downloadArguments` parameter. In `src/backend.cpp`:

```cpp
QString Backend::findBundled(const QString &directory, const QString &name)
{
    return QStandardPaths::findExecutable(name, {directory});
}
```

`resolveYtdlp`/`resolveFfmpeg`: keep the explicit and environment checks, then
`const QString bundled = findBundled(QCoreApplication::applicationDirPath(), "yt-dlp");`
and return it when non-empty before falling back to `findExecutable(name)`.

`downloadArguments`: after the `-o` value and before `-- url`, append
`{"--ffmpeg-location", ffmpegLocation}` when `ffmpegLocation` is non-empty.
`download()` calls `downloadArguments(m_url, m_fileName, cacheDir, m_downloadFormat, m_ffmpeg)`.

- [ ] **Step 4: Run the tests to verify they pass**

Run the Step 2 command. Expected: both PASS.

- [ ] **Step 5: Run the full suite**

Run: `bin/test`. Expected: green.

- [ ] **Step 6: Commit**

```bash
git add src/backend.h src/backend.cpp tests/grabba_tests.cpp
git commit -m "Find bundled yt-dlp and ffmpeg beside the app"
```

---

### Task 2: In-App yt-dlp Updater

**Files:**
- Modify: `src/backend.h`, `src/backend.cpp`
- Modify: `src/Main.qml`
- Test: `tests/grabba_tests.cpp`, `tests/ui_tests.cpp`

**Interfaces:**
- Produces: `Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)`
- Produces: `Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateMessageChanged)`
- Produces: `Q_INVOKABLE void updateYtdlp()`
- Produces QML object names: `updateYtdlpButton`, `updateMessageLabel`.
- Behaviour: refuses while `busy()` or `updating`; runs `m_ytdlp -U` with a
  120-second timeout; success message is the last non-empty output line (or
  "yt-dlp is up to date."), failure is the first error line (or
  "yt-dlp could not be updated."), timeout is "yt-dlp update timed out.";
  `resolve()`/`download()` refuse while updating and `canDownload()` is false.

- [ ] **Step 1: Write the failing backend tests**

Add to `GrabbaTests` (use `fakeYtdlp` with a body that answers `-U`):

```cpp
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
```

- [ ] **Step 2: Run them to verify they fail**

Run: `bin/build && cd build/grabba_tests && qmake6 ../../tests/grabba_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./grabba_tests updateYtdlpReportsUpToDate updateYtdlpReportsAnUpdate updateYtdlpReportsFailure updateYtdlpIsRefusedWhileDownloading`

Expected: compile errors, `updateYtdlp` missing.

- [ ] **Step 3: Implement the backend updater**

Add the properties, getters, signal, `QProcess m_updateProcess`, `QTimer m_updateTimeout`, `bool m_updating`, `QString m_updateMessage`. `updateYtdlp()` returns early when `busy()`, `m_updating`, or `m_ytdlp.isEmpty()`. In the constructor connect `finished`, `errorOccurred`, and timeout. Use a `bool m_updateTimedOut` so the kill's `finished` reports the timeout message once. Read combined output with `readAllStandardOutput()` then `readAllStandardError()`, pick the last non-empty line, and trim. Emit `updatingChanged`/`updateMessageChanged` around every transition. Add `if (m_updating) return;` to `resolve()`/`download()` and `!m_updating` to `canDownload()`.

- [ ] **Step 4: Run the backend tests to verify they pass**

Run the Step 2 command. Expected: all four PASS.

- [ ] **Step 5: Write the failing UI tests**

Extend the `Fixture` fake with a fifth shell case and an `updateAnswer` argument (default `echo 'yt-dlp is up to date (2026.12.01)'`), then add:

```cpp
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
```

- [ ] **Step 6: Run the UI tests to verify they fail**

Run: `bin/build && cd build/ui_tests && qmake6 ../../tests/ui_tests.pro && make -j"$(nproc)" && QT_QPA_PLATFORM=offscreen ./ui_tests updateYtdlpButtonShowsTheResult updateYtdlpButtonIsDisabledWhileDownloading`

Expected: FAIL, the objects are null.

- [ ] **Step 7: Add the QML**

In the footer row, after `openFolderButton` and before the spacer:

```qml
Button {
    id: updateYtdlpButton
    objectName: "updateYtdlpButton"
    text: backend.updating ? qsTr("Updating…") : qsTr("Update yt-dlp")
    flat: true
    enabled: !backend.busy && !backend.updating
    onClicked: backend.updateYtdlp()
}
```

After the footer `RowLayout`, add:

```qml
Label {
    objectName: "updateMessageLabel"
    text: backend.updateMessage
    visible: text.length > 0
    Layout.fillWidth: true
    wrapMode: Text.Wrap
    color: "#c8c8d0"
    font.pixelSize: 13
}
```

- [ ] **Step 8: Run the whole suite**

Run: `bin/test`. Expected: green, including the existing shortcut and destination tests.

- [ ] **Step 9: Commit**

```bash
git add src/backend.h src/backend.cpp src/Main.qml tests/grabba_tests.cpp tests/ui_tests.cpp
git commit -m "Add an in-app yt-dlp updater"
```

---

### Task 3: Windows Console Output Without Breaking Redirection

**Files:**
- Modify: `src/main.cpp`

**Interfaces:**
- On Windows, `argc > 1` attaches to the parent console only when stdout or
  stderr has no usable inherited handle; a redirected file/pipe is left alone.
- No Linux-visible behaviour change.

- [ ] **Step 1: Implement the console helper**

Add under `#ifdef Q_OS_WIN` (include `<windows.h>` and `<cstdio>`):

```cpp
void attachConsoleIfNeeded(int argc)
{
    if (argc <= 1)
        return;
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    const HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    const bool outUsable = out && out != INVALID_HANDLE_VALUE &&
                           GetFileType(out) != FILE_TYPE_UNKNOWN;
    const bool errUsable = err && err != INVALID_HANDLE_VALUE &&
                           GetFileType(err) != FILE_TYPE_UNKNOWN;
    if (outUsable && errUsable)
        return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    if (!outUsable)
        std::freopen("CONOUT$", "w", stdout);
    if (!errUsable)
        std::freopen("CONOUT$", "w", stderr);
}
```

Call `attachConsoleIfNeeded(argc);` as the first statement in `main`, before
`parseCli`. Provide an empty inline function on non-Windows or wrap the call in
`#ifdef Q_OS_WIN`.

- [ ] **Step 2: Build and run the suite**

Run: `bin/test`. Expected: green; the Windows path is compile-checked by the
workflow later, and the manual checklist in Task 9 exercises `--help` and
`--json > out.json`.

- [ ] **Step 3: Commit**

```bash
git add src/main.cpp
git commit -m "Show CLI output in a Windows terminal"
```

---

### Task 4: Application Icon

**Files:**
- Create: `packaging/windows/grabba.ico`
- Modify: `grabba.pro`

**Interfaces:**
- `RC_ICONS = packaging/windows/grabba.ico` in `grabba.pro` (Windows-only
  effect; harmless on Linux).
- The Inno Setup script uses the same file for `SetupIconFile`.

- [ ] **Step 1: Generate the icon**

```bash
mkdir -p packaging/windows
magick -background none pkgbuild/grabba.svg \
  -define icon:auto-resize=256,128,64,48,32,24,16 \
  packaging/windows/grabba.ico
identify packaging/windows/grabba.ico
```

Expected: `identify` lists the requested sizes.

- [ ] **Step 2: Embed it in the exe**

Add to `grabba.pro`:

```qmake
win32: RC_ICONS = packaging/windows/grabba.ico
```

- [ ] **Step 3: Build and test**

Run: `bin/test`. Expected: green.

- [ ] **Step 4: Commit**

```bash
git add packaging/windows/grabba.ico grabba.pro
git commit -m "Give the Windows exe an icon"
```

---

### Task 5: Stage yt-dlp, ffmpeg, and Licences in CI

**Files:**
- Modify: `.github/workflows/windows.yml`
- Create: `packaging/windows/licenses/yt-dlp.txt` (Unlicense text)
- Create: `packaging/windows/licenses/README.txt` (component list and source URLs)
- Create: `packaging/windows/licenses/qt/` (LGPLv3, GPLv3, and a README)

**Interfaces:**
- The staged `dist/grabba/` gains `yt-dlp.exe`, `ffmpeg.exe`, `ffprobe.exe`,
  `licenses/yt-dlp.txt`, `licenses/ffmpeg/LICENSE.txt`,
  `licenses/ffmpeg/SOURCE-OFFER.txt`, `licenses/qt/`, and the app `LICENSE`.
- Checksums are verified before anything is copied; a mismatch throws.

- [ ] **Step 1: Write the licence files**

Create `packaging/windows/licenses/yt-dlp.txt` with the Unlicense text,
`packaging/windows/licenses/README.txt` listing Grabba (MIT), Qt (LGPLv3, see
`qt/`), yt-dlp (Unlicense), and ffmpeg (GPLv3, see `ffmpeg/`), with each
component's source URL, and `packaging/windows/licenses/qt/` with the LGPLv3
and GPLv3 texts plus a README template containing `@QT_VERSION@`, which CI
fills with the installed Qt version and a versioned source URL.

- [ ] **Step 2: Add the dependency staging step**

After the existing Deploy step, add a PowerShell step that:

```powershell
$stage = Join-Path $env:GITHUB_WORKSPACE 'dist\grabba'

# yt-dlp: latest release, verified against SHA2-256SUMS
$headers = @{ Authorization = "Bearer $env:GITHUB_TOKEN" }
$release = Invoke-RestMethod -Headers $headers `
  https://api.github.com/repos/yt-dlp/yt-dlp/releases/latest
$tag = $release.tag_name
$base = "https://github.com/yt-dlp/yt-dlp/releases/download/$tag"
Invoke-WebRequest "$base/yt-dlp.exe" -OutFile (Join-Path $stage 'yt-dlp.exe')
$sums = Invoke-WebRequest "$base/SHA2-256SUMS" | Select-Object -ExpandProperty Content
$line = ($sums -split "`n" | Where-Object { $_ -match 'yt-dlp\.exe\s*$' } | Select-Object -First 1)
if (-not $line) { throw "yt-dlp.exe is not listed in SHA2-256SUMS" }
$expected = ($line -split '\s+')[0]
$actual = (Get-FileHash (Join-Path $stage 'yt-dlp.exe') -Algorithm SHA256).Hash.ToLower()
if ($actual -ne $expected.ToLower()) { throw "yt-dlp checksum mismatch" }

# ffmpeg: pinned Gyan essentials build
$ffmpegUrl = $env:FFMPEG_URL
$ffmpegSha = $env:FFMPEG_SHA256
$zip = Join-Path $env:RUNNER_TEMP 'ffmpeg.zip'
Invoke-WebRequest $ffmpegUrl -OutFile $zip
if ((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower() -ne $ffmpegSha.ToLower()) {
  throw "ffmpeg checksum mismatch"
}
Expand-Archive $zip -DestinationPath (Join-Path $env:RUNNER_TEMP 'ffmpeg') -Force
$bin = Get-ChildItem (Join-Path $env:RUNNER_TEMP 'ffmpeg') -Recurse -Filter ffmpeg.exe | Select-Object -First 1
if (-not $bin) { throw "ffmpeg.exe not found in the archive" }
Copy-Item $bin.FullName $stage
Copy-Item (Join-Path $bin.DirectoryName 'ffprobe.exe') $stage
$root = $bin.DirectoryName | Split-Path -Parent
New-Item -ItemType Directory (Join-Path $stage 'licenses\ffmpeg') -Force | Out-Null
Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'licenses\ffmpeg\LICENSE.txt')
@"
ffmpeg build: $ffmpegUrl
ffmpeg source: https://ffmpeg.org/download.html
Grabba offers, for three years from the release date, to provide the
corresponding source for this ffmpeg build on request through
https://github.com/tonyserranodev/grabba/issues
"@ | Set-Content (Join-Path $stage 'licenses\ffmpeg\SOURCE-OFFER.txt')

# Qt notices: copy the vendored licence directory
$qtLicenses = Join-Path $env:GITHUB_WORKSPACE 'packaging\windows\licenses\qt'
if (-not (Test-Path $qtLicenses)) { throw "the vendored Qt licence directory is missing" }
Copy-Item $qtLicenses (Join-Path $stage 'licenses\qt') -Recurse
$qtReadme = Join-Path $stage 'licenses\qt\README.txt'
(Get-Content $qtReadme -Raw) -replace '@QT_VERSION@', $env:QT_VERSION | Set-Content $qtReadme -NoNewline
if (Select-String -Path $qtReadme -Pattern '@QT_VERSION@' -Quiet) { throw "Qt version placeholder remains" }

Copy-Item (Join-Path $env:GITHUB_WORKSPACE 'packaging\windows\licenses\yt-dlp.txt') (Join-Path $stage 'licenses')
Copy-Item (Join-Path $env:GITHUB_WORKSPACE 'packaging\windows\licenses\README.txt') (Join-Path $stage 'licenses')
Copy-Item (Join-Path $env:GITHUB_WORKSPACE 'LICENSE') (Join-Path $stage 'licenses\grabba.txt')
foreach ($f in 'yt-dlp.exe','ffmpeg.exe','ffprobe.exe','licenses\grabba.txt','licenses\README.txt','licenses\ffmpeg\LICENSE.txt','licenses\ffmpeg\SOURCE-OFFER.txt','licenses\qt\README.txt','licenses\qt\LGPL-3.0-only.txt') {
  if (-not (Test-Path (Join-Path $stage $f))) { throw "staged folder is missing $f" }
}
```

Set `FFMPEG_URL` and `FFMPEG_SHA256` as job-level `env` values, pinned to a
specific Gyan.dev essentials release fetched from the project's GitHub release
mirror at implementation time. Set `GITHUB_TOKEN: ${{ secrets.GITHUB_TOKEN }}`
for the API call.

- [ ] **Step 3: Update the leak/assertion step**

Add `yt-dlp.exe`, `ffmpeg.exe`, `ffprobe.exe`, and `licenses/` to the staged
assertions; keep the repository-leak check unchanged.

- [ ] **Step 4: Verify locally what can be verified**

Run: `python -c "import yaml; yaml.safe_load(open('.github/workflows/windows.yml'))" && bin/test`

Expected: valid YAML; Linux suite green. The download itself is exercised in Task 9.

- [ ] **Step 5: Commit**

```bash
git add .github/workflows/windows.yml packaging/windows/licenses
git commit -m "Stage yt-dlp, ffmpeg, and licences for Windows"
```

---

### Task 6: Inno Setup Installer

**Files:**
- Create: `packaging/windows/grabba.iss`
- Modify: `.github/workflows/windows.yml`

**Interfaces:**
- `GRABBA_VERSION` comes from `kVersion` in `src/main.cpp`.
- Output: `dist/installer/Grabba-Setup-<version>.exe`; artifact `Grabba-Setup`.
- Installer values: `PrivilegesRequired=lowest`,
  `DefaultDirName={localappdata}\Programs\Grabba`, fixed `AppId`.

- [ ] **Step 1: Write the installer script**

`packaging/windows/grabba.iss`:

```iss
#define AppName "Grabba"
#define AppVersion GetEnv("GRABBA_VERSION")
#if AppVersion == ""
  #error GRABBA_VERSION is not set
#endif

[Setup]
AppId={{4417084E-E290-46FA-B72D-A595814AAEDB}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Grabba
AppPublisherURL=https://github.com/tonyserranodev/grabba
AppSupportURL=https://github.com/tonyserranodev/grabba/issues
DefaultDirName={localappdata}\Programs\Grabba
DefaultGroupName=Grabba
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\..\dist\installer
OutputBaseFilename=Grabba-Setup-{#AppVersion}
SetupIconFile=grabba.ico
UninstallDisplayIcon={app}\grabba.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
CloseApplicationsFilter=grabba.exe
LicenseFile=..\..\LICENSE

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "..\..\dist\grabba\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\Grabba"; Filename: "{app}\grabba.exe"; WorkingDir: "{app}"
Name: "{userdesktop}\Grabba"; Filename: "{app}\grabba.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\grabba.exe"; Description: "Run Grabba"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{app}"
```

- [ ] **Step 2: Add the version extraction and installer build to CI**

After the dependency staging step:

```powershell
$match = Select-String -Path 'src\main.cpp' -Pattern 'kVersion\[\]\s*=\s*"([^"]+)"'
if (-not $match) { throw "kVersion not found in src\main.cpp" }
$version = $match.Matches[0].Groups[1].Value
"GRABBA_VERSION=$version" | Out-File -FilePath $env:GITHUB_ENV -Append -Encoding utf8

$iscc = (Get-Command iscc.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
  choco install innosetup --no-progress -y
  $iscc = 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe'
}
if (-not (Test-Path $iscc)) { throw "ISCC.exe not found" }
& $iscc /Qp 'packaging\windows\grabba.iss'
if ($LASTEXITCODE -ne 0) { throw "ISCC failed" }
if (-not (Test-Path "dist\installer\Grabba-Setup-$version.exe")) {
  throw "the installer was not produced"
}
```

Upload a `Grabba-Setup` artifact from `dist\installer` in addition to the
existing `Grabba-Windows` artifact.

- [ ] **Step 3: Verify locally what can be verified**

Run: `python -c "import yaml; yaml.safe_load(open('.github/workflows/windows.yml'))" && bin/test`

Expected: valid YAML; Linux suite green. The installer compiles on the runner in Task 9.

- [ ] **Step 4: Commit**

```bash
git add packaging/windows/grabba.iss .github/workflows/windows.yml
git commit -m "Build a per-user Windows installer"
```

---

### Task 7: GitHub Release on Tags

**Files:**
- Modify: `.github/workflows/windows.yml`

**Interfaces:**
- Trigger adds `push.tags: ['v*']`; job permission `contents: write`.
- On a tag, the tag must equal `v` + `kVersion`.
- Assets: `Grabba-Setup-<version>.exe` and `Grabba-Windows.zip`.
- Pushes to `main` keep artifacts; only tags publish.

- [ ] **Step 1: Add the trigger, permission, and release step**

```yaml
on:
  push:
    branches: [main]
    tags: ['v*']
  pull_request:
    branches: [main]
  workflow_dispatch:

permissions:
  contents: write
```

At the end of the job, with `if: startsWith(github.ref, 'refs/tags/v')`:

```powershell
$version = $env:GRABBA_VERSION
if ($env:GITHUB_REF_NAME -ne "v$version") {
  throw "tag $env:GITHUB_REF_NAME does not match version $version"
}
Compress-Archive -Path 'dist\grabba' -DestinationPath 'Grabba-Windows.zip' -Force
gh release create $env:GITHUB_REF_NAME `
  "dist\installer\Grabba-Setup-$version.exe" `
  'Grabba-Windows.zip' `
  --title "Grabba $version" `
  --notes "Windows installer and portable folder. The installer needs no admin rights and bundles yt-dlp and ffmpeg. SmartScreen warns because the build is unsigned: More info, then Run anyway."
```

Pass `GH_TOKEN: ${{ secrets.GITHUB_TOKEN }}`. Do not run this step during the
plan; Task 9 leaves the tag to the person.

- [ ] **Step 2: Verify the YAML**

Run: `python -c "import yaml; yaml.safe_load(open('.github/workflows/windows.yml'))" && bin/test`

Expected: valid YAML; green suite.

- [ ] **Step 3: Commit**

```bash
git add .github/workflows/windows.yml
git commit -m "Publish Windows installers on version tags"
```

---

### Task 8: Documentation

**Files:**
- Modify: `README.md`
- Modify: `packaging/windows/README-WINDOWS.txt`

**Interfaces:**
- No code interfaces; copy only. The readme must not mention winget or PATH.

- [ ] **Step 1: Rewrite the Windows readme**

Cover: the installer includes everything; the portable folder is the
no-install alternative; SmartScreen's More info → Run anyway; the **Update
yt-dlp** button; samples in `%USERPROFILE%\Samples`; settings in
`%APPDATA%\grabba`; uninstall keeps both; the CLI examples and that
`--json > out.json` writes a file.

- [ ] **Step 2: Update the README Windows section**

Point at `https://github.com/tonyserranodev/grabba/releases/latest`, the
installer first and the portable zip second, no winget/PATH requirements, and
the update button.

- [ ] **Step 3: Check the copy and run the suite**

Run: `grep -ri "winget\|on PATH" packaging/windows/README-WINDOWS.txt README.md; bin/test`

Expected: no matches; suite green.

- [ ] **Step 4: Commit**

```bash
git add README.md packaging/windows/README-WINDOWS.txt
git commit -m "Document the Windows installer"
```

---

### Task 9: Run the Workflow and Verify the Installer

**Files:**
- No new files; fix `.github/workflows/windows.yml` or the `.iss` if the run
  reveals a defect, with a fix commit each time.

**Interfaces:**
- Consumes: the pushed branch, `gh`, `innoextract`.

- [ ] **Step 1: Push the branch and dispatch**

```sh
git push -u origin feature/windows-installer
gh workflow run windows.yml --ref feature/windows-installer
gh run list --workflow=windows.yml --limit 1
```

Expected: a queued/running run.

- [ ] **Step 2: Watch and fix**

Run: `gh run watch <run-id>`. Expected: success. On failure, read the log, fix,
commit, push, and re-dispatch. Common failure points: the aqt Qt variant, the
Qt `LICENSES` path, the ffmpeg archive layout, Inno Setup not on PATH.

- [ ] **Step 3: Download and inspect the artifacts**

```sh
gh run download <run-id> -n Grabba-Setup -D /tmp/opencode/setup
gh run download <run-id> -n Grabba-Windows -D /tmp/opencode/portable
ls -lh /tmp/opencode/setup
innoextract --list /tmp/opencode/setup/Grabba-Setup-*.exe | head -40
```

Assert: the installer exists and is a plausible size (tens of megabytes, not a
few kilobytes); the portable folder has `grabba.exe`, `yt-dlp.exe`,
`ffmpeg.exe`, `ffprobe.exe`, `platforms/qwindows.dll`, `licenses/qt/`, and the
readme; no `build/`, `tests/`, `.git/`, or `docs/`.

- [ ] **Step 4: Hand over the test checklist**

Report the run URL and the manual checklist for the Windows machine: install
(no UAC), launch from Start Menu, download a WAV, press **Update yt-dlp**,
uninstall, confirm samples and settings remain, and run
`grabba.exe --json <url> > out.json` from PowerShell to confirm the redirect.

- [ ] **Step 5: Commit any fixes and re-verify**

Each workflow fix: commit, push, re-dispatch, re-inspect. Done when one clean
run produces an installer and portable folder passing every assertion.

- [ ] **Step 6: Leave the release to the person**

Report the exact command:

```sh
git tag v0.1.0 && git push origin v0.1.0
```

Do not run it. The tag publishes the GitHub Release; that is the person's call.
