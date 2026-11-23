# Grabba — format picker: audio for the DAW, video on demand

2026-11-22 · status: draft · amends: 2026-11-21-grabba-design.md

## Intent

Grabba exists to feed a DAW. The best audio stream on YouTube is Opus or M4A
inside a webm/mp4 container, which DAWs do not import, so an audio download
must be decoded to a DAW-native file. WAV is the default target and FLAC the
alternative; both are pure decodes of the already-lossy stream — no second
lossy generation, ever. Video stays available for the occasions it is wanted,
with the resolution chosen.

## Amendment to the original design

The original spec's non-goals listed "audio-only extraction (mp3/m4a), format
pickers, or resolution caps." This design replaces that line: audio-only
download and a format/resolution picker are now goals. Everything else in the
original spec stands, including "no re-encoding": Opus→WAV/FLAC is a decode,
not a re-encode, and video merging is untouched.

## The picker

A "Format" row under the file name, a dropdown, keyboard-driven (Tab into it,
arrows to move, Enter to pick):

```
Audio · WAV      ← default, every launch
Audio · FLAC
Video · Best
Video · 2160p
Video · 1440p
Video · 1080p
Video · 720p
Video · 480p
```

"Video · Best" means no height cap (whatever the source offers); the capped
entries use `[height<=N]`. Each window starts at Audio · WAV; nothing is
persisted between launches.

## Under the hood

Format ids: `audio-wav`, `audio-flac`, `video-best`, `video-2160p`,
`video-1440p`, `video-1080p`, `video-720p`, `video-480p`. `Backend` gains a
`format` property (default `audio-wav`) and `downloadArguments` takes it:

- Audio: `yt-dlp --newline --no-playlist --no-warnings
  -f bestaudio/best -x --audio-format wav -o "<cache>/<name>.%(ext)s" -- <url>`
  (`flac` likewise). `-x` extracts the audio and `--audio-format` picks the
  target — `bestaudio/best` is yt-dlp's own audio pattern: the best audio-only
  stream, falling back to the best combined stream, from which `-x` extracts.
  ffmpeg does the decode. The audio command keeps the same
  `--progress-template "download:grabba:%(...)s/..."` as video (abbreviated
  above): an audio stream still reports downloaded/total/speed/eta, so the
  bar, speed, and ETA behave exactly like video's download phase. Builder
  check settled this — the template stays for every format.
- Video best: unchanged from the original spec:
  `-f "bestvideo*+bestaudio/best"`.
- Video capped: `-f "bestvideo*[height<=N]+bestaudio/best[height<=N]"`.

Never `--merge-output-format`; never a forced container for video.

ffmpeg is required for every format now (merge for video, decode for audio),
so the missing-ffmpeg error applies to all downloads.

Stage labels adapt to the mode: audio downloads start in the `audio` stage
(the first `[download] Destination:` line no longer says `video`), and
`[ExtractAudio]` shows a converting status at 100% while ffmpeg decodes. The
longer 10-minute watchdog covers silent post-processing (merge and decode)
exactly as it covers merges today.

`.wav` and `.flac` need nothing new: `%(ext)s` produces them, the produced-file
search already takes any extension, and the no-replace move is untouched.

## CLI

Audio is the default, matching the window:

```sh
grabba <url>                     # Audio · WAV
grabba <url> --flac              # Audio · FLAC
grabba <url> --wav               # Audio · WAV, explicit
grabba <url> --video             # Video · Best
grabba <url> --video 720         # Video · 720p (2160|1440|1080|720|480)
grabba <url> --video best        # same as bare --video
grabba <url> --json               # adds "format" to the JSON object
```

An unknown `--video` value or an unknown flag is a usage error (exit 2). The
JSON object gains `"format": "<id>"` (e.g. `audio-wav`, `video-720p`) alongside
`path`, `title`, and `name`.

## Approaches considered

- **A — one dropdown with all eight entries (chosen).** One control, one
  decision, keyboard-friendly, matches the single-column window. Two controls
  (kind + quality) buy flexibility nothing here uses, for twice the clicking.
- **B — segmented buttons.** Eight options do not fit a button row; a
  dropdown is the honest control.
- **C — keep native Opus/M4A and skip conversion.** Best "purity", but DAWs
  do not import opus/webm, and the person said these files go into a DAW.

## Non-goals

- Bitrate/format conversion beyond WAV/FLAC (no MP3 — that adds a lossy
  generation).
- Re-encoding video, forcing video containers, or downloading audio *and*
  video together.
- Persisting the last-chosen format between windows.
- Playlists, channels, batch queues (unchanged from the original spec).

## Docs and tests

- The README documents the picker, the CLI flags, and the audio story: the
  best audio stream, decoded to WAV/FLAC, no second lossy generation.
- `src/skill/SKILL.md` gains `--flac` and `--video [N]`.
- Tests: format defaults to `audio-wav`; each format builds its exact
  arguments (`bestaudio*`, `--audio-format`, `[height<=N]` selector, no
  `--merge-output-format`); audio stage starts at `audio` and `[ExtractAudio]`
  shows converting; a fake downloads a `.wav`; the CLI maps `--flac`,
  `--video`, `--video 720`, rejects `--video 999`, and `--json` carries the
  format; the picker drives end-to-end in the UI tests and the screenshot
  shows the Format row.

## What is left to the builder

- The dropdown's exact visual styling within the Omarchy theme.
- Whether `--video` accepts an optional value attached (`--video=720`).
- The converting status line's exact wording.
