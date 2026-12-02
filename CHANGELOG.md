# Changelog

## Unreleased

### New

- **Dockable panels**, as in Visual Studio Code: Objects, Search Results, Properties, Diagnostics and History are tabs in the left sidebar, right sidebar and bottom panel around the timeline. Drag tabs between areas or to reorder them, drag the edges to resize, and hide panels with their ✕. The layout is remembered between sessions.
- **View menu** with a checked item per panel, Left Sidebar (⌘B/Ctrl+B), Right Sidebar (⌥⌘B/Ctrl+Alt+B), Bottom Panel (⌘J/Ctrl+J) and Reset Layout.
- Search results have their own panel, and tabs show counts for search matches, diagnostics and history steps.

## 0.6.0

### New

- **Native menu bar** with File, Edit and Batch menus, replacing the toolbar buttons. Undo and Redo are greyed out when there is nothing to undo or redo. Standard shortcuts: ⌘Q/Alt+F4/Ctrl+Q quit, ⌘W/Ctrl+W close the file, and on macOS the usual app, Edit (Cut, Copy, Paste, Select All) and Window menus.
- **Batch menu**, for processes that change the whole file in one undoable step.
- **Remove sample-accurate edits** (Batch menu) removes every "Sample accurate edit" clip that Pro Tools writes when an edit isn't frame-aligned. A frame next to a clip becomes a cut, using that clip's media handle, so timing is unchanged. Frames that can't become a cut are replaced with silence: runs of these frames with no clip beside them (which can contain very short clips), and frames beside a clip with too little media or keyframed clip gain. The "Sample accurate edit" master clips, their sources and any embedded media are then deleted, which halves the size of the Pro Tools test exports. A summary says how many frames were cut, silenced and deleted.
- **Convert rendered fades to audio dissolves** (Batch menu) replaces the fades and crossfades Pro Tools renders into "Fade" clips with real crossfades, written as Media Composer audio dissolves, which Pro Tools imports as fades. The clips are extended into their media handles so timing is unchanged. Where a handle is too short a fade is shortened to fit, a crossfade with no room becomes a cut, and a fade that can't be covered stays rendered; the summary lists each of these with its track and time. Unused fade clips and their media are then deleted. The original fade shape can't be recovered, so Pro Tools uses its default.
- **Delete rendered fades** (Batch menu) deletes the fades, crossfades and fade-only rendered audio that Pro Tools renders when exporting, leaving the unfaded audio. Clips are extended over each fade from their media handles (half each for a crossfade). What the handles can't cover becomes silence, and the summary lists where. Real crossfades (transitions) are kept.
- Clips whose clip gain has keyframes that never change level (as in Pro Tools linked-media exports) can now be split, trimmed and extended. Pro Tools' numbered fade clips ("Fade 1", "Fade 2"…) are recognised as rendered fades.

### Fixes

- Closing the file, quitting or closing the window asks before discarding unsaved changes. On macOS this prompt was previously skipped when opening another file.
- macOS file dialogs are now native, so keyboard shortcuts such as ⌘A work in them.
- Messages appear at the bottom of the window and no longer push the content down.
- A thin animated bar under the toolbar shows while a batch process or other long operation runs.
- Dropping a file on the window brings it to the front with keyboard focus.
- The Timelines dropdown is gone: select a mob (in the tree or by search) and click Timeline. The search box is wider.
- The main composition's timeline tab is always open and can't be closed.
- **Relink…** now asks for a folder and points every media link at the file of the same name in it (or a subfolder), keeping the path form Pro Tools needs. The summary lists files it couldn't find. The old find-and-replace is **Edit Paths…**.
- On macOS, the marker comment, Remove Track, Edit Paths and the property panel's reference questions use native dialogs; before, the Mac app silently cancelled them.

## 0.5.0

### New

- **Drag and drop.** Drag an AAF file onto the editor window to open it. If the current file has unsaved changes, you're asked first (as you now are with Open… too).

### Fixes

- The editor could crash on exit when requests were still in flight as the window closed.

## 0.4.0

### New

- **Quick Look previews on macOS.** Select an `.aaf` file in Finder and press Space to see who created and last modified it, the main composition's timeline (zoomable from 1× to 16×) and clip list with record timecodes, and the file's other compositions, master clips and sources. Light and dark mode are supported, and large files stay quick: a 60,000-clip, 30-track sequence previews in under half a second. The extension is included in `aafedit.app`; open the app once to enable it.
- **Application icon** on all platforms: an edit timeline with picture and sound tracks and a playhead.
- `aaftool preview <file> [<out.html>]` writes the same preview page on any platform.
- **Multichannel audio.** Stereo, 5.1 and 7.1 tracks exported from Pro Tools as multichannel tracks are shown as such: each clip appears once, with its name and a format badge, rather than as an "Audio Channel Combiner" effect, and track headers show the format. Splitting and trimming a multichannel clip edit every channel together. The Quick Look preview and its clip list show multichannel clips and track formats too.
- **Pro Tools fades.** Fades, crossfades and sample-accurate edit frames that Pro Tools renders when exporting for Media Composer are recognised and drawn as fades in the timeline and Quick Look preview. Lifting one replaces it with a cut, using the clips' media handles. Lifting, deleting, moving or trimming a clip next to one does the same first and says so; edits that cannot do this safely are refused with an explanation.

