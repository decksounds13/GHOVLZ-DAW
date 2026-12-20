# GHOVLZ 0.15 • Workspace audit

See the [app-wide audit](APP_AUDIT.md) for current evidence, open work and verification priorities.

The first question for each task was whether a producer can keep the music in sight while making the edit. The previous layout treated instruments as destinations and made mixing a separate activity. This pass moves common controls to the channel and reserves the large views for detailed work.

This is a comparison with the published manuals and an inspection of GHOVLZ renders and interactions. It does not include timed tests with musicians or hands-on sessions in the reference DAWs.

## 0.13 arrangement and mixer changes

- Drag a selection rectangle on empty timeline space. Preview a move or copy across compatible tracks before releasing. The whole selection moves in one undo step.
- Overlapping clean audio edges link on release. Moving or trimming updates the transition. Manual fades have priority.
- Choose **Out** to route through a group. Ctrl-click **Out** to select the destination strip. Group processing, nested routing, solo and undo share the mixer workflow.
- The transport shows time remaining. Standard-rate recording now allows up to ten minutes per take. See the [production guide](PRODUCTION.md) for memory and sample-rate limits.

## 0.12 production changes

- Mixer keeps the faders and stereo meters visible while editing a native device. Shift-drag offers finer gain control. Automated gain and pan resume on release after an audition.
- New returns and paged sends work from an empty project. Solo comparisons leave the previous edit available for Undo.
- Audio and MIDI capture gained a visible take timer. Finishing a take selects the new clip. MIDI edge trims preserve hidden notes, and tempo edits preserve unwarped audio duration.
- Export defaults to the full mix with mutes preserved. Check the active solos, range and effect tail before choosing the WAV file. See the [production guide](PRODUCTION.md).

## 0.11 editing changes

- Drag a title to reorder a device. An orange marker shows the destination. Scrolling while dragging reaches hidden slots. Escape cancels and Ctrl+Z undoes the completed move.
- Click the space before a device or select a position from **Add device**. The plug-in browser retains that position. Click a segment above a long rack to jump directly to it.
- Drag devices between channels or hold Ctrl to duplicate. The mixer previews the target strip and insert position.
- The left Library and Add device picker combine native and VST results, including favorites and tag completion. Press Ctrl+F to search across formats. The plug-in manager still handles scanning and blocked files.
- Drag a result onto any visible channel or rack position. In Perform, Piano roll and Assistant a channel row appears during the drag. Devices keeps its channels above the rack to preserve space for controls.
- Neutral Dark is the default for fresh installations and older layouts without a theme. Settings retains all three themes. ARC shows filter scales and the full FM routing diagram in compact layouts.

## What changed

