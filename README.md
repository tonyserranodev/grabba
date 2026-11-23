![Grabba](docs/screenshot.png)

# Grabba

Grabba downloads a YouTube link at the best available quality into `~/Samples`. Paste a link, give the file a name, and download — or do the whole thing from the command line. It follows the Omarchy theme, and its interface follows the Omarchy language where a translation exists, falling back to English.

Quality means the best separate video and audio streams, merged with `ffmpeg` **without re-encoding**, so you keep the original quality.

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Space` | Download |
| `Enter` | Resolve the link, or download |
| `Esc` | Cancel the current operation |
| `Q` | Quit (asks first during a download) |
| `?` / `F1` | Show or hide the shortcut help |
| `Ctrl+V` | Paste a link |

## Where files go

Downloads land in `~/Samples`. Grabba never overwrites an existing file: if a file with the same name is already there, it stops with a message instead of replacing it. Set `GRABBA_DESTINATION` to use a different folder.

A download is cancelled if it stalls — no progress for 120 seconds — so a hung transfer does not sit around forever. The final merge step is local work that can be silent, so it is allowed up to 10 minutes. Only one download runs at a time per window.

## Command line

```sh
grabba <url>                       # download headlessly, print the saved path
grabba <url> --name "My song"      # choose the file name (without extension)
grabba <url> --json                # print {"path":...,"title":...,"name":...}
grabba open [url]                  # open the window, optionally filled in
grabba --help                      # show help
grabba --version                   # show the version
grabba skill install              # install the bundled agent skill
```

Run `grabba --help` for the full option list.

## Dependencies

- `yt-dlp` — resolves and downloads the video and audio streams
- `ffmpeg` — merges those streams into the final file

Grabba is built with Qt 6 (`qt6-base`, `qt6-declarative`, `qt6-wayland`) and needs `gcc` and `make` to build from source.
