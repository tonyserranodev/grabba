# Grabba — design

2026-11-21 · approved approach: A (single-window downloader) · status: approved

## Intent

A one-window Omarchy app that turns a YouTube link into the best-quality video
file available, named by the person downloading it, in `~/Samples`. It exists
because the current path is remembering `yt-dlp` flags and typing a full output
path, or using a website covered in ads.

The same binary also runs headless, so an agent or a script can hand it a URL
and get back the path of the file it wrote.

## Goals

- Paste a link, get the video's title as the default file name, edit it if
  wanted, and download with one key.
- Best quality the source offers: best separate video and audio streams,
  merged without re-encoding, in whatever container fits those codecs.
- Save into `~/Samples`, which the window shows. No file picker, no path typing.
- Keyboard first: Space downloads, Esc cancels, Q quits, `?` lists shortcuts.
- Progress that means something while downloading, and a clear error when
  something fails.
- Follow the Omarchy accent and window rounding live, and the language picked
  under Setup > Language.
- A CLI: `grabba <url> --name "..." --json` for scripts and agents.
- Installed as a package with a launcher entry and icon.

## Non-goals

- Playlists, channels, or batch queues.
- Audio-only extraction (mp3/m4a), format pickers, or resolution caps.
- Subtitles, thumbnails, or metadata sidecars.
- A configurable destination, settings window, or history.
- Cookies, logins, or age-gated content.
- Resuming an interrupted download after the app exits.
- Single-instance behavior: each `grabba open` is its own window and process,
  with no IPC to find or raise a running one.

## Anti-goals

- Silently overwriting a file that already exists in `~/Samples`.
- Falling back to a worse combined stream when separate streams are available.
- Freezing the window while yt-dlp works.
- Hanging forever on a bad link, a dead network, or no terminal.
- Quietly doing less when `yt-dlp` or `ffmpeg` is missing.

## Constraints

- Omarchy app conventions: Qt 6, qmake6, C++17, Qt Quick with the Material dark
  style, no CMake, flat `src/`.
- Verified on this machine: Qt 6.12.0, yt-dlp 2026.10.26, ffmpeg, and hyprctl
  are installed; `~/Samples` already exists.
- The destination is fixed at `~/Samples`. `$HOME` is resolved at runtime.
- `ffmpeg` is required for merging separate streams; yt-dlp 2026.10 needs it.
- MIT license, with attribution to Omacut/Monologue for the theme, translator,
  and build templates they provide.

## Approaches considered

- **A — one-window downloader, one download at a time.** Chosen. Small surface:
  one link, one name, one progress bar. Everything else is a later request.
- **B — same window plus a queue.** Better for batches, but adds a list view,
  per-item state, retries, and ordering. The second download is usually a
  different request, so this is deferred.
- **C — drag and drop only.** Pleasant but loses the main way a link arrives:
  the clipboard. A drop target can be added later without changing the design.

## The window

```text
┌ Grabba ───────────────────────────────────────┐
│                                                │
│  YouTube link                                  │
│  ┌──────────────────────────────────────────┐  │
│  │ https://www.youtube.com/watch?v=…        │  │
│  └──────────────────────────────────────────┘  │
│                                                │
│  File name                                     │
│  ┌──────────────────────────────────────────┐  │
│  │ How to Cook Everything                    │  │
│  └──────────────────────────────────────────┘  │
│                                                │
│  Saving to ~/Samples                           │
│  ██████████████████░░░░░░░░░░  63%  ETA 0:12   │
│                                                │
│  [ Download ]                         Space    │
│                                                │
└────────────────────────────────────────────────┘
```

The window is a single column, about 720×520, minimum 560×420. The URL field
is focused at launch. The name field starts disabled until a title resolves,
then fills with the sanitized title and selects all, so typing replaces it.

States, as one `status` property:

| State | What the window shows |
|---|---|
| Empty | URL field focused, name field disabled, Download disabled |
| Resolving | spinner beside the URL field, Download disabled |
| Ready | title-derived name in the field, Download enabled |
| Downloading | progress bar with stage, ETA and speed; Cancel button; URL and name locked |
| Done | "Saved to ~/Samples/<name>.<ext>" and an Open folder button |
| Error | the message in the window, with the field to fix still editable |

`?` toggles a shortcut overlay listing Space, Esc, Q, `?`, and Ctrl+V.
Space downloads only when focus is not in a text field, so spaces can still be
typed into the name; Enter in either field also starts the download once the
window is Ready. Q during a download asks to stop first, because stopping
leaves nothing behind (the partial download is removed) but loses the progress
made.

