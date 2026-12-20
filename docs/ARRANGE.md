# GHOVLZ DAW 0.52 • Windows workspace

Use [Automation Listen](AUTOMATION.md) to show lanes directly from device controls. The transport toggle is next to **Auto Rec**. Select **Track** or **Clip** scope, touch a control and return keyboard focus to Arrange for **B** draw mode.

## Opening a session

The workspace appears at its fitted size after startup prompts. Plug-in trust, recovery, missing media and overwrite confirmations use the GHOVLZ window. Use **Tab** or **Left/Right** to choose a button, **Enter** to confirm the focused button and **Esc** to cancel. Confirmations start on **Cancel**. Scroll long file lists with the wheel or Page Up/Down. File and folder pickers, plug-in windows and system permissions are controlled separately.

## Zoom and snap

Find the **magnifying glass** on the right of the numbered strip immediately under the section markers. Anywhere over the numbers, drag **down** to zoom in, **up** to zoom out, or **sideways** to pan. You can combine these in one drag. The beat under the initial click follows the pointer. **Esc** cancels the gesture and **X** goes back after a zoom. Click without dragging to seek. A horizontal drag in the upper strip still draws a loop. During recording you can navigate the beat strip without seeking or editing the loop.

Arrange starts in **Auto**. **Ctrl+wheel** or a vertical drag down on the ruler reveals smaller divisions. The indicator beside Auto shows the current interval. At the widest zoom, a line can span several bars. Zooming in can reach **1/256** or **1/256T**. The ruler names bars, beats and, at close zoom, fractional offsets within a beat. The strongest vertical lines mark downbeats. Subtle lines continue under waveforms, notes and envelopes.

- Click **Auto** or press **Ctrl+5** to lock the current interval. Click **Fixed** or repeat the shortcut to resume adaptive changes.
- **Ctrl+1 / Ctrl+2** make Auto denser or sparser. In Fixed mode they halve or double the interval. **Ctrl+3** toggles triplets. **Ctrl+4** switches snapping off while leaving dimmer guides in view. Press it again to resume the same mode. **G** or a click on the resolution cycles the presets, Off and Auto. A fine locked grid can display only every few lines when zoomed out. The snap interval stays fixed.
- The same divisions guide time selections, ruler seeks and loops, splits, trims and rolls, punches, comp swipes, media drops and automation points. Clip automation uses the song grid and stores points relative to its clip. Pencil strokes remain freehand. Alt-drag between points still bends the envelope. Source and adjacent clip boundaries can limit an edge.
- Grid mode is a workspace choice for the running session. Piano Roll and Session launch quantization keep their own settings. After switching from the piano editor, click the timeline to give Arrange keyboard focus.

## Moving the project to another machine

Choose **File → Save Portable Copy…** and select a parent folder outside the current project. GHOVLZ creates a new folder ending in **- Portable**. Repeating the command adds a number. The working project, original files, undo history, save location and unsaved changes stay in place. A regular **Ctrl+S** still saves the original. Stop recording first.

1. Read **Portable Copy.txt** in the new folder. Transfer the entire folder, including subfolders. Open the folder with **File → Open project**.
2. Audio includes full imported and recorded sources, unused takes, Session slots and captured Sampler samples in the normal project WAV format. Identical sources can share one file. Mono clips may still include recorded audio from both sides of an input pair. Sampler projects include the three stock CC0 guitar banks so map changes remain available. The loaded guitar chart or the original companion file is included. Temporary fingering changes and unsaved generated chart previews are session views.
3. For Neural Amp Modeler VST3 0.8.2, the copy collects local .nam models and WAV cabinet IRs. Moving or renaming the project folder preserves the links. Leave asset filenames inside **Devices** unchanged. Unknown NAM formats are preserved with a warning. Missing or invalid required media stops the copy.
4. Install the same plug-ins separately, at the expected paths. Install and authorize Kontakt instruments and other external libraries. The report identifies required plug-ins. GHOVLZ cannot enumerate every dependency embedded in third-party state. Plug-in binaries and protected libraries stay external. Review the folder and any redistribution rights before sharing it.

