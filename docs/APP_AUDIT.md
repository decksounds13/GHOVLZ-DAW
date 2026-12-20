# GHOVLZ 0.14  /  App-wide workflow audit

For the 0.20 follow-up, see [Native effects and rack audit](FX_AUDIT.md).

14 December 2026   •   Windows x64   •   Development preview

## Follow-up in 0.30

The Library now previews WAVs, MIDI phrases and reusable parallel racks. Project open supports one-folder audio recovery. Arrangement editing includes multi-track clipboard operations. Remaining gaps include matching files across several folders, streaming long recordings from disk and hosting third-party plug-ins inside racks.

## Follow-up in 0.15

The findings below describe 0.14. The [production guide](PRODUCTION.md) covers the first recovery snapshots, independent audio endpoints, rate and buffer selection, ARC key recording, piano-roll navigation and group edits, and beat or bar launches. Remaining priorities include disk recording, relinking missing files, testing private plug-in state, comping, sample audition and stem export.

## What to prioritize

1. Protect unfinished sessions. Add crash recovery, disk streaming and missing-media relinking. Verify private plug-in state through undo and project reload.
2. Complete recording and performance. Add device and buffer selection, comping, a shared MIDI input path for on-screen keys, and quantized launches.
3. Shorten the path from the first sound to delivery. Prioritize sample audition, editing long MIDI clips and batch stem export.

## Scope and evidence

The same disposable project probe ran on 0.13 and 0.14. It checked rejected saves, empty scenes, selection loops, duplication and workspace geometry. Seven workspaces were painted at 960 × 620, 1440 × 900 and 1920 × 1080 logical pixels. The final build passed 199 test cases with 116,573 assertions. Windows native checks used hidden Direct2D windows, simulated signals and plug-in fixtures. Source inspection supplements the automated checks. No installed vendor plug-in scan, musician usability study, real interface unplug test or sustained real-time recording was performed.

Critical means possible damage to an existing project. High means blocked work, loss of a performance or a material delivery risk. Medium covers slower interactions or checks worth retaining. Fixed and Verified describe the tested paths. Open items include design gaps and explicitly marked risks.

## Before and after

| Check | 0.13 | 0.14 |
|---|---|---|
| Sample from last good save after rejected update | 0.75, changed | 0.25, preserved |
| Empty scene starts playback | Yes | No |
| Selection loop in beats | 64–96 | 0–96 |
| Loop end after duplicating selection | 192 | 96 |
| Perform faders at 1440 × 900, including Master | 0 | 11 |

## Findings

### 01  /  Projects  /  A failed save could change a previously saved take

**Critical  ·  Fixed**

A test changed media A, then deliberately failed on a later invalid media ID. Reopening 0.13 returned 0.75 instead of the original 0.25 sample.

0.14 stages the manifest and uses a separate file for changed media. Both early rejection and a late JSON encoding failure preserve the original audio.

_Evidence — Repeated probe · GlobalTests.cpp_

### 02  /  Projects  /  No built-in route back to the last good save

**High  ·  Fixed**

Make two saves, then try to recover the first one. Previously only the newest manifest was retained.

File > Previous save opens the previous save as an unsaved copy, including the plug-in consent check. Save As protects the original. One previous version is kept.

_Evidence — GlobalTests.cpp · Project::saveToFolder · Dialog::apply_

### 03  /  Projects  /  Uncommitted work still depends on a running process

**High  ·  Open**

A crash before Save can lose a take, clip edits and private plug-in changes. An invalid or missing referenced WAV also blocks project open.

Add a crash journal, background checkpoints and an offline media list with search and relink. Verify recovery by interrupting a save and removing a source file.

_Evidence — Code review · Project::loadFromFolder · Engine::finalizeTakes_

### 04  /  Projects  /  Saving a large session can interrupt editing

**Medium  ·  Open**

Saving still compares previously stored audio in the foreground. Old recordings and superseded versions can accumulate.

Measure long projects, move immutable asset work to a background task and offer a preview of unused files before cleanup. Keep all media referenced by the backup.

_Evidence — Code review · Project::saveToFolder · matchesWav24_

### 05  /  Transport  /  Loop selection ignored the rest of a phrase

**High  ·  Fixed**

Select a lead at beats 64–96 and a kick at 0–32. Ctrl+L used to loop only 64–96. Duplicate extended the loop to 192.

Ctrl+L now selects 0–96 and duplication keeps it there. Ctrl+Shift+L selects the loop. All restores the song loop. The fixed range survives project reload.

_Evidence — Repeated probe · GlobalTests.cpp_

### 06  /  Arrange  /  Creating a clip can cover the next phrase

**Medium  ·  Open**

Double-click a short empty gap on a MIDI lane. NewClip uses 16 beats even when the next clip is closer.

Limit the initial clip to the gap. Add time-range selection for loop, split and ripple edits, with preview before moving following clips.

_Evidence — Code review · Studio::run · NewClip_

### 07  /  Arrange  /  Cross-track edits and fades preserve intent

