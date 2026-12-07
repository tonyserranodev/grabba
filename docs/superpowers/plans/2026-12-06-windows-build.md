# Windows Build Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Produce a portable Windows zip of Grabba (`grabba.exe` + Qt DLLs) automatically on every push, via GitHub Actions.

**Architecture:** One workflow file builds the existing `grabba.pro` on a Windows runner with Qt from aqtinstall, gathers runtime DLLs with `windeployqt`, and uploads the folder as an artifact. No product code changes; the Linux test suite stays the logic gate.

**Tech Stack:** GitHub Actions (`windows-latest`), aqtinstall, Qt 6.12 x64 (MinGW preferred, MSVC 2022 fallback), qmake + make, windeployqt, PowerShell `Compress-Archive`, gh CLI for verification.

**Spec:** `docs/superpowers/specs/2026-12-06-windows-build-design.md`

## Global Constraints

- Deliverable: a workflow artifact named `Grabba-Windows.zip` containing a top-level `grabba/` folder with `grabba.exe`, the Qt DLLs and plugins from `windeployqt`, and `README-WINDOWS.txt`.
- Qt 6.12, 64-bit. MinGW preferred; MSVC 2022 (with the VS environment set up) is the accepted fallback — resolve the exact aqtinstall variant on the runner.
- `windeployqt` must run against the release `grabba.exe` with `--qmldir src` so the QML Controls/Dialogs plugins are gathered.
- Triggers: `push` to `main` and `workflow_dispatch` (so any branch can be verified with `gh workflow run windows.yml --ref <branch>`).
- No product source changes in this slice; the Linux suite (`bin/test`) must stay green and untouched.
- No Windows unit tests: the suite's fake yt-dlp scripts are POSIX shell — this is a spec non-goal.
- No installer, Start-menu entry, exe icon, or code-signing — spec non-goals.
- Commit messages are short and imperative.

## Review Focus

- The zip lacks `platforms/qwindows.dll`, so the exe dies instantly with no error the person can read — Task 2 lists the zip and asserts the platform plugin.
- `windeployqt` runs against a debug or stale exe, so the DLLs don't match the shipped binary — Task 2 asserts the zip's `grabba.exe` is the release build and Qt DLLs sit beside it.
- An x86 Qt gets installed, producing an exe that won't run on modern Windows defaults — Task 1 pins x64 and Task 2 asserts a 64-bit DLL is present.
- `README-WINDOWS.txt` is written but never lands inside the zip — Task 2 asserts it.
- The workflow only triggers on `main`, so nothing can be verified before merge — Task 2 verifies a `workflow_dispatch` run on the feature branch.

---

### Task 1: The Windows workflow and the zip's readme

**Files:**
- Create: `.github/workflows/windows.yml`
- Create: `packaging/windows/README-WINDOWS.txt`
- Modify: `README.md` (a "Windows" download-and-run section)

**Interfaces:**
- Produces: the workflow at `.github/workflows/windows.yml`, artifact name `Grabba-Windows.zip`, zip root folder `grabba/`, and the readme at `packaging/windows/README-WINDOWS.txt` (copied into the zip by the workflow).
- Consumes: the existing `grabba.pro` (no source changes).

- [ ] **Step 1: Write `.github/workflows/windows.yml`**

```yaml
name: windows

on:
  push:
    branches: [main]
  workflow_dispatch:

jobs:
  build:
    runs-on: windows-latest
    steps:
      - uses: actions/checkout@v4
      - name: Install Qt       # aqtinstall; resolve the 6.12 x64 variant on the runner
        run: |
          python -m pip install aqtinstall
          aqt list-qt windows desktop            # pick the exact 6.12 arch id from here
          aqt install-qt windows desktop 6.12.<patch> win64_mingw -O C:\Qt
          # MinGW toolchain if the Qt variant needs it:
          # aqt install-tool windows desktop tools_mingw <tool-id> -O C:\Qt
      - name: Build
        run: |
          cd ${{ github.workspace }}
          C:\Qt\6.12.<patch>\win64_mingw\bin\qmake.exe grabba.pro
          mingw32-make -j2
      - name: Deploy
        run: |
          C:\Qt\6.12.<patch>\win64_mingw\bin\windeployqt.exe --release --qmldir src release\grabba.exe
      - name: Package
        run: |
          mkdir grabba
          Copy-Item release\* grabba\ -Recurse
          Copy-Item packaging\windows\README-WINDOWS.txt grabba\
          Compress-Archive grabba Grabba-Windows.zip
      - uses: actions/upload-artifact@v4
        with:
          name: Grabba-Windows.zip
          path: Grabba-Windows.zip
```

