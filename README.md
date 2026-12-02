# AAF Editor

A from-scratch C++ library, command-line tool and cross-platform desktop editor for **AAF (Advanced Authoring
Format)** files, the interchange format used by Avid Media Composer, Pro Tools, DaVinci Resolve and other
post-production tools.

![AAF Editor showing a composition's timeline, the object tree and a source clip's properties](docs/images/aaf-editor.png)

- **Lossless:** opening and saving an unmodified file reproduces its structure and every byte of every stream. Unknown and vendor-specific data is preserved.
- **Everything is editable:**
  - the full object graph, including extension classes defined in the file;
  - a timeline view with split, lift, ripple delete, trims, move, insert/overwrite, tracks, markers and media relinking.
- **Safe:** every change is a validated, atomic, undoable command. Changes that would break the file's structure or leave references dangling are refused.
- **Verified against other implementations:**
  - pyaaf2 reads everything we read and write identically, across 58 reference files from the AAF SDK, pyaaf2 and OpenTimelineIO;
  - the OpenTimelineIO AAF adapter reads our timelines, including edited ones, the same way we do.

## Download

Get the latest build from [Releases](https://github.com/claude-coder-collab/aaf-editor/releases):

| Platform | File |
|---|---|
| Linux (Debian 13+, Ubuntu 24.04+) | `.deb` or `.tar.gz` |
| macOS 13.3+ | `.dmg` (universal) |
| Windows 10/11 | `.zip` |

Builds are not code-signed. The release notes explain how to open them on macOS and Windows.

## Using the editor

`aafedit [file.aaf]` opens the editor, optionally with a file. You can also drag an AAF file onto the window to open it.

- **Panels:** Objects, Search Results, Properties, Diagnostics and History are tabs in the left and right sidebars and the bottom panel. Drag a tab to move it to another area or position, drag the edges to resize, and use ✕ or the View menu to hide and show panels. ⌘B / Ctrl+B, ⌥⌘B / Ctrl+Alt+B and ⌘J / Ctrl+J toggle the left sidebar, right sidebar and bottom panel. The layout is remembered; View › Reset Layout restores the default.
- **Objects:** every object in the file. Large collections load on demand. Search (Ctrl+F) finds objects by name, AUID or MobID; matches appear in Search Results.
- **Properties:** a type-aware editor for every property:
  - numbers with range checks, enumerations, identifiers, records and arrays;
  - references to other objects, and replacing or extracting embedded media;
  - adding and removing optional properties and child objects.
- **Timeline (centre):** the main composition is always open. Use a mob's Timeline button for others.
  - Click the ruler to set the playhead.
  - Drag clips to move them, and drag edges to trim (hold Alt to ripple).
  - Keys: S splits, Delete lifts, Shift+Delete ripple-deletes, M adds a marker.
  - Clicking a clip shows its source chain; clips with missing sources are red.
- **Batch menu:** processes that change the whole file in one undoable step.
  - **Remove sample-accurate edits** removes every one-frame "Sample accurate edit" clip that Pro Tools writes when exporting for Media Composer. A frame next to a clip becomes a cut, using that clip's media handle. Frames that can't become a cut are replaced with silence. That covers runs of these frames with no clip beside them, which can hide very short clips, and frames beside a clip with too little media or keyframed clip gain. The master clips and media that nothing uses any more are deleted too.
  - **Convert rendered fades to audio dissolves** replaces the fades and crossfades Pro Tools renders when exporting with Media Composer audio dissolves, which Pro Tools imports as real fades, using the clips' media handles. Fades are shortened where handles are too short; a crossfade with no room becomes a cut, and one that can't be covered stays as rendered audio. The summary lists each fade that wasn't fully converted. Fade shapes come in as Pro Tools' default.
  - **Delete rendered fades** removes those rendered fades instead, leaving the unfaded audio from the clips' media handles. What the handles can't cover becomes silence and is listed in the summary. Real crossfades are kept.
- **Diagnostics and History:** Validate checks the whole file, and clicking a history entry undoes or redoes to that point.
- **Menu bar:** File, Edit, View and Batch menus in the system menu bar (macOS) or the window (Windows, Linux).
- **Shortcuts:** Ctrl/⌘ + O open, S save, Shift+S save as, W close, Z undo, Shift+Z redo, F find. Quit with ⌘Q (macOS), Alt+F4 (Windows) or Ctrl+Q (Linux). Closing or quitting asks first if there are unsaved changes.

## Quick Look on macOS

`aafedit.app` includes a Quick Look extension. Select an `.aaf` file in Finder and press Space to see who wrote
it, the main composition's timeline (zoom with the 1×–16× buttons) and clip list, and the file's compositions,
master clips and sources.

![Quick Look preview of an AAF file](docs/images/quicklook-preview.png)

1. Move `aafedit.app` to Applications. Builds are not notarised, so clear the quarantine flag:
   `xattr -dr com.apple.quarantine /Applications/aafedit.app`
2. Open the app once so that macOS registers the extension.
3. If no preview appears, enable **AAF Preview** under System Settings → General → Login Items & Extensions →
   Quick Look, and run `qlmanage -r`. `qlmanage -p file.aaf` previews a file from Terminal.

`aaftool preview file.aaf out.html` writes the same page on any platform.

## Using `aaftool`

```
aaftool validate file.aaf              # check a file against the AAF object model
aaftool dump file.aaf --header         # print the object tree (--json for machine-readable output)
aaftool timeline file.aaf              # print the first composition's tracks and clips
aaftool roundtrip in.aaf out.aaf       # load and save again (lossless)
aaftool extract file.aaf --list        # list embedded media; extract with: extract file.aaf 0 out.bin
aaftool rpc in.aaf --call timeline.op '{"op":"relink","find":"/old/","replace":"/new/"}' --save out.aaf
aaftool rpc in.aaf --call timeline.op '{"op":"relinkToFolder","folder":"/Volumes/Media/Audio Files"}' --save out.aaf
```

See [docs/aaftool.md](docs/aaftool.md) for every command.

## Building

You need CMake 3.28+, Ninja, a C++26-capable compiler, Node.js 20+ and Python 3.11+. CI builds with GCC 14,
Clang 22, MSVC 19.51 (Visual Studio 2026) and the current Xcode's AppleClang. On Linux you also need WebKitGTK 4.1
(`libwebkit2gtk-4.1-dev`).

```
cmake --preset gcc                  # or clang / msvc / macos-universal
cmake --build --preset gcc-release
ctest --preset gcc-release
```

See [docs/building.md](docs/building.md) for options, sanitizers, fuzzing and the reference fixtures.
[SPEC.md](SPEC.md) is the complete specification and design record.

## Licence

MIT; see [LICENSE](LICENSE). Third-party components are listed in [NOTICE](NOTICE). The sample AAF files in
`tests/fixtures/aafsdk` come from the AAF SDK and keep its licence (see `tests/fixtures/aafsdk/LEGAL`). The AAF
specification PDFs are not redistributable; `python3 tools/fetch_specs.py` downloads them to `docs/reference/`.
