# Grabba Format Picker Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a format picker to Grabba — Audio·WAV (default) and Audio·FLAC for DAW use, plus five capped video tiers and uncapped Best — in the window and on the CLI.

**Architecture:** `Backend` owns a `format` property and builds the yt-dlp arguments per format; the CLI maps new flags onto the same ids; the window adds one dropdown. Everything else (progress, no-replace move, cancel, watchdog) is reused unchanged.

**Tech Stack:** Qt 6.12, Qt Quick Controls 2 (Material), qmake6, C++17, yt-dlp 2026.10.26 + ffmpeg.

**Spec:** `docs/superpowers/specs/2026-11-22-grabba-format-picker-design.md` (amends `2026-11-21-grabba-design.md`)

## Global Constraints

- Qt 6.12, C++17, qmake6, no CMake, flat `src/`.
- Format ids, exactly: `audio-wav`, `audio-flac`, `video-best`, `video-2160p`, `video-1440p`, `video-1080p`, `video-720p`, `video-480p`. Default everywhere: `audio-wav`.
- Audio arguments: `-f bestaudio/best -x --audio-format wav` (or `flac`).
- Video best: `-f bestvideo*+bestaudio/best` — unchanged from today.
- Video capped: `-f bestvideo*[height<=N]+bestaudio/best[height<=N]` with N = 2160, 1440, 1080, 720, 480.
- Never `--merge-output-format`; never MP3; no second lossy generation.
- Every format keeps `--newline` and the `grabba:` progress template.
- ffmpeg is required for every format; the missing-ffmpeg error applies to all.
- Every visible string is `qsTr()`/`tr()`.
- Tests run offscreen, never touch the network or the real `~/Samples`, and use fake yt-dlp scripts in temp directories.
- Commit messages are short and imperative.

## Review Focus

- An audio download still emits `grabba:` progress lines, so the bar, speed, and ETA work during the audio stream — Task 1.
- A long silent ffmpeg decode (`[ExtractAudio]`) is not killed by the 120 s network watchdog — Task 1.
- `--video junk` or conflicting format flags exit 2 with usage on stderr, never a silent wrong-format download — Task 2.
- A `.wav` landing where any `<name>.*` already exists still refuses (no-replace across formats) — Task 1.
- The window's picker ids match the backend's exactly; a mismatch would silently download WAV forever — Task 3.

---

### Task 1: Backend format support

**Files:**
- Modify: `src/backend.h`, `src/backend.cpp`
- Test: `tests/grabba_tests.cpp`

**Interfaces:**
- Consumes: existing `Backend` property/status/signal patterns; existing `downloadArguments(url, name, cacheDir)`.
- Produces:
  - `Q_PROPERTY(QString format READ format WRITE setFormat NOTIFY formatChanged)`, `QString format() const`, `void setFormat(const QString &id)`, signal `formatChanged()`. Default `audio-wav`.
  - `static QStringList downloadArguments(const QString &url, const QString &name, const QString &cacheDir, const QString &format)` — the fourth parameter is required (no default); every existing call site passes the backend's format.
  - Stage behavior: in audio formats the first `[download] Destination:` sets stage `audio` (not `video`); `[ExtractAudio]` sets stage `converting`, progress 1.0, and restarts the 10-minute post-processing watchdog (same constant as merging).

- [ ] **Step 1: Write the failing tests**