The `<patch>`/variant placeholders are resolved by running `aqt list-qt windows desktop --arch 6.12.<latest>` on the runner and choosing the MinGW x64 arch (fall back to `msvc2022_64`, adding the VS developer environment via `ilammy/msvc-dev-cmd@v1` and building with `nmake`). Keep every step idempotent and fail loudly on missing variants — never guess a Qt id silently.

- [ ] **Step 2: Write `packaging/windows/README-WINDOWS.txt`**

Plain text, covering: what Grabba is (YouTube → best audio WAV/FLAC or video, into the `Samples` folder of your user folder); the two requirements with install commands (`winget install yt-dlp.yt-dlp` and `winget install Gyan.FFmpeg`, then reopen the terminal); how to run (`grabba.exe`, or `grabba.exe <url> --json` from a terminal); the SmartScreen warning (More info → Run anyway, because the exe is unsigned); and that changing the save folder via `Change…` is remembered in `%APPDATA%\grabba`.

- [ ] **Step 3: Add a Windows section to `README.md`**

Where to get the zip (Actions → latest successful `windows` run → artifact `Grabba-Windows.zip`), unzip anywhere, run `grabba.exe`; same yt-dlp/ffmpeg requirements; note that the Linux PKGBUILD stays the Linux install path.

- [ ] **Step 4: Verify locally what can be verified**

Run: `python -c "import yaml,sys; yaml.safe_load(open('.github/workflows/windows.yml'))"` (or the local `yq`) and `./bin/test`.
Expected: valid YAML; Linux suite still green.

- [ ] **Step 5: Commit**

```bash
git add .github/workflows/windows.yml packaging/windows/README-WINDOWS.txt README.md
git commit -m "Build a portable Windows zip on Actions"
```

---

### Task 2: Run the workflow and verify the artifact

**Files:**
- No new files; verification only. May fix `.github/workflows/windows.yml` if the run reveals a defect (any fix commits under the same message theme).

**Interfaces:**
- Consumes: Task 1's workflow path, artifact name `Grabba-Windows.zip`, and the `workflow_dispatch` trigger; the pushed feature branch.

- [ ] **Step 1: Push the branch and dispatch the run**

```sh
git push -u origin <branch>
gh workflow run windows.yml --ref <branch>
```

Expected: `gh run list --workflow=windows.yml` shows a queued/running run.

- [ ] **Step 2: Watch the run to completion**

Run: `gh run watch <run-id>` (or poll `gh run view <run-id>` a bounded number of times).
Expected: the `build` job succeeds. If a Qt variant id was wrong, fix the workflow from the run's log evidence and re-dispatch (each retry is a fix commit).

- [ ] **Step 3: Download and inspect the artifact**

```sh
gh run download <run-id> -n Grabba-Windows.zip -D /tmp/opencode/windows-zip
unzip -l /tmp/opencode/windows-zip/Grabba-Windows.zip
```

Assert all of:
- `grabba/grabba.exe` present;
- `grabba/README-WINDOWS.txt` present;
- the platform plugin `grabba/platforms/qwindows.dll` present;
- Qt DLLs beside the exe, and at least one DLL under `grabba/` is x64 (`file` or `objdump -p` shows `machine x86-64` — a 64-bit Qt6 dll);
- a Quick Controls style dll (e.g. `qtquickcontrols2*` plugin or the Material style plugin under a `styles/` or `qml/` folder) so the window is not blank;
- nothing from `build/`, `tests/`, `.git/`, or the repo's docs leaked into the zip.

- [ ] **Step 4: Hand the zip to the person**

Report the artifact URL (`gh run view <run-id> --web` link) for download to the Windows test machine.

- [ ] **Step 5: Commit any workflow fixes from Step 2/3 evidence and re-verify**

Each fix: commit, push, re-dispatch, re-inspect. The task is done when one clean run produces a zip that passes every assertion in Step 3.

---

## Self-Review Notes

- Spec coverage: workflow (Task 1), zip layout incl. readme (1), README section (1), x64 Qt (1, asserted in 2), dispatch-before-merge verification (2), no source changes / no Windows tests (constraint), non-goals untouched.
- Review focus: each line has its owning task's assertion.
- Proportion: two tasks; the YAML skeleton is pinned because its shape (triggers, artifact name, folder layout) is the deliverable; the aqt variant ids are deliberately left to runtime discovery with the discovery command named.
