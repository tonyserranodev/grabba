# Grabba — a Windows installer for a non-developer

2026-12-08 · status: proposed · size: project

## Intent

Hand the Windows version to someone who does not use a terminal: one
`Grabba-Setup-<version>.exe`, double-click, next, done. It installs Grabba and
everything it needs — Qt, `yt-dlp`, `ffmpeg` — with no winget, no PATH editing,
and no admin prompt. A Start Menu entry launches it, and it can keep `yt-dlp`
current by itself, because a stale `yt-dlp` is the failure the person will
actually hit.

The portable folder stays as a fallback artifact; the installer is the thing we
give the brother.

## What the person gets

1. Downloads `Grabba-Setup-<version>.exe` from the GitHub release page.
2. Windows SmartScreen says the publisher is unknown (the installer is
   unsigned); More info → Run anyway.
3. The wizard installs to `%LOCALAPPDATA%\Programs\Grabba` with no UAC prompt,
   adds a Start Menu entry, and optionally a desktop icon.
4. Double-clicking Grabba opens the window. Paste a link, name it, download.
   No other software needs installing.
5. If downloads start failing because YouTube changed, the **Update yt-dlp**
   button in the window fixes it in place.
6. Uninstalling from Apps & Features removes the program; the chosen sample
   folder and the remembered settings stay.

## Decisions

### Installer: Inno Setup 6, per-user

- Inno Setup compiles one `.exe`, supports a per-user install
  (`PrivilegesRequired=lowest`) into `%LOCALAPPDATA%\Programs\Grabba`, and gives
  a normal wizard, Start Menu entry, uninstaller, and in-place upgrades.
- Per-user is deliberate: no UAC, and the install folder is writable, which is
  what lets the bundled `yt-dlp.exe -U` replace itself.
- Fixed `AppId={{4417084E-E290-46FA-B72D-A595814AAEDB}}`; a new build over an
  old one upgrades rather than stacking.
- Uninstall removes `{app}` (including a self-updated `yt-dlp.exe` and its
  `.old` file); it does not touch `%APPDATA%\grabba` or the sample folder.

### Bundled runtime

- `yt-dlp.exe` — the official standalone Windows build, the latest release at
  build time, verified against the release's `SHA2-256SUMS`.
- `ffmpeg.exe` and `ffprobe.exe` — a pinned Gyan.dev "essentials" build,
  fetched from the GitHub release mirror (gyan.dev itself intermittently
  returns 503) and verified against a SHA-256 recorded in the workflow.
  `ffmpeg` rarely needs updating; it stays pinned.
- `licenses/` — the texts that must travel with a public release:
  - `licenses/grabba.txt` — MIT.
  - `licenses/yt-dlp.txt` — Unlicense.
  - `licenses/ffmpeg/` — the GPLv3 text and `README.txt` from the Gyan
    build, plus `SOURCE-OFFER.txt`: the exact build URL, the ffmpeg source
    URL, and a written offer to provide the corresponding source through the
    repository. This is a public release, so the URL alone is not the whole
    story; the offer file is cheap and makes the conveyance explicit.
  - `licenses/qt/` — vendored Qt licence texts: LGPLv3 and GPLv3, plus a
    README template that staging fills with the exact Qt version and a
    versioned source URL, the dynamic-linking arrangement, and Qt's
    third-party notices page. The binary Qt install has no `LICENSES/`
    directory, so the texts live in the repo instead of being copied on the
    runner.
- The staged folder also carries `README-WINDOWS.txt` and the app icon.

### App changes

- **Find the bundled binaries first.** Resolution order becomes: explicit
  constructor path (tests) → `GRABBA_YTDLP` / `GRABBA_FFMPEG` → next to
  `grabba.exe` → PATH. Add
  `static QString Backend::findBundled(const QString &directory, const QString &name)`
  so the bundled lookup is testable on Linux; `resolveYtdlp`/`resolveFfmpeg`
  call it with `QCoreApplication::applicationDirPath()`.
- **Tell yt-dlp where ffmpeg is.** `downloadArguments` gains an optional
  `const QString &ffmpegLocation = {}`; when set, append
  `--ffmpeg-location <path>`. `download()` passes the resolved `m_ffmpeg`.
  Resolve/metadata calls do not need it.