Each `grabba open` is a separate process and window, and each window runs one
download at a time. Two windows may download different videos concurrently;
the no-replace move into `~/Samples` keeps them from overwriting each other's
file.

## Backend (C++)

`Backend` is the app's one job. It owns no UI and uses asynchronous `QProcess`;
no threads.

Constructor injection, so tests never touch the network or the real
`~/Samples`:

```cpp
Backend(const QString &ytdlp = {}, const QString &ffmpeg = {},
        const QString &destination = {}, const QString &cacheRoot = {},
        QObject *parent = nullptr);
```

Empty arguments fall back to `QStandardPaths::findExecutable`, `$HOME/Samples`,
and `$XDG_CACHE_HOME/grabba`. `GRABBA_YTDLP` overrides the yt-dlp path for CLI
tests.

Properties exposed to QML: `url` (read/write), `title`, `fileName`
(read/write), `status` (int enum), `progress` (0–1), `stage` (video, audio,
merging), `speed`, `eta`, `outputPath`, `errorMessage`, `destination`,
`busy`, `canDownload`. Invokables: `resolve()`, `download()`, `cancel()`,
`openDestination()`.

### Resolving a title

When the URL field changes and the text parses as an `http(s)` URL, wait 700 ms
and run:

```text
yt-dlp --no-playlist --skip-download --no-warnings --print "%(title)s" -- <url>
```

Enter in the URL field resolves immediately. A 20-second timer kills a hung
resolve. On success, set `title`; set `fileName` to the sanitized title only if
the person hasn't edited the name field since the last resolve. On failure,
show the first useful stderr line and stay in Error.

`--` keeps a pasted string from being read as an option.

### Sanitizing the name

The name is a file base name, not a path: drop `/ \ : * ? " < > |` and control
characters, collapse runs of whitespace, trim leading/trailing dots and spaces,
cap at 180 UTF-8 bytes without splitting a character, and fall back to `video`
if nothing is left. yt-dlp appends the real extension.

### Downloading

1. Refuse when the URL or name is empty, when `ffmpeg` is missing (say so), or
   when any file matching `<name>.*` with a video/audio extension already
   exists in `~/Samples`. Nothing is overwritten.
2. Make a fresh directory under the cache root, e.g.
   `~/.cache/grabba/<random>/`.
3. Run:

   ```text
   yt-dlp --newline --no-playlist --no-warnings
          -f "bestvideo*+bestaudio/best"
          --progress-template "download:%(progress.downloaded_bytes)s/%(progress.total_bytes_estimate)s/%(progress.speed)s/%(progress.eta)s"
          -o "<cache dir>/<name>.%(ext)s"
          -- <url>
   ```

   No `--merge-output-format`: yt-dlp picks mp4, webm, or mkv to fit the chosen
   codecs, which is what keeps the quality highest. `bestvideo*` falls back to
   a combined stream only when the source has no separate one.

4. Read progress from `--progress-template` values plus the `[download]
   Destination:` line to tell video from audio. A second stream starts the bar
   over; the stage label (video, then audio, then merging) keeps that honest.
   `[Merger]` shows as merging at 100%.
5. When yt-dlp exits 0, find the finished file in the cache directory (ignore
   `.part` and `.ytdl`) and move it into `~/Samples` without replacing anything:
   a hard link from the cache file to the target name fails atomically if the
   target exists, then the cache copy is removed. Across filesystems, create
   the target with `O_EXCL` and copy into it. If the name was taken in the
   meantime, report "name already taken" and clean the cache.
6. On failure or cancel: kill the process, delete the cache directory, and
   leave `~/Samples` untouched.

A download that prints nothing for 120 seconds is treated as stalled: kill it,
clean the cache, and say the network stalled. A slow but live transfer keeps
printing progress, so it is never killed for being slow.

Cancelling is immediate. Quitting mid-download asks first and then cancels.

### Errors

The window says what is wrong in the person's terms: no `yt-dlp` installed,
no `ffmpeg` installed, link not understood, video unavailable, network
unreachable, name already taken, disk full. The raw yt-dlp line goes after a
short sentence, never instead of it.

## CLI

`main.cpp` parses arguments before creating the application object.

- `grabba` with no arguments — the GUI, same as `grabba open`.
- `grabba open [url]` — the GUI, optionally with the URL filled in. The
  `.desktop` file uses `Exec=grabba open %u`, so opening a YouTube link from a
  browser lands in Grabba. Every invocation is a new window.
