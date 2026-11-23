---
name: grabba
description: Download a YouTube link at the best available quality into ~/Samples with the Grabba CLI.
---

# Grabba

Download a YouTube video at the best available quality into `~/Samples`. Video and audio are
kept as separate streams and merged without re-encoding.

Run:

```sh
grabba <url> --name "Desired name" --json
```

- `--name` sets the saved file name without its extension. Without it, the video title is used.
- `--json` prints one line: `{"path":"...","title":"...","name":"..."}`.
- Use the returned `path`: that is the finished file, ready to open or move elsewhere.
- Grabba never overwrites an existing file. If the name is taken, the command exits 1 and
  explains why on stderr. Download failures exit 1; usage errors exit 2. Errors go to stderr.
- Without `--json`, only the final path is printed to stdout.
- `grabba --help` lists every option; `grabba --version` prints the version.