## Tracks and devices

Right-click an audio or MIDI track header in Arrange or its channel strip in Mixer and choose **Duplicate Track**. The adjacent copy keeps the original routing, sends, clips, Session slots, takes, processing and automation. It shares the audio files. It starts unarmed, with forced input monitoring returned to Auto. Edit links and controller bindings stay with the original. Group, Return and Master channels do not offer this action.

Right-click a device title or a Mixer insert name for **Copy Device**, **Duplicate Device** or **Paste Device**. Paste inserts after the clicked device. Right-click an empty chain or its **+** to paste at the end. With a device title focused, **Ctrl+C**, **Ctrl+V** and **Ctrl+D** use the device clipboard, separate from notes and clips. Track automation follows copies. Clip envelopes copy only onto the same clips on the original track. Opening a different project clears the device clipboard.

Put ARC, kits, samplers, instrument racks and VST instruments on MIDI tracks. An audio track such as GTR L accepts audio effects including Neural Amp Modeler. An incompatible drop, move, chain or paste leaves the destination unchanged. If a saved audio track contains an instrument or an unverified plug-in, the device stays in the project with its settings and automation and is inactive. Drag an instrument by its title to a MIDI track to recover it. For missing audio effects, restore the plug-in and scanner and reopen the project.

## Recording and cleaning up takes

- **Record New Takes** in the Arrange header menu is off by default. Projects retain an explicit setting. Older tracks with no setting open in direct mode even if they already have takes. Direct recording replaces only covered material of the same kind when you stop. Loop capture stays linear. Use **Ctrl+Z** to restore the previous comp.
- Choose **Show Take Lanes** or **Hide Take Lanes** independently, or press **Ctrl+Alt+U**. Use **+ Take** to keep a selected clip manually.
- Right-click a take lane and choose **Delete Take**. A phrase already in the arrangement or a Session slot stays in place as an independent clip.
- Right-click the track header or Mixer strip and choose **Delete Unused Takes** to keep passes used in Arrange, Session or a linked comp. Cleanup affects the chosen track only. Neither command deletes audio files. **Ctrl+Z** restores the lanes.

## Moving clips without losing the groove