```cpp
void formatDefaultsToAudioWav()
{
    Backend backend;
    QCOMPARE(backend.format(), QStringLiteral("audio-wav"));
}

void downloadArgumentsFollowTheFormat()
{
    // audio-wav and audio-flac carry -f bestaudio/best, -x, and --audio-format;
    // video-best is the existing list; video-720p carries the height cap;
    // an unknown id falls back to video-best.
    QCOMPARE(Backend::downloadArguments(u, n, c, "audio-wav"),
             expectedAudioArgsWav);
    QCOMPARE(Backend::downloadArguments(u, n, c, "audio-flac"),
             expectedAudioArgsFlac);
    QCOMPARE(Backend::downloadArguments(u, n, c, "video-720p"),
             expectedVideo720Args); // "-f", "bestvideo*[height<=720]+bestaudio/best[height<=720]"
    QCOMPARE(Backend::downloadArguments(u, n, c, "nonsense"),
             Backend::downloadArguments(u, n, c, "video-best"));
}

void audioStageAndExtractAudioAreLabelled()
{
    // A fake downloader emitting [download] Destination: and [ExtractAudio]
    // in audio mode: first stage is "audio", then "converting" at 1.0.
}

void audioProgressLinesStillParse() { /* grabba:500/1000/2048/12 → 0.5 */ }

void audioDownloadLandsAsWavWithoutReplacing()
{
    // Fake yt-dlp writes <name>.webm, "converts" by writing <name>.wav and
    // removing the webm. Assert the destination holds <name>.wav, the cache
    // is gone, and a pre-existing <name>.flac target refuses the download.
}
```

- [ ] **Step 2: Run `bin/test` to verify it fails**

Expected: `format`/`formatChanged` and the four-argument `downloadArguments` do not exist; compile error or test failure.

- [ ] **Step 3: Implement the format property and arguments in `src/backend.{h,cpp}`**

Add the property, setter, and signal following the existing property pattern. Split argument building: an anonymous-namespace helper maps a format id to its `-f` value and, for audio, appends `-x` + `--audio-format`. `download()` passes `m_format`. In `handleDownloadOutput`, an audio format's first `Destination:` line sets `audio` instead of `video`; `[ExtractAudio]` mirrors the `[Merger]` branch (stage `converting`, progress 1.0, 10-minute watchdog restart).

- [ ] **Step 4: Run `bin/test` to verify everything passes**

Expected: all backend cases green, including the existing argument tests updated to the four-argument form.

- [ ] **Step 5: Commit**

```bash
git add src/backend.h src/backend.cpp tests/grabba_tests.cpp
git commit -m "Add download formats to the backend"
```

---

### Task 2: CLI formats

**Files:**
- Modify: `src/cli.h`, `src/cli.cpp`, `tests/grabba_tests.cpp`

**Interfaces:**
- Consumes: Task 1's `format`/`setFormat` and the shared format ids.
- Produces: `CliOptions` gains `QString format = QStringLiteral("audio-wav");`. `parseCli` maps `--wav`→`audio-wav`, `--flac`→`audio-flac`, `--video`→`video-best`, `--video 2160|1440|1080|720|480|best`→matching id (attached `--video=720` accepted too). Unknown `--video` value or conflicting format flags → usage error, exit 2, usage on stderr. `runDownload` calls `backend.setFormat(options.format)`. `--json` output gains `"format": <id>`. Help text lists the flags.

- [ ] **Step 1: Write the failing tests**

```cpp
void cliFormatFlagsReachTheBackendAndJson()
{
    // --flac: JSON "format" == "audio-flac"; fake yt-dlp records "-x" and
    // "--audio-format flac" in a marker file.
    // --video 720: JSON "format" == "video-720p"; marker contains
    // "bestvideo*[height<=720]+bestaudio/best[height<=720]".
    // bare <url>: JSON "format" == "audio-wav".
}

void cliRejectsBadFormatFlags()
{
    // --video 999 → exit 2, usage on stderr, no marker file written.
    // --flac --video → exit 2.
}
```

Extend `cliHelpAndVersion` to assert `--help` output contains `--video`.

- [ ] **Step 2: Run `bin/test` to verify it fails**

Expected: compile error (`format` not in `CliOptions`) or the new cases fail.

- [ ] **Step 3: Implement the flags in `src/cli.cpp`**

Follow the existing option loop: `--wav`/`--flac` are valueless flags; `--video` optionally consumes the next argument or an attached `=N`. Track whether any format flag was seen; a second one is a usage error. Print the updated usage lines with the existing help style.

- [ ] **Step 4: Run `bin/test` to verify everything passes**