### Fixes

- Trimming a clip made of several channels changed only the outer clip, leaving its channels at the old length. Every channel is now trimmed, and validation reports (and the editor refuses) a channel whose length differs from its clip.

## 0.3.0

### Inspector

- **Identifiers are shown as what they point to.** A source clip's SourceID now shows the mob it refers to as a link, and its SourceMobSlotID the slot ("A1 (Slot 1)"). The same applies to EssenceData and rendering MobIDs, linked slot IDs, effect parameter definitions, property types and the Generation of every object (the application that last changed it). The raw identifier is still shown and editable. Targets that are not in the file are labelled "not in this file" rather than flagged as errors, since they may be in another file.
- These identifiers have a **Change…** list, like weak references, so a clip can be pointed at another mob without pasting a MobID.
- A **Referenced by** list shows every object that refers to the selected one, by weak reference or by identifier.
- Changing a MobID, SlotID or definition identifier that other objects use asks whether to update them as well.
- Deleting an object that clips or parameters still refer to by identifier now warns and offers "delete anyway", as it already did for weak references.
- Mob slots are labelled "Name (Slot n)" and Identification objects by product name and version, instead of by class name.
- **SMPTE labels are named.** AUIDs that are SMPTE Universal Labels (compression schemes, essence containers, operational patterns, channel assignments, data definitions and the rest of the SMPTE Labels register) show their registered name, such as "MXF OP1a SingleItem SinglePackage UniTrack Stream Internal" or "Picture Essence Track". A **Change…** button offers the related labels in a list you can filter by typing. Search also matches label names.

## 0.2.1

### Timeline

- **Clips inside effects are shown as clips.** A clip wrapped in effects such as Audio Gain, Pan or colour correction is drawn as the clip, with an "fx" badge naming the effects, instead of as a block labelled with the effect. Clicking the clip selects the clip; clicking the badge selects the effect so its parameters can be edited. The tooltip lists the effects.
- Splitting and trimming such clips keep the effects: both halves of a split keep them, and lengths and source offsets are updated through the effects to the clip. Clips with speed changes or keyframed effect parameters can still be moved, lifted and deleted, but splitting or trimming them is refused with an explanation, because it would change their timing.

### Fixes

- Effect and transition names were blank ("Effect") in Avid files, which call the property that links an effect to its definition "OperationDefinition" rather than "Operation". Property and class lookups now accept the standard name when a file renames it.
- Splitting failed for Avid effects, whose parameters are stored as a keyed set rather than a list.
- Effects are labelled with their effect name in the tree and property panel instead of "OperationGroup".

## 0.2.0

### Faster on large files

On a 60,000-clip, 30-track composition:

- **Opening and saving.** Opening takes 0.3 s instead of 4.3 s, and saving 0.4 s instead of 4.2 s. Name lookups in the compound-file layer were quadratic in the number of clips on a track.
- **Timeline after an edit.** Only the tracks an edit changed are re-projected and sent, so the timeline updates in under 0.1 s instead of 1.5–2 s. The mob list is fetched again only when an edit can change it.
- **Opening a timeline.** The timeline is sent in a compact form, 7 MB instead of 20 MB, and appears about 0.9 s after opening the file instead of about 5.7 s.
- **Drawing.** The timeline redraws in a few milliseconds at any zoom, instead of 50–375 ms. Only visible clips are drawn, clips narrower than a pixel are merged, and hit testing uses the same index.

### Fixes

- Moving or placing a clip onto a track added with **+V** or **+A** was refused in files that use the legacy (Avid) picture and sound data definitions. Legacy and SMPTE definitions of the same kind are now interchangeable, and new tracks use the data definition the mob's other tracks already use.

### Changes for scripts

- `timeline.get` (through `aaftool rpc` or the editor's RPC) returns a compact form: referenced sources are listed once in `sources` and items refer to them by index, and default fields are omitted. It also accepts `changed: [object ids]` to return only the affected tracks (SPEC §8.3). `aaftool timeline --json` is unchanged.
- New `aaftool serve`: JSON-RPC requests on stdin, one response and its events per line on stdout.

### Development

- Playwright end-to-end tests drive the real editor page against `aaftool serve`: Chromium and WebKit on Linux, WebKit on macOS, and Edge on Windows.
- Performance tools: `tools/gen_stress_aaf.py`, `tools/perf_baseline.py`, and limits in `tools/perf_limits.json`, checked on every push to main. Results are in `docs/performance.md`.
- CI: no nightly schedule. Fuzzing has moved to `fuzz.yml` and runs when parser code changes, or manually.

## 0.1.0

First release: the `aaf` library (compound files, the stored format, metamodel, editing with undo, and the timeline projection and operations), `aaftool`, and the `aafedit` desktop editor with an object inspector and a timeline.