- **Update yt-dlp in place.** `Backend` gains:
  - `Q_PROPERTY(bool updating READ updating NOTIFY updatingChanged)`
  - `Q_PROPERTY(QString updateMessage READ updateMessage NOTIFY updateMessageChanged)`
  - `Q_INVOKABLE void updateYtdlp()`
  - It refuses while `busy()` or already updating; runs `m_ytdlp -U` with a
    2-minute timeout; on exit 0 the message is the last non-empty output line
    (or "yt-dlp is up to date."), otherwise the first error line. A separate
    message keeps this out of the download error/status path.
  - `resolve()` and `download()` refuse while updating, and `canDownload()` is
    false, so no second yt-dlp process runs against a file being replaced.
  - The window gets a flat **Update yt-dlp** button
    (`objectName: "updateYtdlpButton"`) beside the help button, disabled while
    busy or updating, and a small message label under the action row
    (`objectName: "updateMessageLabel"`). Download errors do not need special
    detection; the button is always there.
  - The button stays visible on every platform. If the resolved yt-dlp came
    from a package manager or a read-only folder, `-U` fails with yt-dlp's own
    explanation ("use your package manager"), which the message label shows.
    That is more useful than hiding the action, and it keeps the UI testable on
    Linux.
- **Make terminal output work without breaking redirection.** On Windows, when
  `argc > 1`, attach to the parent console only when the process has no usable
  inherited stdout/stderr. If `GetStdHandle` already points at a file or pipe
  (`GetFileType` returns `FILE_TYPE_DISK`/`FILE_TYPE_PIPE`), leave the handles
  alone so `grabba.exe <url> --json > out.json` and agent-captured output still
  work. Only when the handle is absent or unknown do
  `AttachConsole(ATTACH_PARENT_PROCESS)` and `freopen("CONOUT$", ...)`. The
  window path (`argc == 1`) is untouched.
- **Give the exe an icon.** Generate a multi-size
  `packaging/windows/grabba.ico` from `pkgbuild/grabba.svg`, add
  `RC_ICONS = packaging/windows/grabba.ico` to `grabba.pro` (Windows-only
  effect), and use it for the installer and shortcuts. Without it the Start
  Menu entry is a generic blank icon.

### Delivery: GitHub Releases

Artifacts need a GitHub login and expire; a release asset is a permanent public
link for a non-developer. The workflow gains a `v*` tag trigger. On a tag it
builds, asserts the tag equals `v` + `kVersion` from `src/main.cpp`, and
publishes a release with:

- `Grabba-Setup-<version>.exe` (primary)
- `Grabba-Windows.zip` (portable fallback)

The README links to `https://github.com/tonyserranodev/grabba/releases/latest`.
Pushes to `main` keep uploading the installer and portable folder as workflow
artifacts for testing. Tagging is the deliberate release act.

### Documentation

`packaging/windows/README-WINDOWS.txt` is rewritten to serve both deliveries.
It no longer mentions winget or PATH; it says the installer already includes
yt-dlp and ffmpeg, explains the portable folder as the no-install alternative,
describes the SmartScreen prompt, the Update yt-dlp button, where samples and
settings live, and how to uninstall. `README.md`'s Windows section points at
the latest release and the installer, with the portable zip as the fallback.
The CLI examples stay, now truthful about console output, and note that a
redirected `--json` works.

### CI

Extend `.github/workflows/windows.yml`:

1. After the existing deploy stage, fetch and verify `yt-dlp.exe` and
   `ffmpeg.exe`/`ffprobe.exe`; stage them with the licences and readme; assert
   each file exists.
2. Compile the installer with `ISCC` (install Inno Setup with Chocolatey if the
   runner does not already have it), passing `GRABBA_VERSION` extracted from
   `src/main.cpp`; assert the output exists.
3. Upload the `Grabba-Setup` artifact and keep `Grabba-Windows`.
4. On a `v*` tag, create the release with both assets (`contents: write`).

The portable artifact grows by the two bundled binaries (roughly 100 MB more);
the installer is roughly 130–200 MB compressed. Both are well within limits.

### Testing

