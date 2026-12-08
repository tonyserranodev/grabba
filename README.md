![Grabba](docs/screenshot.png)

# Grabba

Grabba saves a YouTube link into `~/Samples` by default. Paste a link, give the file a name, choose a format, and download — or do the whole thing from the command line. The sample folder can be changed in the window and is remembered between launches. Grabba follows the Omarchy theme, and its interface follows the Omarchy language where a translation exists, falling back to English.

The default is audio: the best audio stream, decoded to WAV for a DAW. FLAC and video at several resolutions are one choice away.

## Formats

The **Format** row under the file name lists:

| Format | What it downloads |
| --- | --- |
| `Audio · WAV` | The best audio stream, decoded to `.wav` (the default) |
| `Audio · FLAC` | The best audio stream, decoded to `.flac` |
| `Video · Best` | The best separate video and audio streams, with no height cap |
| `Video · 2160p`, `Video · 1440p`, `Video · 1080p`, `Video · 720p`, `Video · 480p` | The best video at or below that height, with the best audio |

Every window starts on `Audio · WAV`; the choice is not remembered between launches.

## Audio for a DAW

The best audio stream YouTube offers is usually Opus or M4A inside a webm or mp4 container, which most DAWs do not import. Grabba asks `yt-dlp` for `bestaudio/best` and lets `ffmpeg` decode that stream to WAV or FLAC, so the file opens directly in the DAW. That is a pure decode of the already-lossy stream: there is no second lossy generation, and Grabba never produces MP3.

## Video

`Video · Best` takes the best separate video and audio streams with no height cap. They are merged with `ffmpeg` **without re-encoding**, so the picture keeps its original quality. A capped tier is a ceiling: Grabba takes the best streams at or below it.

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Space` | Download |
| `Enter` | Resolve the link, or download |
| `Esc` | Leave a text field, close the overlay, or cancel |
| `Q` | Quit (asks first during a download) |
| `?` / `F1` | Show or hide the shortcut help |
| `Ctrl+V` | Paste a link |

While a text field is focused, `Space`, `Q` and `?` type their characters. Press `Esc` or click anywhere outside a control to leave the field; the shortcuts work again.

## Where files go

Downloads land in the sample folder, which defaults to `~/Samples`. Use **Change…** beside “Saving to” to pick another folder; Grabba remembers it for the window and the command line. `GRABBA_DESTINATION` overrides the saved choice for a run. The extension follows the chosen format: `.wav` or `.flac` for audio, and the video's container for video. Grabba never overwrites an existing file: if a file with the same name is already there, whatever its extension, it stops with a message instead of replacing it.

A download is cancelled if it stalls — no progress for 120 seconds — so a hung transfer does not sit around forever. The final merge or audio decode is local work that can be silent, so it is allowed up to 10 minutes. Only one download runs at a time per window.

## Command line

Audio WAV is the default, matching the window:

```sh
grabba <url>                       # Audio · WAV (the default)
grabba <url> --wav                 # Audio · WAV, spelled out
grabba <url> --flac                # Audio · FLAC
grabba <url> --video               # Video · Best, with no height cap
grabba <url> --video 720           # Video · 720p; also 2160, 1440, 1080, 480
grabba <url> --video=720           # the same height, value attached
grabba <url> --name "My song"      # choose the file name (without extension)
grabba <url> --json                # print {"path":...,"title":...,"name":...,"format":...}
grabba open [url]                  # open the window, optionally filled in
grabba --help                      # show help
grabba --version                   # show the version
grabba skill install               # install the bundled agent skill
```

`--video best` is the same as bare `--video`. Only one format flag may be used per download. An unknown flag, a second format flag, or an unknown `--video` height is a usage error: Grabba explains it and prints the help on stderr, then exits 2. A failed download exits 1.

Run `grabba --help` for the full option list.

## Dependencies

- `yt-dlp` — resolves and downloads the video and audio streams
- `ffmpeg` — decodes the audio to WAV or FLAC, and merges the video streams without re-encoding

Grabba is built with Qt 6 (`qt6-base`, `qt6-declarative`, `qt6-wayland`) and needs `gcc` and `make` to build from source.

## Windows

Download **Grabba-Setup-&lt;version&gt;.exe** from the [latest release](https://github.com/tonyserranodev/grabba/releases/latest) and run it. It installs for the current user — no admin prompt — with a Start Menu entry, and includes Qt, `yt-dlp`, and `ffmpeg`, so there is nothing else to install.

The release page also carries **Grabba-Windows.zip**, the portable folder for running without installing: unzip it once, keep the folder together, and run `grabba.exe` from the `grabba` folder inside.

SmartScreen warns on first run because the build is unsigned: **More info → Run anyway**. When YouTube changes and downloads start failing, press **Update yt-dlp** in the window. Downloads land in the `Samples` folder of your user folder, and settings are kept in `%APPDATA%\grabba`. The installed `README-WINDOWS.txt` repeats all of this.

On Linux, the PKGBUILD in `pkgbuild/` stays the install path.