| Task | Reference and previous friction | In this build | Remaining gap |
| --- | --- | --- | --- |
| Balance a chorus while watching clips | [Live 12’s Arrangement](https://www.ableton.com/en/live-manual/12/arrangement-view/) can expose a mixer alongside track controls. GHOVLZ required leaving Arrange to compare faders. | Choose Mixer in the bottom bar. Pan, faders, meters and track switches sit under the timeline with master pinned on the right. Click again to reclaim height. | Each panel remembers its height across launches. Preferences are per user. Project-specific layouts remain open. |
| Find and add an instrument | [Bitwig’s Mix View](https://www.bitwig.com/userguide/latest/the_mix_view/) exposes device access on each channel. GHOVLZ sent ARC to a separate DAW page and could replace another instrument. | Click + on the target channel, choose a position, then select ARC. The rack stays available and the editor floats above the session. | Preset and sample audition in the shared Library. |
| Edit one instance in a stack | [Bitwig’s device workflow](https://www.bitwig.com/userguide/latest/working_with_devices/) keeps the chain associated with the track. GHOVLZ previously found the first ARC on a MIDI track. | Editing follows the device ID across reordering and channel selection. A second insert keeps its own patch and FX order. The editor closes if its device disappears. | Only one expanded ARC editor can be open at a time. |
| Check a send or a long chain | [Live’s mixer](https://www.ableton.com/en/live-manual/12/mixing/) brings levels, routing and returns together. GHOVLZ hid devices beyond the first few and only exposed existing sends. | The full mixer exposes overflow, per-strip insertion, and two aligned send rows. Click an available return to create a send at −18 dB, then drag the amount or change Pre/Post. | Use + Return to create a bus, then page through sends in pairs. Out routes to Master or groups. Per-channel hardware routing remains open. |
| Launch and balance clips | [Bitwig’s launcher](https://www.bitwig.com/userguide/latest/the_clip_launcher/) and [Live’s Session View](https://www.ableton.com/en/live-manual/12/session-view/) keep playback controls close to clips. GHOVLZ spent launcher space on empty return columns. | Session now reserves columns for audio and MIDI tracks. Each column has gain, meter, mute, solo, arm and insert controls. | Selection capture and return to the playhead are available. Launch timing offers Now, Beat and Bar. Direct slot recording and editing remain open. |
| Edit notes alongside audio | [Bitwig’s Arrange view](https://www.bitwig.com/userguide/latest/the_arrange_view_and_tracks/) and [Live’s Clip View](https://www.ableton.com/en/live-manual/12/clip-view/) show how selecting a clip can drive detailed editing. GHOVLZ restricted note creation to MIDI tracks. | With ARC on an audio track, create a MIDI clip in Piano roll or double-click an empty lane. Existing audio stays intact. | The note editor docks below Arrange, and audio clips have adjustable fades. Track, device and clip automation share an editor below the selected row. Dedicated waveform editing remains open. |
| Navigate the browser | [Live’s view controls](https://help.ableton.com/hc/en-us/articles/12243771208092-Navigation-and-View-Options-in-Live-12-FAQ) support selectively hiding panels. | Resize or hide the sidebar. The insert picker also works on compact displays. | Add preset and media previews. |

## 0.7 controls and distortion

- MIDI Learn highlights assignable controls. Maps lists assignments and cycles MIDI inputs. Project files retain the mappings.
- Auto Rec accepts absolute MIDI CC changes and writable VST3 editor gestures. Supported Windows plug-in editors open from the device header. The docked rack and Devices view support horizontal scrolling through long chains.
- ARC Drive and Saturator have three stages with selectable shapes and routing. The original Single route remains the default.

## 0.6 automation and metering

- Arrange stacks several lanes under the selected row. Each curve has its own hit area and status. The dock stays available for recording a control. **Show used** restores populated lanes and range buttons page through overflow.
- **Auto Rec** writes track or clip automation during playback. Red shows the current gesture. On release, the audio engine receives the edited curves without rebuilding the device chain.
- The rack and ARC effect modules show stereo input on the left and output on the right. Hover either bank to compare held peaks. Click to clear the holds.

## 0.5 display controls

The DAW opens maximized. F11 toggles full screen. Settings (Ctrl+,) adjusts interface scale from 75% to 150% in 5% steps relative to the OS. The initial 100% preserves system scaling. The main and ARC windows fit independently if a window is too small to honor the request. Layout files from 0.4 and earlier load at 100%.

On a 2880 × 1800 screen at 200% Windows scaling, the full-screen client area measured 1440 × 900 layout units at 100% and 1696 × 1060 at 85%. The floating ARC client measured 2252 × 1440 physical pixels. These captures came from hidden Direct2D windows. The separate screenshot command uses a software canvas at the requested layout dimensions.

## 0.5 device and envelope editing

- [FX chains](PRESETS.md) exposes ten ordered signal paths and portable native effect chains in the rack. Append preserves the existing chain. Replace removes native audio effects and their associated automation as one undoable change.
- The [automation editor](AUTOMATION.md) now addresses manual device controls, hosted writable VST3 parameters, channel gain and pan, input and output trim and bypass. Device badges identify track and clip envelopes. Track and Clip share the same timeline scale.
- Draw with B, bend with Alt+drag and compare an override with its parent by toggling Active. The ARC, Wavetable and Sampler envelopes expose editable stage shapes.

## 0.4 layout and editing changes

- Devices, Mixer and Piano roll remember separate heights. An old shared height initializes all three. Short windows limit the visible height while retaining the saved setting.
- In Arrange, press A to show the selected track’s gain or pan lane. Click to add points, drag to edit, double-click to reset, right-click or Delete to remove. The engine applies edits on release and interpolates between points at sample resolution.
- Shift-click clips or notes to toggle membership. Drag a group, Ctrl+drag to copy, Ctrl+D to duplicate, Ctrl+A to select all in the active editor, Delete to remove.
- Overlap two audio clips on one track and Shift-click to select both. X-fade or Ctrl+Alt+F toggles a linked equal-power transition. Both edges follow the overlap.
- Open the dropdown in any native device header for starting points and file presets. MB Dynamics adds upward compression and band controls to the existing processor. See [Presets](PRESETS.md).

## Visual hierarchy and rendering

A narrow highlight defines glass edges. Active transport controls and the playhead use a restrained glow. Only floating pickers cast shadows. The waveforms, meter markings and automation points stay crisp.

Windows already draws with Direct2D over D3D11. This pass reuses DirectWrite text layouts, repeated arc geometry and brush colors. Three paired hidden-window runs measured 60 frames after warmup, including synchronized presentation. The median of the three run medians for Arrange with Piano roll was 8.33 ms before and after. ARC moved from 8.59 to 8.33 ms. Slow frames varied between runs. These figures describe this machine and the scenes tested. They do not measure audio latency or prove a general frame-rate improvement.

## Other editing controls

- Double-click a MIDI clip or use Ctrl+Alt+3 in Arrange. The piano roll follows the selected clip. Click the ruler to seek and scroll above the notes to change pitch range. The full editor has a Dock button.
- In 0.45 Tab switches Arrange and Session. Ctrl+Alt+4 or Ctrl+Alt+D toggles the rack. Ctrl+Alt+M toggles the mixer in Arrange. The lower panel, browser, velocity lane and track headers have draggable dividers. Drag the bottom edge of a track header to set a shared row height. Double-click a divider to reset.
- Normal exit saves the current layout to user preferences. Resizing a panel leaves undo history and project audio alone.
- Hold Ctrl before dragging to make a copy on a compatible track or inside a MIDI clip. The piano roll and the timeline have separate editing focus for Delete and Ctrl+D.
- Hover over an audio clip and drag the white handles just below the title. Double-click to remove a fade. Fades are stored in the project, and the source file is preserved.

## Suggested verification session

1. Open the showcase, start playback and toggle Mixer under Arrange. Adjust the lead, then select Show chain.
2. Click + on an audio channel. Add two ARC devices, open the second, and change its patch. Change the selected track in the main window. The editor should still identify the original channel and slot.
3. Move that device earlier in the chain. Check the patch, order and title again. Close the editor. The main view stays open.
4. In Devices adjust the saturator output trim, reset the meters, and replay the same phrase. Compare the held input and output peaks.
5. Save a copy and reopen it. Confirm the device order, patch, trims and MIDI clips.

## Next priorities

1. Add project-specific layout recall, including visible lanes per track.
2. Add ripple edits, time-range selection and crossfade curve controls.
3. Add independent hardware inputs, direct-to-disk recording and comping.
4. Improve the browser and launcher. Keep the Assistant on the [roadmap](ROADMAP.md) until audio and MIDI editing can safely preview and undo generated material.