- `grabba <url> [--name NAME] [--json]` — headless. Sets
  `QT_QPA_PLATFORM=offscreen` before `QGuiApplication`, runs the same Backend
  through a local event loop, and on success prints the final path (JSON
  `{"path": ..., "title": ..., "name": ...}` with `--json`, otherwise just the
  path). Errors go to stderr and the exit code is 1.
- `grabba --help`, `grabba --version`.
- `grabba skill install` — writes the bundled short agent skill to
  `~/.agents/skills/grabba/SKILL.md`.

Without `--name`, the CLI uses the sanitized title, the same default the GUI
offers. With `--name`, it still resolves the title first: the download needs
the same network anyway, and a resolve failure is reported and exits 1 just as
in the GUI, so `--json` always carries a real title when it succeeds.

## Project layout

```text
grabba.pro
bin/build  bin/test  bin/install
src/main.cpp  src/cli.{h,cpp}
src/backend.{h,cpp}  src/theme.{h,cpp}  src/translator.{h,cpp}
src/Main.qml  src/resources.qrc
src/i18n/en.json
src/skill/SKILL.md
tests/grabba_tests.{pro,cpp}
pkgbuild/PKGBUILD  pkgbuild/grabba.desktop  pkgbuild/grabba.svg
README.md  LICENSE  .gitignore
```

The project lives at `/home/tonys/tonydev/projects/grabba` and is `git init`'d
there. `src/` stays flat, `build/` is ignored, and no generated files are
committed.

## Theme and language

`Theme` and `Translator` come from the Omarchy templates, with their Omacut
attribution: accent read live from
`~/.local/state/omarchy/current/theme/colors.toml`, rounding from
`hyprctl -j getoption decoration:rounding`, and the language from
`~/.config/omarchy/language`. Material dark, `Material.accent: theme.accent`,
`Material.roundedScale: theme.radius`, and `Math.min(4, theme.radius)` on small
elements. Every visible string is `qsTr()`/`tr()` with `%1` placeholders.
`src/i18n/en.json` carries the English plural forms; other catalogs are added
as translations exist, and a missing string falls back to English.

## Packaging

PKGBUILD `grabba`, version 0.1.0, MIT, `depends=('qt6-base' 'qt6-declarative'
'qt6-wayland' 'yt-dlp' 'ffmpeg')`, `makedepends=('gcc' 'make')`. It installs the
binary, the license, the SVG icon, and the `.desktop` file
(`Exec=grabba open %u`, `StartupWMClass=grabba`, `Categories=AudioVideo;Utility;`).
The icon is the accent rounded square with a download arrow into a tray.

## Tests

`bin/test` builds the Qt Test binary and runs it offscreen. Fake `yt-dlp` and
`ffmpeg` shell scripts in temp directories drive the backend, following the
`Theme`/`hyprctl` pattern, so no test hits the network or the real `~/Samples`.

Cases:

- Name sanitizing: separators, control characters, trailing dots, byte cap,
  empty fallback.
- Argument building: best-stream selector, no forced container, cache output
  path, `--` before the URL.
- Title resolve success, non-zero exit, timeout, and a title that should not
  clobber an edited name.
- Download with a fake that writes a file: it lands in the destination under
  the chosen name and the cache directory is gone.
- Refusal when `<name>.<ext>` already exists.
- A target created after the pre-check is not replaced by the final move.
- Cancel kills the fake and removes the cache directory.
- A fake that prints once and then goes silent is killed by the stall watchdog
  and cleaned up.
- Progress parsing across the video and audio stages.
- Theme fallback, accent reading, live rounding, and translator language
  fallback, as in the Omarchy template tests.
- CLI `--json` output and exit codes, with `GRABBA_YTDLP` pointing at a fake.

## Safety

- Never modify or delete anything already in `~/Samples`; only add.
- All partial work happens in a cache directory that is removed on cancel or
  failure.
- The no-replace move into `~/Samples` happens only after a successful
  download, so an existing file is never replaced, even by another window.
- The chosen name is treated as a base name, never a path.

## What is left to the builder

- The exact `--progress-template` string and the stderr line chosen for each
  error class.
- Window spacing, font sizes, and the help overlay's layout.
- The icon drawing.
- Whether Done also offers "Play" beside "Open folder".
- Which extra language catalogs to ship beyond English, if any.
