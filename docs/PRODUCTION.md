# GHOVLZ 0.30 production guide

For a first guitar session, use **1 Arrange** for the timeline and **4 Mixer** for interface inputs, monitoring and levels. **5 Devices** and **6 Piano roll** expand the editors. **2 Session** launches clips and scenes. **3 Perform** gives the same scenes large pads and an optional mixer. **7 Library** toggles the left sidebar. **9 Assistant** includes Mix to MIDI, Split stems and [prompt-based sound design](ASSISTANT.md). Hover the views for shortcuts.

**Tab** switches between Arrange and Session while keeping the selected channel. Tab completes a tag while you are typing a search. **Ctrl+Alt+M** toggles the mixer below Arrange. **Ctrl+Alt+4** or **Ctrl+Alt+D** toggles the selected device rack in Arrange and Mixer. In Arrange use **Shift+Tab** or **F12** to alternate between the lower rack and piano roll. **Ctrl+Alt+3** toggles the piano roll directly. **5** is the full rack.

See the [effects guide](FX_AUDIT.md) for the new graphs, gain staging, signal flow and limitations. See [factory starting points](PRESETS.md) for vocal, drum, guitar and stereo chains.

## Find sounds and build racks

Open **Library → Presets → Racks** and try Velvet Glass on a MIDI track or Parallel Drum Crush on an audio track. Select **Build** on the device to mix the layers. See [building racks](PRESETS.md#build-an-instrument-or-effect-rack) for grouping, mapping and saving.

Select **WAV** or **MIDI** in the Library. The Windows portable includes 16 sounds in **808 One Shots** and 12 two-bar phrases in **Starter MIDI**. The repository script `tools/make_starter_midi.py` can regenerate the phrases in an output directory. Add your own folders, refresh after changes, and star frequently used files. Dragging a WAV from Explorer onto the Library adds its folder.

With **Auto** enabled, click a file or use **Up / Down** to listen. **Ctrl+Enter** toggles preview. **Esc** stops it. Adjust preview level separately from the mix. Preview covers up to 12 seconds. WAV playback keeps the original pitch. MIDI uses stock instruments at the project tempo, including drum parts for the Modern & Massive Halpern map. These previews leave the transport, live plug-in settings and undo history alone.

Double-click or press **Enter** to import at the playhead on a new track. Drag to choose a position. WAVs can land on an audio lane or in the new-track area above the arrangement. The preview highlights conflicts before you release. Use **Import** for the regular file chooser.

## Copy parts and recover recordings

**Ctrl+C / X / V** copies, cuts or pastes selected clips or piano-roll notes. For clips, choose the top destination track and place the playhead. The earliest copied start snaps to the grid. Other start times and track spacing stay relative to it. When stopped, the playhead advances for repeat pastes. The entire operation is one undo step. Resolve incompatible destinations, overlaps or notes outside the target clip before trying again.

When opening a session or its previous save, choose **Locate audio** if GHOVLZ reports unavailable recordings. Pick one folder containing all missing WAVs with their original filenames. New saves record sample rate, channel count and frame count for matching. Older projects may have less information. Recovery leaves your current project alone if any file fails validation. Check the recovered audio and use **Save As** to keep a separate copy.

## Drag MIDI between the Library, Assistant and arrangement

- In **9 Assistant → Generate MIDI**, grab the notes in the preview. Drag a few pixels to reveal Arrange. Drop on an empty part of a MIDI lane, or on the **+ New MIDI track** strip above the lanes. The outline snaps to the arrangement grid. A red outline means that a clip would overlap or the track cannot receive MIDI. Press **Esc** to cancel.
- In **Mix to MIDI**, drag one enabled Drums, Bass or Melody preview into Arrange after analysis. Drum hits follow the current filters and note map.
- In the left **Library → MIDI**, drag any saved phrase the same way. **+ Folder** indexes MIDI files inside a folder. Use **Refresh** after adding or removing files outside GHOVLZ. Search by name or folder and star favorites. Enter in the MIDI search field inserts the highlighted result on new tracks at the playhead.
- From Explorer, drop a **.mid** or **.midi** file on the Library to register it, or on a lane to insert it. Drop a MIDI folder on the Library to index it. Dropping a MIDI file over another workspace adds tracks at the playhead.
- Drag one arrangement clip containing notes back to the Library and choose where to save it. This exports the visible phrase and keeps the original clip. Files saved through **Save MIDI** in Assistant or **Save .mid** in Mix to MIDI also appear in the Library. The Library remembers file locations in local user preferences. Keep the files at those locations.

While dragging, scroll through tracks, Shift + wheel to pan, or Ctrl + wheel to zoom. A drop on the track header uses the playhead. Existing devices stay in place. **Ctrl+Z** reverses a completed insertion, including all new tracks.

MIDI import reads note events, velocities and timing from Standard MIDI File formats 0 and 1 with ticks per quarter note. Project tempo governs playback. Each nonempty file track and channel becomes a separate part with the same time origin and end. The first part goes on the destination track and any others get new tracks. Channel 10 uses Drum Machine on a new track, with the closest built-in mapping. Other channels use ARC. Imported pitches remain unchanged. Controller data, program changes, tempo maps, SMPTE timing and Type 2 files are unsupported. One drop accepts up to 32 parts and 200,000 notes.

## Monitor a mix or individual channel

Press **Ctrl+Shift+F8** or click **Meters** for the [top meter strip](METERS.md). Click Master to follow a selected channel. Switch between Pre FX and Post to compare both sides of the chain, or click any module to enlarge it. Open **Settings → Metering** to select displays or open resizable windows. Double-click a graph for fullscreen. Press **Esc** to return. Mix starts 90 logical pixels high. Try **3D spectrogram → Float** to see frequency over time without adding height to the strip.

## Find an expensive channel

Click **DSP** beside Audio setup or press **Ctrl+Shift+F10**. Play a busy passage, click **Reset peaks** just before it starts and **Freeze** at the end. Click **Peak** to find short spikes or **Audio load** for sustained work. Click **Est. total** for the largest channels by estimated memory. **Track order** restores arrangement order. Scroll or use Page Up and Page Down. Hover a row for shared audio, DSP storage and late buffers. Click the row to open that channel's devices. **Esc** closes the monitor. Space still controls playback.

**Audio load** compares elapsed audio processing time with the buffer duration. For example, 128 frames at 48 kHz give the engine about 2.67 ms. A callback taking 1.33 ms uses about half the time. The load meter averages about 350 ms and the graph shows up to 20 seconds while open. Peak holds the highest single callback percentage. **Last ms** is the most recent buffer time. Late buffers exceeded the time budget and can indicate a dropout risk. The audio driver may report different results.

Each track includes processing in its inserts, including third-party plug-ins. Group, return and master rows show their own work. The project includes shared scheduling, routing and other overhead, so percentages need not sum to the project figure. **App CPU** measures the whole application across logical processors. A modest CPU reading can coincide with high audio load.

**Est. total** combines audio data, MIDI, automation, saved device state and known engine and native device buffers. Shared recordings count once per project and are split across the tracks using them. Unused audio in the project pool contributes to the project total. Live plug-in allocations such as Kontakt sample libraries, undo history and some internal allocations cannot be reliably assigned to tracks. **App in RAM** shows the process working set. **Private** shows the Windows private commit, which can include paged-out memory. These two figures overlap. To investigate a sample library, watch the process figures before and after loading it.

## Refine a sound or write a phrase

Select a channel and press **9 → Tweak rack**. Choose all native devices or use the arrows to isolate one. Describe a change. Review the proposed settings, ask for changes and apply the combined result once. Press **9** again to continue refining it. **Generate MIDI** uses the project tempo and meter. Choose a bar count, choose **Drums** or **Melodic**, then listen and insert or save. Both workflows have offline examples. [See setup, scope and examples](ASSISTANT.md).

## Transcribe a full mix

Choose **Mix to MIDI** in the left Library. Choose Full mix, Audio clip or WAV file. Choose MIDI, Stems or MIDI + stems. New project places a muted source above playable tracks. Add here keeps the current arrangement. Export selected stems as WAVs or MIDI parts as a .mid file. See [Mix to MIDI](MIX_TO_MIDI.md) for the Modern & Massive mappings and limits.

## Protect your work

Use **Ctrl+Shift+S** to save a new project folder. Later saves retain one previous project manifest. **File > Previous save** opens that earlier version from its project folder as an unsaved copy. Save the recovered version in a new folder. The same plug-in consent prompt applies.

## Recover a session

GHOVLZ schedules a local copy about five seconds after the first edit. It checks for newer edits a minute after a successful copy and requests another copy when you finish a take. Recording, active gestures and file dialogs can delay a snapshot. Open **Settings → Snapshot** to request one and check the status beside the button.

After an interruption, choose **Recover session** at startup. Cancel keeps the copy available in **Settings**. Recovery opens the most recent interrupted session as an unsaved project. Use **Ctrl+Shift+S** and choose a new folder. You still decide whether to load third-party plug-ins.

On Windows the recovery folder is `%APPDATA%\Decksounds\GHOVLZ DAW\Recovery`. Copies are unencrypted and can include the full source WAVs with both channels. Saving or discarding a project clears its current temporary copy. Copies from interrupted runs remain on disk, even after recovery. Keep enough free space for the audio. The last copy can miss recent edits, an unfinished recording or private plug-in editor state. Save important work explicitly and keep separate backups.

## Choose your audio interface

Open **Settings → Audio setup**. The Windows preview detects interfaces automatically on a fresh setup and checks for hardware changes while idle. See [Record guitar with NAM](ASIO.md) for ASIO channel pairs, driver timing, low-latency monitoring and per-track offsets.

Select **WASAPI** and use the arrows to choose independent input and output devices. Disable input for playback only. Choose an engine and export rate of 44.1, 48, 88.2 or 96 kHz and request a buffer of 64 to 2048 frames. Compare the requested block time with the active output period. Round-trip latency also includes input and processing.

**Apply** stops playback and tries the selection. The app remembers successful choices for the current user. If a change fails, it tries the previous setup. A missing named endpoint can leave audio offline. Reconnect it and use **Refresh list**, or choose another device. **Defaults** stages the system devices, 48 kHz and 256 frames. Use **Auto detect → Apply** to restore automatic selection.

## Edit a MIDI phrase

- In either piano roll, hold **Ctrl** and scroll over the notes to zoom around the pointer. **Shift** and scroll pans through time. Scroll alone to change pitch range. Double-click the ruler or choose **Fit** to see the whole clip.
- Click an empty cell to add a note. Drag from an empty cell to select a group. Hold **Shift** to extend the selection or press **Esc** to cancel the rectangle.
- Drag a selected note edge to resize the group. Drag a selected velocity stem to adjust the group together. Undo reverses one gesture at a time.
- To record without a controller, arm a MIDI track with ARC and start recording in the main window. Use ARC’s on-screen piano or the computer keys in its floating editor. Play one screen key at a time. The notes reach the same armed MIDI tracks as controller input. Outside recording the keys audition the instrument.

## Launch in time

Session and Perform share a **Launch** button. Click it to cycle from **Now** to **Beat** to **Bar**. Start playback first to queue a clip or scene for the next boundary. With transport stopped, the first launch starts immediately. The choice applies to new launches and resets to Now on a fresh start.

Look for a clock in Session or **Queued** in Perform. Click a pending cell again to cancel it, or click **Cancel** to clear the queue. Individual tracks can wait for different launches. A new scene replaces the pending requests. A short arrangement loop can wrap before the launch fires.

## Move between workspaces

1. Select **Presets** in the left Library and search for a factory patch. Drag it to a track or press Enter to insert a new device. Favorite or tag a patch independently of its device.
2. Double-click a MIDI clip. Use the piano grid menu or **G** while the piano roll has focus. **Ctrl+U** snaps selected note starts, or every visible note start when none are selected. Note lengths and velocities stay intact.
3. In Arrange, select one or more clips. **Ctrl+L** loops their full span. Edits outside the range keep those markers in place. **Ctrl+Shift+L** selects the loop. Click **All** for the full song.
4. Select one clip per track. Press **2** for Session and choose **+ Selection**. Click a filled cell to launch it or the scene name to launch the row. Empty cells leave other playing slots alone. Hover a filled cell for **Arr** to copy it to the playhead or **x** to clear it. **Arr** beside a scene copies the row.
5. Press **3** for Perform. Use the **Mixer** toggle for live levels and mute or solo controls. **Back to arrangement** ends the launched overrides. Launch timing defaults to Now.

## Record from one stereo pair

In Mixer click the input or output control. Choose **Stereo 1+2**, **Mono L** or **Mono R**. Auto monitors only when armed, In always monitors, and Off records without software monitoring. The input meter still works when armed. Choose Off when monitoring directly through an interface.

**Before sharing a project**, remember that the source WAV stores both sides of the input pair, even for mono clips. A mono clip remembers which side to play and export. Use the rendered mix to share just the intended audio.

The desktop attempts to reconnect on a device stop or reroute notification. This ends an active take first. **Settings → Audio setup → Restart audio** retries the current selection. Verify levels before recording again. Right-click a send to remove just that send. Shift-drag for fine changes.

## Arrange a section

In Arrange, select one or more clips and press **Z** (Focus) to frame the selection across tracks, with room to drag trim and fade handles. When no clip is selected, **Z** frames the enabled loop. **W** toggles between the full song and the previous view. **X** (Back) restores the previous horizontal view, even after panning or wheel zoom. You can step back through up to 16 Focus or Fit changes. These controls leave playback, selections and project undo history intact. Narrow toolbars show **Z** and **X** in place of the longer labels.

Drag from empty timeline space across the clips you want. Hold **Shift** to add to a selection. A simple click still seeks. Drag a selected clip to preview the whole move, hold **Ctrl** for copies and press **Esc** to cancel. Scroll the wheel to reach other rows while dragging or hold **Shift** and scroll through time.

A selection keeps its timing and row spacing. Audio goes to audio tracks. MIDI goes to MIDI tracks. If any destination is incompatible, releasing the mouse cancels the entire move. Undo reverts a completed move in one step.

Clip gain and pan follow the destination channel. Device envelopes follow the same device type and plug-in path by occurrence in the destination rack. If no device matches, the envelope stays in the clip with its old device ID and has no effect there. Track automation stays with the source track.

## Link multitrack edits

Select audio or MIDI headers with **Ctrl-click** or **Shift-click**. Click **Link**. A shared badge such as **L1** identifies tracks edited together. Select a member and click **Unlink** to remove it, or select all members to dissolve the edit link. The link stays with the project and leaves the mix routing intact.

Click a clip to select its matches on linked tracks. Both edges must align. Moving, copying, trimming, fading audio, splitting, duplicating and deleting affect the matching clips in one undo step. **Ctrl+E** splits the selected clips at the playhead. Partially overlapping clips stay independent. Note edits inside a MIDI phrase stay local to that instrument.

For a DI and microphone pair, assign Left and Right inputs and arm both tracks. Record passes together. Drag across one take or click **Use** to change both comps at the same time. The editor checks for the matching recorded pass, even if the lane order differs. If a member lacks the pass or cannot cover the whole range, nothing changes. Select aligned existing clips and use **+ Take** to save a matched set. Hold **Listen** for an individual channel comparison.

### Group a set of channels

In **Arrange**, click a track name, then **Ctrl-click** to add or remove individual headers, or **Shift-click** to select the visible range. Choose **Group** or press **Ctrl+G**. The new group sits above its members, feeds their previous destination and appears as a bus in Mixer. Rename it with **Ctrl+R**. Add a compressor, adjust gain or solo the bus to hear the entire group. Click the disclosure arrow to collapse or expand its members. The disclosure state is saved with the project. Folding leaves playback and recording unchanged.

Select tracks with the same output. You can group existing groups, including a selection that also contains some of their children. Each subgroup stays intact. Returns and Master sit outside the hierarchy. Routing a track into or out of a group in Mixer updates its position in Arrange. Edit links and bus membership are independent.

**Ctrl+Shift+G** on a group or one of its direct members sends those members to the group's previous destination. The DAW keeps the empty bus if it has devices, sends, mixer changes, automation, MIDI mappings or clips. **Ctrl+Z** restores the previous group routing in one step.

## Link a transition

Drag a fade square across the join between two touching audio clips for a linked equal-power crossfade. The pair follows subsequent edits. Hover the crossing and click its badge to select both clips. The gold grip near the bottom of the overlap trims the outgoing edge.

Automatic linking skips manual fades and ambiguous three-way overlaps. Select two overlapping clips and press **Ctrl+Alt+F** to link or unlink explicitly. Editing a fade handle releases the link. Copy both clips together to keep a new independent linked pair.

## Route a drum bus

Press **4**, click the kick channel’s **Out** selector and choose **Route through a new group**. Rename the new group with **Ctrl+R**. On the other drum channels choose the same group under **Out**. Add a compressor to the group to process the summed signal. Use **+ Group** for an empty bus. **Ctrl-click Out** to jump straight to the destination channel, even when it is offscreen.

Groups can feed other groups up to 16 levels. The picker disables feedback routes. Removing a group in Devices reconnects its children to the group’s previous output. Returns feed Master. External hardware routing is separate and remains pending.

### Trace a mix from its destination

In Mixer or the mixer dock below Arrange, click **Sources** on a group, return or Master strip. The number counts direct connections. At the smallest strip size a group may show **In** with that number. Switch to **Connected** to hide unused routes or **All channels** to add more. Scroll to page through long lists.

* Click a channel name to jump to its strip. The small meter shows that channel's output. **M** and **S** control the source channel throughout the mix.
* On a group or Master, **Route here** moves the source's output to this bus. The current output button opens the routing picker for that source. Removing a channel from a group with **To Master** or **To** followed by its parent name bypasses just that group. Feedback routes are unavailable.
* On a return, **+ Send** adds a parallel post-fader send at −18 dB and keeps the main output intact. Drag the level, hold Shift for fine changes, or use **Pre** and **Post**. **Remove send** disconnects only that source. Clicking a source name reveals the corresponding send page in the full mixer.

## Balance a part without losing the mixer

Press **4**. Click a native effect name in a channel strip to open its rack below the faders. Drag the divider to resize it. Double-click the divider to restore automatic sizing. **Hide rack** makes space for longer fader throws. The mixer rack remembers its own height on normal exit. ARC and supported plug-ins still open their dedicated editors.

- Grab anywhere on the fader cap. Hold **Shift** when starting a drag for fine adjustments. Double-click for unity gain.
- The two bars show left and right levels. Click a strip meter or its held peak to reset it. Red flags a sample peak at or above 0 dBFS.
- **Solo** comparisons leave the previous edit at the top of Undo. Solo states still belong to project snapshots.
- During playback, the purple indicator identifies automated controls. **Track** or **Clip** identifies the active gain envelope. Drag automated gain or pan to audition a change. Release to resume the envelope. To write the gesture, enable **Auto Rec** first and check the Track or Clip scope.

## Share an effect

1. In Mixer, click **+ Return**. The new return is selected.
2. Drop a reverb or delay onto it and turn the effect fully wet. A return with no effect adds a dry copy.
3. Click the return name on each source strip to add a send at −18 dB. Drag the amount and choose **Pre** or **Post**. The arrow buttons beside Sends page through pairs of returns.

## Capture a take

**Ctrl+Shift+T** adds a MIDI track with ARC. **Ctrl+T** adds an audio track. Adding either from Mixer keeps Mixer open. Arm the track with its **R** button, then use the transport Record button or the **F9** shortcut. Play MIDI notes or feed the stereo input. **Enter** stops the take.

### Count in before a take

Click **Count** beside Click or press **Shift+M** to cycle through Off, 1, 2 and 4 bars. Off is the initial setting. The DAW saves this choice with your window preferences. **M** still toggles the normal metronome. The count-in works with Click off and ends cleanly at the selected start position.

Arm your guitar or MIDI track, stop playback and place the playhead where the take should start. Press **F9**. Listen for the accented first beat of each bar. The countdown shows the beats remaining, and the row of dots follows the meter. The transport stays in position during the count and your monitored input remains audible. **Enter** cancels the count without adding a clip. If playback is already running, **F9** starts capture immediately.

### Punch a replacement

1. Drag across the Arrange ruler to mark the phrase. Press **P.In** to enable Punch In at its left edge and **P.Out** to enable Punch Out at its right edge. The switches work independently and use the current loop markers.
2. Arm the track. Click the ruler before the phrase to leave some time to play along. Press **F9**. Use **Shift+M** before recording for an optional click count-in. After the count, the transport plays the existing comp and monitors the input up to the In marker.
3. At In, the new performance replaces the earlier take in your monitor. A MIDI key held from pre-roll starts a note at In. Releasing a key exactly at In leaves it out. At Out the transport stops, then the engine finishes receiving the interface's delayed audio. Events at Out are excluded. The new pass appears in Takes. **Ctrl+Z** reverses the edit.
4. With In alone, press **Enter** to finish manually. With Out alone, capture starts at the current position. Starting between the markers records from that position. Stopping during pre-roll leaves no take. Starting at or after an enabled Out requires moving the cursor earlier.

Punch runs once and temporarily ignores loop wrapping. Turn both switches off for repeated loop passes. The normal loop setting remains available on playback. Input latency compensation trims the delayed prefix and waits for the matching tail when stopping automatically at Out. Stopping manually retains the aligned audio received so far. Audio and MIDI take limits count the captured section.

With **Record New Takes** enabled, punching over regular arrangement clips of the same type first preserves them in take lanes. The new recording replaces only the captured interval in the comp. Separate backing tracks stay audible. Save in 0.25 to retain punch switches, linked passes and group folding.

### See what is recording

Arrange shows the incoming dry audio and MIDI notes in coral on each armed track while recording. The stereo view separates left and right. Gold waveform peaks indicate a sample at or above 0 dBFS. A single-input take shows only the chosen input. Notes extend until release and appear brighter while held. The preview follows the current pass through the loop and shows its pass number. The audio position includes the recording latency correction.

The timer shows elapsed and remaining time, with a warning in the last 30 seconds. The maximum is **10 minutes** at 44.1/48 kHz or with MIDI alone. Audio takes share a ceiling of 28.8 million stereo frames, giving 5 minutes at 96 kHz and 2 minutes 30 seconds at 192 kHz. Available memory can reduce the limit. MIDI capture holds up to 65,536 notes. Save your project between passes.

## Build a comp

1. In **Arrange**, drag across the ruler to set a loop, even on an empty track. Hold **Shift** to ignore the grid. A click on the ruler still seeks. You can also select clips and press **Ctrl+L**.
2. Right-click the header and check **Record New Takes**. Arm the track, press **F9**, play several passes and press **Enter**. Arrange opens the take lanes for the focused recording when there are multiple passes and automation is closed. The last complete pass plays by default. A short final pass stays available below. The DAW skips empty MIDI passes. A new recording over an earlier take replaces the overlapping part in the comp. During recording the armed input replaces playback of those earlier takes, so you hear the live performance.
3. Click **Takes** in the track header or use **Ctrl+Alt+U** to show or hide the lanes. The newest take appears first. Scroll over the lanes or click the arrows for other passes. The row above them is the audible comp. Green sections on the lower rows show the source of each phrase.
4. Hold **Listen** to compare one pass through that track's devices with the other channels playing. From Stop, it starts at the take and returns to your previous position on release. During playback it compares at the current position. Finish any Session playback first.
5. Drag horizontally across a take to replace just that phrase, in either direction. **Shift** skips the grid. **Esc** cancels the drag. Click **Use** to replace the full range of a pass. Comp cuts use short audio fades of up to 2 ms. MIDI notes crossing a cut retrigger at the boundary. **Ctrl+Z** undoes each edit in one step and **Ctrl+Y** restores it.
6. Save the project. An audio recording shares a single media file across its passes. The arrangement and WAV export use the chosen slices. Other source performances remain available when you reopen the project in 0.25.

To comp existing clips, select a clip, right-click its track header, choose **Show Take Lanes**, and click **+ Take**. Do the same for any other performances at that position, then choose **Use** on a starting pass. Other ordinary clips stay layered independently. Moving a comp slice to a different time or track creates a regular arrangement clip. Its original take stays at the recording position.

See [take cleanup](ARRANGE.md#recording-and-cleaning-up-takes) to remove old passes. Displaying takes leaves the recording setting unchanged.

Take lanes and automation share the space beneath the focused track. Switch back with **A** for automation or **Ctrl+Alt+U** for takes. Link tracks to comp matching passes together. Unlinked tracks remain independent. A recording with more than 2,048 passes from an extremely short loop stays as one continuous take. Older builds can play the arrangement but cannot preserve the take lanes on save.

## Edit and print

- Shorten a MIDI clip and extend it again to recover notes beyond its visible end. Editing the trim leaves the original note lengths intact.
- Changing tempo keeps unwarped audio anchored at its start beat and preserves its duration and source offset in seconds.
- **Ctrl+Shift+R** opens stereo 24-bit WAV export. **Full mix** ignores solos and respects mutes. **Audition mix** respects both. Check the names shown before choosing the file.
- Choose the arrangement or one pass through the loop region. Pick an FX tail from Off to 30 seconds. The default is 0.25 seconds. The preview includes the tail in the duration.
- Export uses arrangement playback, excluding the click and live inputs. Check the status message for peak level, silence or clipping. The application can be busy during offline rendering. This command writes a single stereo file. Separate stem export is still pending.