- [ ] **Step 5: Commit**

```bash
git add src/cli.h src/cli.cpp tests/grabba_tests.cpp
git commit -m "Add format flags to the CLI"
```

---

### Task 3: The window's format picker

**Files:**
- Modify: `src/Main.qml`, `tests/ui_tests.cpp`

**Interfaces:**
- Consumes: Task 1's `backend.format`.
- Produces: a translated `Label` "Format" plus a `ComboBox` `objectName: "formatPicker"` between the file-name row and the "Saving to" row. Model entries pair a display string with the backend id exactly: `Audio · WAV`/`audio-wav` (index 0, selected at launch), `Audio · FLAC`/`audio-flac`, `Video · Best`/`video-best`, `Video · 2160p`/`video-2160p`, `Video · 1440p`/`video-1440p`, `Video · 1080p`/`video-1080p`, `Video · 720p`/`video-720p`, `Video · 480p`/`video-480p`. Picking an entry sets `backend.format`.

- [ ] **Step 1: Write the failing tests**

```cpp
void formatPickerDefaultsToAudioWav()
{
    // Ready backend, window loaded: currentIndex 0, display "Audio · WAV",
    // backend.format() == "audio-wav".
}

void formatPickerChoosesTheCappedVideo()
{
    // Select "Video · 720p" through the picker, press Space outside the
    // fields, assert the fake yt-dlp marker contains the [height<=720]
    // selector and backend.format() == "video-720p".
}
```

- [ ] **Step 2: Run `bin/test` to verify it fails**

Expected: `formatPicker` not found.

- [ ] **Step 3: Build the picker row in `src/Main.qml`**

A `ComboBox` with `textRole`-style entries; `onActivated: backend.format = <id>`; Material rounding on the small element (`Math.min(4, theme.radius)`); every display string through `qsTr()`. Nothing persists between launches — no settings storage.

- [ ] **Step 4: Run `bin/test` to verify everything passes, then look at `build/screenshot.png`**

The Format row must read cleanly under the theme with no clipped text; fix spacing until it does.

- [ ] **Step 5: Commit**

```bash
git add src/Main.qml tests/ui_tests.cpp
git commit -m "Add the format picker to the window"
```

---

### Task 4: Docs and the published screenshot

**Files:**
- Modify: `README.md`, `src/skill/SKILL.md`, `docs/screenshot.png`

**Interfaces:**
- Consumes: Task 2's CLI grammar and Task 3's picker.

- [ ] **Step 1: Update the README**

Document the picker row, the audio story (best audio stream decoded to WAV/FLAC, no second lossy generation), the new CLI flags with examples, and the video tiers. Keep every claim true against `build/grabba --help`.

- [ ] **Step 2: Update `src/skill/SKILL.md`**

Add `--flac`, `--video [N]`, and the `"format"` JSON field to the documented invocation.

- [ ] **Step 3: Publish the screenshot**

Run `bin/test` (it regenerates `build/screenshot.png`, now showing the Format row), copy it to `docs/screenshot.png`, and confirm it shows no personal data.

- [ ] **Step 4: Run `bin/test` once more; verify the README against the binary**

Expected: both suites green; `build/grabba --help` matches the README.

- [ ] **Step 5: Commit**

```bash
git add README.md src/skill/SKILL.md docs/screenshot.png
git commit -m "Document the format picker"
```

---

## Self-Review Notes

- Spec coverage: picker entries (Task 3), ids/defaults (1), audio decode + no-MP3 (1), video tiers (1), CLI grammar incl. exit 2 (2), JSON `format` (2), ffmpeg-for-all (already true; Task 1 tests audio), stage labels + post-processing watchdog (1), docs + screenshot (4), spec amendment committed with the design doc. Persistence stays out (non-goal).
- Type consistency: one `downloadArguments` four-argument signature across Tasks 1–3's call sites; format ids identical in every task.
- Proportion: four tasks; arguments and ids are the spec-pinned values, the rest is signatures and tests.
