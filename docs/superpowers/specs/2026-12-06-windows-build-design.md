# Grabba — a Windows executable

2026-12-06 · status: proposed · size: small change

## Intent

Build Grabba for Windows and hand the person a portable zip: a folder with
`grabba.exe` plus its Qt DLLs that runs anywhere, no installer. Tested by the
person on their Windows machine; built automatically on every push by GitHub
Actions, since this Linux box has no cross-compiler or Wine and the repo
already lives on GitHub with `workflow` scope granted.

## How

- **GitHub Actions workflow** (`.github/workflows/windows.yml`) on a
  `windows-latest` runner: install Qt via `aqtinstall` (pip), clone, `qmake`
  the existing `grabba.pro`, make, `windeployqt --qmldir src` to gather the
  DLLs and QML plugins, zip, upload as a workflow artifact named
  `Grabba-Windows.zip`. Trigger: every push to `main`, plus manual dispatch.
- **Toolchain**: Qt 6.12 (matching this machine), 64-bit, MinGW — one
  install, no Visual Studio environment dance. If the MinGW 6.12 variant is
  unavailable via aqtinstall, fall back to MSVC 2022 64-bit; the choice is the
  builder's to make on the runner.
- **The zip** lays out as:

```
grabba/
  grabba.exe
  Qt DLLs + plugins (from windeployqt)
  README-WINDOWS.txt   # yt-dlp and ffmpeg must be in PATH; how to run
```

- **Runtime needs**: `yt-dlp` and `ffmpeg` on PATH — same as Linux; Grabba's
  existing errors already say when they are missing. `~/Samples` becomes the
  user's home `Samples` folder automatically, and settings land in
  `%APPDATA%\grabba`.
- **Tests stay on Linux.** The suite's fake yt-dlp scripts are POSIX shell and
  cannot run on Windows, so the Windows workflow is build + deploy + zip;
  the Linux suite remains the logic gate on every push. Porting the fakes to
  something cross-platform is future work, deliberately out of scope.

## What already works on Windows

The no-replace move guards POSIX `link()` under `Q_OS_UNIX` and uses the
atomic `NewOnly` copy elsewhere (reviewed and verified). Everything else —
QProcess, QSettings, offscreen CLI mode, the destination chooser — is plain
Qt. The Omarchy theme falls back to the accent yellow with default rounding
when Hyprland is absent, and the language falls back to English.

## Non-goals (this slice)

- No Windows installer, Start-menu entry, or exe icon embedding — later, if
  the portable zip proves itself.
- No Windows unit tests (see above).
- No code-signing (SmartScreen will warn on first run; the README explains
  "more info → run anyway").

## Approaches considered

- **A — GitHub Actions (chosen).** Zero local toolchain, repeatable on every
  push, artifact anyone can download; the repo moved to GitHub precisely when
  this became the next step.
- **B — Cross-compile on this box with MXE/MinGW Qt.** A large toolchain to
  build and keep alive, and no Wine here to smoke-test the output — all cost,
  no verification.
- **C — Build by hand on the Windows machine.** Works once, rots immediately;
  no repeatable artifact for anyone else.