**Medium  ·  Verified**

Move a mixed selection across compatible tracks, cancel an invalid destination and duplicate a linked crossfade pair.

Keep the single-step Undo and paired links. Add a destination warning when a moved clip’s device envelopes cannot bind, before committing.

_Evidence — ArrangementDragTests.cpp · ClipSafetyTests.cpp_

### 08  /  Session  /  An empty project could not populate its launcher

**High  ·  Fixed**

Add a MIDI track to an empty project. Version 0.13 offered eight scene buttons and no way to fill a slot. An empty scene started arrangement playback.

Select one clip per track, open Session and press + Selection. An empty cell can receive one clip. Arr copies a slot or scene back at the playhead. Empty scenes no longer start transport.

_Evidence — Repeated probe · SessionTests.cpp_

### 09  /  Session  /  Sparse scenes lost running indicators and notes could stick

**High  ·  Fixed**

Launch a long held note, change scenes, then return to Arrange. Empty destinations should leave the other tracks playing.

Switching releases notes on changed channels. Unchanged slots retain their state and indicators. The release test isolates the ARC voice from its reverb tail.

_Evidence — SessionTests.cpp · Engine::launchSlot_

### 10  /  Perform  /  Balancing a performance required changing views

**Medium  ·  Fixed**

The 1440 × 900 view left roughly a third of the workspace idle below eight pads.

The Mixer switch shows live faders, mute, solo and meters under the pads. Collapsing it enlarges the pads.

_Evidence — Direct2D inspection · SessionTests.cpp_

### 11  /  Perform  /  Launch timing depends on the exact click

**High  ·  Open**

Scene and slot commands take effect immediately. There is no queued bar or beat launch, follow action or direct recording into a slot.

Add quantization with an immediate option and a visible queued state. Test a late trigger at a loop boundary and cancellation before launch.

_Evidence — Code review · Engine::launchScene · Engine::launchSlot_

### 12  /  Piano roll  /  The piano roll always snapped to a sixteenth

**High  ·  Fixed**

Changing the arrangement grid did not alter note placement. There was no quantize command.

G cycles the piano grid independently, including triplets. Ctrl+U quantizes selected starts or all visible starts and preserves lengths, velocities and hidden notes.

_Evidence — Studio::press · Selection.cpp · GlobalTests.cpp_

### 13  /  Piano roll  /  Long clips and chords are slow to edit

**Medium  ·  Open**

The whole clip maps to the available width. Overlapping velocities and group resizing are difficult. There is no note marquee.

Add horizontal zoom and scroll, marquee selection, relative group velocity edits and quantize strength. Verify with a 64-bar clip and stacked chords.

_Evidence — Code review · Desk::piano · Studio::move_

### 14  /  Library  /  Factory sounds required opening a device first

**Medium  ·  Fixed**

Searching for a specific starting sound previously required inserting its device and opening the preset menu.

Select Presets and search for OTT+, a device name or a tag. Drag a configured insert onto a track or press Enter. Stars and tags are per patch. Undo removes the insertion in one step.

_Evidence — NativeBrowserTests.cpp · DeviceSearchTests.cpp_

### 15  /  Library  /  Sound browsing cannot audition a sample or user chain

**High  ·  Open**

Library search covers devices and factory presets. Imported media, user files and chain presets still use separate paths.

Add a file browser with tempo-aware preview through a cue output. Extend search to saved chains and patches. Preview must leave Undo and the project unchanged.

_Evidence — Code review · LibrarySearch.cpp · DevicePickers.inc_

### 16  /  Mixer  /  Two armed tracks could only record the same stereo pair

**High  ·  Fixed**

Feed distinct signals on the two sides of the device. Previously both tracks played both inputs.

Set Mono L and Mono R, or select Stereo 1+2. Auto, In and Off control software monitoring. The raw level remains visible while armed. Mono clips retain their source choice across save, session playback and export.

_Evidence — RoutingTests.cpp · synthetic L/R signals_

### 17  /  Mixer  /  Removing a send required removing its return

**Medium  ·  Fixed**

Add a send and try to remove only that source connection.

Right-click the send to remove it, or Shift-drag for a fine adjustment. Undo restores the connection.

_Evidence — RoutingTests.cpp · Studio::press_

### 18  /  Recording  /  Long takes and alternate passes are fragile

**High  ·  Open**

Audio stays in memory. At 48 kHz a take tops out at ten minutes. Loop passes form one continuous clip. A mono choice still stores both sides of the stereo source.

Add disk streaming with periodic recovery, explicit source retention and take lanes with non-destructive comp selection. Validate a 60-minute capture with disk exhaustion and unplug tests.

_Evidence — Code review · Engine::RecSlot · TakeSafetyTests.cpp_

### 19  /  Settings  /  Audio could go offline after a device change

**High  ·  Hardware check**

The audio backend posted a stop or reroute flag, but the desktop loop did not service it. The footer used a fixed 48 kHz label.

