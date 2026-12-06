---
name: grabba
description: Download a YouTube link into the sample folder (default ~/Samples) as WAV or FLAC audio, or as video, with the Grabba CLI.
---

# Grabba

Download a YouTube link into the sample folder, which defaults to `~/Samples`. The window's
**Change…** button picks another folder and remembers it; `GRABBA_DESTINATION` overrides it for a
run, and the CLI saves where the window does. Audio is the default: the best audio stream is
decoded to WAV, or to FLAC with `--flac`. Video is available at the best quality or capped to a
height, with its streams merged without re-encoding.

Run:

```sh
grabba <url> --name "Desired name" --json
grabba <url> --flac --name "Desired name" --json
grabba <url> --video 720 --name "Desired name" --json
```

- `--wav` saves the audio as WAV (the default); `--flac` saves it as FLAC. The audio is the best
  audio stream, decoded by ffmpeg — a pure decode with no second lossy generation.
- `--video` saves the best video with no height cap. `--video 720` caps the height; the accepted
  values are `2160`, `1440`, `1080`, `720`, and `480` (or `best` for the same as bare `--video`).
- Only one format flag may be used per download.
- `--name` sets the saved file name without its extension. Without it, the video title is used.
- `--json` prints one line: `{"path":"...","title":"...","name":"...","format":"audio-wav"}`.
  `format` is one of `audio-wav`, `audio-flac`, `video-best`, `video-2160p`, `video-1440p`,
  `video-1080p`, `video-720p`, `video-480p`.
- Use the returned `path`: that is the finished file, ready to open or move elsewhere.
- Grabba never overwrites an existing file. If the name is taken, the command exits 1 and
  explains why on stderr. Download failures exit 1; usage errors exit 2. Errors go to stderr.
- Without `--json`, only the final path is printed to stdout.
- `grabba --help` lists every option; `grabba --version` prints the version.