- Drag the **body** with the four-way cursor. Movement is relative to the grab point. A clip 12 ms late stays 12 ms late after a move by any number of divisions. The offset also survives a Ctrl-drag copy, a vertical track change or a multitrack move. All selected clips move by the same amount.
- For an exact start, grab the **gold corner** just inside the left resize handle. A hand cursor and the “Align start to grid” hint mark this narrow strip. It is at most 16 logical pixels wide. Zoom in if the clip is too short to leave room for it. A vertical move preserves timing in both modes.
- **Alt** bypasses snapping during the drag. **Ctrl+1 / 2** narrow or widen the grid, **Ctrl+3** switches triplets, **Ctrl+4** switches snap off or restores the previous resolution. Piano snap is separate. **G** cycles grid presets.
- The horizontal resize arrow trims. At a touching cut it rolls both sides while preserving source timing. Shift or Alt frees the edge. Ctrl at the resize arrow is the existing explicit overlap override. To copy, start farther inside the clip.
- Click to select. Ctrl-click toggles clips. Shift-click adds a run on one lane or adds a clip on another lane. Drag in the lower third or empty grid to select time. Use **Ctrl+E** to split at the marker, or at both ends of the dragged selection. **Ctrl+C / X**, **Delete** and **Ctrl+D** act on the intersecting material in a dragged range. Ctrl+V still requires an empty destination. Left and right arrows nudge selected whole clips.
- Ordinary moves, copies and duplicates replace the covered portion of existing same-kind material on their destination lanes. The outside pieces keep their source positions, clip envelopes and take references. Previously stacked incoming clips stay together. **Ctrl+Z** restores the previous arrangement. **Ctrl+Y** redoes. Preserve a separate project backup for longer-term recovery.
- See [recording and cleaning up takes](#recording-and-cleaning-up-takes) for direct recording and comping.

## Fades and envelopes

Drag the small squares just under the audio clip title inward to fade. Drag an end square right across a touching cut or a start square left across it to extend the audio from the grabbed side and crossfade the pair. The ghost curves show the available length. Escape cancels. Release commits both sides in one undo step. The waveform stays visible through the shading. The round handle bends the gain curve vertically. Paired bends remain equal power. Double-click the dot to reset the bend.

Select a square and press **Delete** to clear that fade. On a linked curve, the dot selects that side for Delete, which retracts the overlap on that side. **Ctrl+Alt+F** applies a fade to a range touching one outer edge or a crossfade to a range straddling one cut on one audio track. It also toggles a link on two selected overlapping clips when there is no time range. Hold **F** to emphasize handles. If the next source is missing, ambiguous, or has no spare audio, the crossfade cannot extend past that limit. Zoom in for narrow handles.

**A** opens automation, **B** switches drawing and **Alt-drag** bends a segment. Clip envelopes travel with the source through move, split, trim and copy. Matching track and device targets remap across lanes. Unmatched device curves are retained but inactive. Track automation stays at its timeline position. Select Clip scope for an envelope that follows the clip.

## Focus and navigation

| Windows gesture | GHOVLZ behavior |
| --- | --- |
| Tab | Switch Arrange and Session |
| Shift+Tab / F12 | Alternate Devices and Clip in Arrange |
| Alt+1 / 2 / 3 / 4 / 5 | Focus Session, Arrange, Clip, Devices, Library |
| Ctrl+Alt+3 / 4 / M / B / O | Toggle Clip, Devices, Mixer, Library, Overview in supported views |
| Alt+Shift+M or 4 | Full Mixer |
| Ctrl+T / Ctrl+Shift+T / Ctrl+Alt+T | Add audio, MIDI or return track |
| Ctrl+R / Tab | Rename the focused track or Arrange clip / commit and advance to next track name |
| F1 through F8 / F10 | Toggle tracks 1–8 / return to Arrangement |
| O / M | Metronome / computer MIDI keys on armed tracks. With M active use Z/X for octave, C/V for velocity and Shift for letter commands |
| Ctrl+Space / Ctrl+Shift+Space | Play the time or clip selection to its end / store the current playhead as the playback anchor |
| Ctrl+Shift+F or Alt+Shift+F | Follow playback in Arrange and the active piano roll |
| Ctrl+6 / 7 / 8 / 9 / 0 | Session launch grid of sixteenth, eighth, quarter, one bar or immediate |
| Ctrl+Shift+L | Select the loop across Arrange tracks. Click All to reset the loop |
| Ctrl+Alt+Backspace / Ctrl+Delete | Clear fades on whole selected clips / clear the focused automation lane |
| Ctrl+G / Ctrl+Shift+G | Group or ungroup tracks, or the focused native device in Devices where compatible |
| U / Alt+U | Fold or unfold a selected group / expand groups |
| Ctrl+Shift+E / Ctrl+Q | Export selected MIDI clip / request quit with the usual save checks |
| Ctrl+Shift+F8 / Ctrl+Shift+F10 | GHOVLZ meter strip / DSP monitor |
| Ctrl+Shift+A | Invert piano note selection, otherwise arm touch automation |
| 0 | Enable or disable the focused clip, slot, track or device |
| C / S | Arm or solo the selected channel |
| Space / Shift+Space | Play from the last edit anchor or stop / resume at the stopped position |
| F9 / Enter | Record or end a take / stop outside Session |
| Ctrl+Shift+R | Open WAV export |
| Ctrl+L / L | Loop the selection / toggle looping |
| Ctrl+wheel / Shift+wheel / Alt+wheel | Zoom around pointer / scroll in time / resize Arrange rows |
| Ruler drag down or up / across numbers | Zoom at initial beat / pan |
| Upper ruler strip / gold grips | Draw a loop / resize the loop and shared punch boundaries |
| Double-click ruler / Z / X | Frame selection or fit song / frame selection / zoom back |
| Ctrl+Alt+drag in lanes | Pan without moving clips |

Right-click a track header to insert tracks, change take behavior or use track commands. Input and output share Mixer routing. Ctrl-click pan to type a value. Double-click it to center.

In Session use arrows to focus a slot, Enter to launch and Ctrl+Enter to stop its override. Delete clears a focused slot. In Devices click a title, use arrows to step between devices, Ctrl+D to copy, 0 to bypass, Delete to remove. Drag titles to reorder or transfer. Hold Ctrl to copy across tracks.

In the piano roll, single-click empty space to clear selection and position the cursor. Double-click to insert or remove a note. B enables single-click draw and erase. Drag blank space in Edit mode for a marquee. Drag notes and ends to move or resize. Ctrl-drag copies. Arrows move, Shift+Up/Down transposes an octave, Shift+Left/Right changes length, Ctrl+Up/Down adjusts velocity and Ctrl+U quantizes note starts. Ctrl+Shift+M creates a MIDI clip in empty space bounded by the selection or the next clip.

For MIDI, Ctrl+E chops selected notes at the piano grid, Ctrl+J joins selected notes of each pitch and Alt-drag vertically from a note adjusts velocity. Use Page Up/Down to scroll pitches, add Shift for one row or Ctrl to move one horizontal page. Z and X frame selected notes and return. The piano version of H centers pitches. W fits the clip.

## Track sizes

Drag the horizontal line under a track, take or automation lane anywhere across the header or timeline. The line lights up and the cursor changes to a vertical resize arrow. Double-click a line to reset that lane. Alt with plus or minus changes the selected track heights. Alt+wheel changes the common scale while retaining custom proportions. Only the displayed heights are limited by available space. Envelopes and takes still page under the selected track. The project saves the scale and individual sizes. Sizing leaves audio and the musical undo list alone.

**H** fits evenly sized tracks with a second press to return. If minimum readable rows cannot fit together, scroll for the rest. Double-click **H** to reset all heights. **W** fits the song and restores horizontal scroll and zoom on the next press. These buttons also work from the keyboard outside text entry and the computer MIDI keyboard.

## Verification and remaining differences

The Windows workflow check uses the packaged SDL dispatcher with synthetic mouse, wheel and keyboard events and the native D3D11 renderer. It exercises real hit targets and a temporary test project. It opens no hardware or personal sessions. Offline coverage includes recording over a comp, continuous edge edits, signed snap deltas, linked fades and persistence. The loading surface waits briefly before appearing, counts media and device entries when known, and uses moving feedback for other work. Plug-in consent, recovery and missing-media prompts remain separate.

The reference is Live 12 on Windows with normal Tab navigation. These are the [shortcut tables](https://www.ableton.com/en/live-manual/12/live-keyboard-shortcuts/), [Arrangement and fades](https://www.ableton.com/en/live-manual/12/arrangement-view/), [MIDI editing](https://www.ableton.com/en/live-manual/12/editing-midi/), [Session](https://www.ableton.com/en/live-manual/12/session-view/), [mixing](https://www.ableton.com/en/live-manual/12/mixing/) and [devices](https://www.ableton.com/en/live-manual/12/working-with-instruments-and-effects/) used for this pass.

GHOVLZ keeps its own Mixer, Perform and Devices pages. Session mouse clicks launch immediately. Device grouping handles one selected compatible native device. Delete on a track needs an explicit single title selection. F9 starts or stops recording. Separate Shift+F9 arming and Session recording, scene rearrangement and multi-selection, device multi-selection, plug-in window toggling, reverse, warp, stretch, global insert/delete time, linked track envelope movement, MIDI note filters and independent fade start and end handles remain different or unavailable. WAV import, Mix to MIDI, punch switches and edit linking use their buttons. Use Alt+G for the guitar dock. Hardware and third-party plug-in behavior need separate verification.
