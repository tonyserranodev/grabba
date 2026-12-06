# Focus, shortcuts, and a choosable sample folder

## Intent

Two things before the Windows build: make the keyboard reachable again when a
text field is focused, and let the person choose where samples are saved
instead of always using `~/Samples`.

## Keyboard focus

### Problem

Qt Quick text fields consume printable keys, so `Space`, `Q` and `?` never
reach the window-level `Shortcut`s while the URL or name field has focus.
Space is also disabled in QML on purpose, so spaces can be typed into a file
name. Today the only way out is to click another control; clicking empty
window space does not clear focus.

### Decision

Typing always wins; leaving the field is the way back to the bindings.

- `Esc` with a text field focused clears focus and returns active focus to
  the window content. It does not cancel the download. Existing overlays keep
  priority: help, then the quit dialog, then the format popup, then the text
  field, then cancel.
- Clicking anywhere that is not a control clears focus from the text fields
  and the format picker. A full-window `MouseArea` sits beneath the content
  and calls `win.contentItem.forceActiveFocus()` on click. Controls above it
  keep receiving their own clicks.
- The existing `onActiveFocusChanged` handlers resync each field to the
  backend value, so leaving a field abandons an unfinished edit — the same
  result as tabbing away today.
- `Space`/`Q`/`?` stay suppressed while typing. With one `Esc` or one click
  outside, they work again. No printable key is stolen from file names.
- The help overlay and README describe `Esc` as "leave a field, close the
  overlay, or cancel" rather than only "Cancel".

### Tests

- `Esc` in the name field clears `activeFocus`, does not download, does not
  cancel; a following `Space` downloads.
- `Esc` outside a field still cancels a download.
- Clicking the window background clears field focus.
- Existing overlay precedence and Space-in-name-field tests stay green.

## Sample destination

### UI

The "Saving to ..." line becomes a row: the path on the left, a flat
`Change…` button (`objectName: "destinationButton"`) on the right, disabled
while the backend is busy. It opens `FolderDialog`
(`objectName: "destinationDialog"`, QtQuick.Dialogs, Qt 6.12) with the
current folder preselected. Accepting sets the backend's destination
immediately and updates the label.

### Backend

- `destination` becomes writable (`setDestination`), still notified by
  `destinationChanged`.
- A read-only `QUrl destinationUrl` returns `QUrl::fromLocalFile(...)` so QML
  can preselect the dialog correctly on every platform; the `file://`
  string handed back by `selectedFolder` is converted with
  `QUrl::toLocalFile()` in the setter.
- The setter trims, ignores an empty result and a same-value assignment, and
  does nothing while the backend is busy. The button is disabled then too;
  this is defense in depth so a running download cannot be redirected
  halfway through.
- Precedence when constructing: explicit path (tests) → `GRABBA_DESTINATION`
  → saved choice → `QDir::homePath() + "/Samples"`.

### Remembering

A small `src/settings.h/.cpp` wraps `QSettings` in `IniFormat`,
`UserScope`, organization/application `grabba`:

```text
Linux:   ~/.config/grabba/grabba.ini
Windows: %APPDATA%\grabba\grabba.ini
```

`Settings::destination()` and `Settings::setDestination()` are the only API.
`Backend` reads the saved value through `resolveDestination`; `main.cpp`
connects `Backend::destinationChanged` to `Settings::setDestination`, so
writes happen only in the application, never in unit tests. The headless CLI
constructs a `Backend` the normal way and therefore honours the saved folder
without a new flag; `GRABBA_DESTINATION` still overrides it for scripts and
tests.

The backend already creates the directory with `mkpath` at download time, so
a picked folder needs no extra validation.

### Tests

- `file:///...` and a plain path both produce the same local path.
- A busy backend refuses a destination change.
- Precedence: explicit beats env, env beats saved, saved beats `~/Samples`.
  Settings tests redirect the ini with `QSettings::setPath` to a
  `QTemporaryDir`, so the real user config is never touched.
- Window: setting `backend.destination` updates the "Saving to ..." label; the
  button exists and is disabled while busy. The native folder dialog itself is
  not driven in tests; the setter is the tested seam.

## Non-goals

- No global plain-letter shortcuts while typing.
- No per-download "ask me" folder prompt.
- No new `--destination` CLI flag.
- No Windows packaging in this slice.

## Docs touched

- `README.md`: where files go (default, Change…, saved, `GRABBA_DESTINATION`),
  shortcut table for `Esc`.
- `src/skill/SKILL.md`: destination wording.
- This design. Older specs stay as history.
- New UI strings are `qsTr`; `en.json` is empty by design, so other
  languages show English until translated.

## Files

- `src/backend.h/.cpp` — writable destination, `destinationUrl`, busy guard,
  saved-value lookup.
- `src/settings.h/.cpp` — new.
- `src/Main.qml` — destination row + dialog, background click, `Esc` blur.
- `src/main.cpp` — connect the save.
- `grabba.pro`, `tests/*` — new source and tests.
- `README.md`, `src/skill/SKILL.md`.