Notifications now request an atomic reopen. The UI stops and commits a take before reconnecting. Settings has Restart audio and reports input status. Verify unplug and replug on real interfaces.

_Evidence — Code review · AudioIO.cpp · PlatformSDL.cpp · native settings capture_

### 20  /  Settings  /  Physical device and buffer controls

**High  ·  Hardware validation pending**

The 0.19 preview detects devices at launch and checks for hardware changes while idle. WASAPI supports independent endpoints. ASIO opens one duplex driver with selectable channel pairs and reports the negotiated block size and input and output delays. Saved choices take priority. The mixer has signed audio and MIDI offsets.

Remaining work includes measuring real interface latency, testing reconnects across manufacturers and adding dropout diagnostics.

_Evidence — Code review · AudioIO::open · desktop_

### 21  /  ARC & devices  /  Playing ARC on screen bypasses MIDI recording

**High  ·  Open**

The ARC preview keys feed previewNote. Hardware note events use Engine::pushMidi. An on-screen performance therefore does not produce the same take.

Route playable keys into a timestamped MIDI path with explicit focus, monitoring and note release on focus loss. Verify that browser typing never records notes.

_Evidence — Code review · PlatformSDL.cpp · Studio::run · MidiIO.cpp_

### 22  /  ARC & devices  /  Patch comparisons interrupt sound design

**Medium  ·  Open**

Loading a sound changes the live patch and creates history. Only one expanded ARC editor is available. Chain replacement can remove native automation.

Provide a cancellable patch audition, A/B snapshots and an affected-envelope list before chain replacement. Keep the current insert order and trim when audition ends.

_Evidence — Code review · ArcEditor.cpp · DevicePickers.inc_

### 23  /  Automation & MIDI  /  Two edits could leave control ownership unclear

**Medium  ·  Fixed**

Reassign an occupied CC or move a device with clip-local envelopes to another channel. The earlier UI gave little feedback.

New messages flag MIDI reassignment and explain when clip envelopes stay on the original track. Track automation continues to follow the moved device.

_Evidence — ControllerTests.cpp · DeviceTransferTests.cpp_

### 24  /  Automation & MIDI  /  Absolute controllers can jump, and slot automation cannot be punched in

**High  ·  Open**

Mapped CC values apply immediately. Clip writing expects arrangement time, so a launched slot cannot be the active recording target.

Add pickup and relative encoders, then slot-local automation recording with an explicit destination and a clear return-to-automation action.

_Evidence — Code review · Controllers.cpp · Recording.cpp_

### 25  /  Plug-ins  /  Third-party private state needs a round-trip test

**High  ·  Open**

State capture runs on save and export. Undo and structural refresh use project snapshots. A private editor setting could be lost during a rebuild. The audit did not reproduce a loss with a vendor plug-in.

Test a real trusted plug-in with a non-parameter setting across move, undo, project reload and export. Capture private state before destructive graph rebuilds where needed.

_Evidence — Code review · Engine::capturePluginStates · Studio::history_

### 26  /  Plug-ins  /  Discovery and live processing have different failure boundaries

**High  ·  Verified**

Automated scanner fixtures cover crashes, cancellation, Unicode paths and retries. Live instances run inside the DAW process.

Retain isolated scanning. Add safe-open with plug-ins disabled and a recovery path for failing live instances. Vendor compatibility remains unverified.

_Evidence — ProbeTests.cpp · PluginEditTests.cpp · host inspection_

### 27  /  Export  /  A soloed preview can differ from the final render

**Medium  ·  Verified**

Full mix ignores solos while keeping mutes. Audition mix keeps solos. A loop render includes the selected release tail.

The preview and regression suite cover mix selection, metronome exclusion, peak reporting and loop boundaries. Keep the mix choice visible.

_Evidence — ExportTests.cpp · native export capture_

### 28  /  Export  /  Delivering stems still takes repeated manual renders

**High  ·  Open**

The export action writes one stereo 24-bit WAV. Rendering runs synchronously. Stem printing is separate from splitting a mixed recording.

Add queued tracks, groups and returns with aligned start times, tails, naming, overwrite checks and cancellation. Offer dry, post-insert and post-fader options.

_Evidence — Code review · Engine::renderToWav · Export.inc_

### 29  /  Assistant  /  The Assistant is a read-only roadmap

**Medium  ·  Open**

Six cards describe separation, transcription, MIDI and audio generation, effects and chains. No generation service is connected.

Keep the preview label. Start with reversible native chain edits and a before/after audition, then introduce generated media with provenance and explicit acceptance.

_Evidence — Code review · Desk::assistant · ROADMAP.md_

### 30  /  Workspace  /  The shared Library remains available across the app

**Medium  ·  Verified**

The probe painted seven workspaces at three logical sizes. All reported visible Library results and zero target rectangles outside the window.

This checks target geometry only. Continue with keyboard-only navigation, contrast, screen-reader access and touch-target testing. No formal accessibility result is claimed.

_Evidence — 21 software-canvas layouts · hidden Direct2D captures_