- **Linux unit tests** cover the new logic: `findBundled` finds an
  executable in a temp directory and ignores a missing one; the explicit and
  environment paths still win; `downloadArguments` includes
  `--ffmpeg-location` when given and omits it otherwise; `updateYtdlp` reports
  updated, up-to-date, failure, and refuses while a download is running
  (fake `yt-dlp` scripts).
- **UI tests** cover the button and message: the button is disabled while
  downloading, a successful `-U` shows the message, and the existing fake
  `yt-dlp` fixture learns to answer `-U`.
- **Installer**: the CI build is the compile check; the workflow asserts the
  staged binaries, licences, and `Grabba-Setup-*.exe` exist. Installing on a
  real Windows machine is a manual step for the brother; the plan includes a
  short checklist (install, launch, download a WAV, update yt-dlp, uninstall,
  confirm samples/settings survive), plus a terminal check that
  `grabba.exe --json > out.json` writes JSON to the file rather than the
  console.
- The Linux suite stays green and unchanged as the logic gate.

## Approaches considered

- **Installer technology:** Inno Setup (chosen) — one script, per-user,
  uninstaller, upgrades, no toolchain on this Linux box. NSIS is capable but
  more low-level. WiX/MSI means admin installs and more ceremony. Unsigned MSIX
  is awkward to install without developer mode or a trusted certificate.
- **Install scope:** per-user (chosen) — no UAC, writable updater. Machine-wide
  into Program Files needs admin and makes `yt-dlp -U` fail without elevation.
- **Dependency updates:** in-app updater (chosen) — one click when YouTube
  changes, which is the recurring failure. Pinned-only makes the person wait
  for a new installer; installer-time fetch is fresh once and stale
  afterwards.
- **Delivery:** GitHub Releases (chosen) — a public permanent link, unlike
  expiring artifacts that need a GitHub account.

## Non-goals

- No code signing certificate; SmartScreen warns once, documented.
- No auto-update of Grabba itself (only yt-dlp).
- No in-app ffmpeg updates.
- No MSIX/Microsoft Store packaging.
- No machine-wide install or admin elevation.
- No Windows unit tests beyond compiling the app and the installer in CI.
- No changes to the Linux packaging (PKGBUILD) or its dependencies.

## Risks and mitigations

- **Antivirus flags the unsigned installer or the bundled yt-dlp.** Document
  the More info path; keep downloads to the official release page. Code signing
  is the real fix later.
- **A self-updated yt-dlp is replaced by an older bundled one on upgrade.**
  The build fetches the latest release, so this is unlikely; if it matters, the
  installer can skip overwriting a newer file. Keep the simple overwrite for
  now.
- **ffmpeg build URL or checksum drifts.** Pin a specific build and fail the
  build on a checksum mismatch rather than shipping an unverified binary.
- **The updater needs network and write access.** Per-user install provides
  both; failures show yt-dlp's own message.
- **`AttachConsole` output can appear after PowerShell returns the prompt.**
  Acceptable for a secondary path; the GUI is the main use.

## Calls made after the builder check

- **Windows docs:** one rewritten `README-WINDOWS.txt` serves both the
  installer and the portable folder; the winget/PATH instructions go away.
- **CLI redirection:** attach to the parent console only when no usable
  inherited stdout/stderr exists; redirected or piped `--json` keeps its
  handle.
- **Qt notices:** vendored LGPLv3/GPLv3 texts and a Qt README filled with the
  exact Qt version at staging time; the binary Qt install has no `LICENSES/`
  directory to copy.
- **ffmpeg source:** GPLv3 text, the exact build and source URLs, and a
  written `SOURCE-OFFER.txt` — not a bare URL.
- **Update button:** always visible; a package-managed or read-only yt-dlp
  reports its own explanation in the message label.

## Left to the builder

- The exact Gyan.dev ffmpeg build, its URL, and its SHA-256 (choose the current
  essentials release at implementation time and record the hash).
- Whether Inno Setup is preinstalled on `windows-latest` or needs Chocolatey
  (detect, do not guess).
- The exact wording/placement of the update message and the installer wizard
  copy, within the object names and behaviour above.
- The icon conversion command and the `.ico` sizes (16–256).
- The release notes body and whether to keep the portable zip on every release
  (yes, unless the person says otherwise).
