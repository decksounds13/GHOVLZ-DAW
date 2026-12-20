# GHOVLZ 0.49 | Automation and envelopes

## Automation Listen

1. Click **Auto Listen** beside **Auto Rec** in Arrange or Devices. On some widths the button reads **Listen**. You can also right-click a hosted VST3 editor’s Windows title bar and choose **Automation Listen**. Green means listening. Playback can be stopped or running.
2. In Arrange use **Track** for a song-wide envelope. To override it within one clip, select the clip and switch to **Clip**. Clip mode ignores touches on other tracks.
3. Click an automatable control. Arrange shows the relevant lane and keeps the VST3 window open. From Devices, the chain stays available in the bottom dock. GHOVLZ rack controls reveal their lane on release so the layout stays put while dragging. Moving a knob still changes its manual setting.
4. Touch another parameter to add a lane. Repeating a touch refocuses its existing lane. Two copies of the same device have separate lanes and carry their chain positions when their names match. In Track mode the selected track follows the device. Its previous lanes return when you switch back.
5. Click **Draw** in Arrange or press **B** with keyboard focus in the DAW. Draw a curve, or toggle Draw off to place individual points. Click **Auto Listen** again when finished. Save the project to retain edited envelopes. After reopening, select the track or clip and click **Show used**. Empty lanes and listening state are temporary.

A touch alone creates no points or undo step. Listen and automation recording are separate modes. Enabling Listen disarms Auto Rec and exits MIDI Learn. Arming Auto Rec, entering MIDI Learn, hiding automation or starting an audio or MIDI take turns Listen off. Existing right-click automation selection remains available.

### When a plug-in needs movement

GHOVLZ uses the VST3 editor’s optional parameter lookup on a local click and listens for the beginning of an edit. Some editors suppress parent click notifications or report a parameter only on the first value edit. In that case use the matching host rack knob, the existing parameter picker or a deliberate small move. Plug-in switches can change state on click. Use the picker for a switch you want to leave untouched.

Read-only, hidden, program and non-automatable VST3 parameters are excluded from Listen. A preset refresh, automation playback or a meter change does not select a lane. A plug-in that misreports an internal update as a user edit can still trigger a lane. The editor shortcut and click lookup apply to Windows VST3 windows. For legacy VST2 use GHOVLZ rack controls or the parameter picker.

## MIDI Learn

1. Connect a controller and open **Maps** at the top of the main window. Click **Next input** to cycle available ports or retry after connecting hardware. One MIDI input is active at a time.
2. Press **Ctrl+M** in the main window or ARC. Click a highlighted knob, fader, switch or trim. Turn a hardware control that sends absolute 7-bit CC. The first movement assigns that channel and CC. It leaves the current sound intact.
3. Repeat for more controls. Press **Ctrl+M** again to play the mappings. The same message can address only one target. Reassigning a control replaces its old mapping. To unmap, right-click in Learn mode or use **Remove** in Maps. Save the project to keep your assignments.
4. Press **Ctrl+Shift+A**, start playback and turn two knobs together. Each touched parameter writes its own envelope. With no new CC for about 250 ms, the gesture ends and playback resumes the existing curve. Stop or disarm to finish immediately. The selected channel shows the live lanes. Other mapped tracks also record in Track mode. Clip mode limits recording to the selected clip.

Mappings use channels 1–16 and CC 0–119. They respond without track arming. Track arming separately passes MIDI to instruments. The controller value sets an absolute position, with a logarithmic scale on wide positive ranges such as cutoff. Relative encoders, high-resolution CC pairs and motor feedback are outside this build.

## VST3 editor gestures

On Windows, drop a trusted VST3 onto a channel, approve loading it, then click its name to open its editor. If there is no compatible editor, use the controls in Devices. With Auto Rec armed and playback running, move a writable control. Its VST3 edit callbacks mark the start and end of the gesture. With MIDI Learn enabled, touching the editor control instead selects it for mapping.

The plug-in must report a writable parameter through the VST3 host interface. Internal modulation, preset changes and private UI controls may send no editable gesture. Structural project changes, including undo, can close plug-in windows. Reopen them from the rack.

## Record your first automation pass

1. In Arrange, select Synth Lead and show the Devices dock. Press **Ctrl+Shift+A** or click **Auto Rec** beside the tempo. The button changes to **Rec Track**. Space starts playback. Seek to bar 17 to hear the lead.
2. Drag **Cutoff 1** on ARC. The button reads **Writing** and a red trace follows your hand over the old envelope. Release the mouse to commit the gesture. Playback returns to the previous envelope or the manual setting outside the recorded interval.
3. Move **Res 1** for a second pass. Both lanes appear under Synth Lead. Press **Ctrl+Z** to undo one gesture. Press **Ctrl+Shift+A** again to disarm. The shortcut also works in ARC.
4. To record a clip override, select the MIDI clip, switch **Track** to **Clip** and play inside that clip before touching a control. Writing stops at the clip edge. When a clip gets its first pass, the rest of its lane starts with a copy of the current track curve, or the manual value. Later track changes will be masked until you disable or clear that clip lane.

**Auto Rec** works during playback independently of the audio Record button. With playback stopped or Auto Rec off, moving a control edits the manual setting. Recording uses touch mode. A quick switch or bypass tap lasts at least a sixteenth note where the next point and clip or loop boundary allow it. During an audio take, the take and its automation share one undo step.

While playing with Auto Rec off, drag an automated mixer fader or pan control to audition a value. Releasing the control resumes the active lane and preserves the manual setting. Enable Auto Rec to write a change. The transport Record button captures audio or MIDI notes separately.

Use rack knobs and selectors, ARC controls and envelope handles, input and output trims, device bypass, channel gain and pan. Mapped MIDI controls and supported VST3 editor gestures follow the same Track or Clip scope. Return to Arrange before recording a clip that is playing from a launched slot.

## Work with several lanes

Press **A** to show automation. **+ Lane** adds Gain, Pan or a device parameter. Click a lane name or its curve to focus it. **Show used** brings back populated lanes for the current scope, including suspended ones. Use the range arrows or scroll over the stack when more lanes exist than fit. Hide a secondary lane with **×**. Hidden lanes still play. **Clear** deletes only the focused envelope.

## Try a filter sweep

1. Select the **Synth Lead** clip in Arrange. Press **A** to open the lane.
2. Click **Device** in the lane header. Choose ARC, then **Cutoff** with the ID **cut1** on page 2. You can also right-click the Cutoff 1 knob in Devices. For selectors that already use right-click, use Alt+right-click.
3. Leave the scope on **Track**. Click two different heights to create a ramp. Alt+drag between them to bend it. Double-click with Alt to straighten it.
4. Click **Track** to change the scope to **Clip**. The editable area is limited to the selected clip. Press **B** to draw a sweep over the ramp. Release the mouse to apply it. Press **B** again for point editing.
5. Play across both clip boundaries. Click **Active** to suspend the override and hear the track ramp. Click **Off** to restore the override, or **Clear** to erase just the current lane. **Ctrl+Z** undoes one edit or stroke.

## Editing

- Drag a point to move it on the selected grid. Freehand drawing ignores the grid and simplifies the captured stroke. Double-click a point to reset its value. Right-click to remove a point, or select it and press Delete.
- Choose Gain, Pan or Device. Use the arrows beside the device name to change inserts. The other arrows and Page Up / Page Down move through parameter pages. Track, Clip and Both identify stored envelopes.
- Continuous controls interpolate between points. Discrete controls hold their value to the next point. The nearest point is held before the first point and after the last one. Editing a suspended envelope reactivates it.
- The lane follows the selected row. Return and master rows are visible while automation is open. Lane visibility follows the current workspace. Envelopes are saved with the project.

## Which value is heard?

For each target, an enabled clip lane with at least one point takes priority for the duration of the clip. An empty, disabled or absent clip lane inherits its track lane. With no active lane, the device or mixer uses its manual value. Drawing a single point can deliberately hold a value, even if it matches the default. Merely opening Clip leaves the track unchanged.

Clips store local time, so their points move and copy with the clip. Splitting keeps the curve continuous and resets the second half’s local time to zero. In an overlap, the most recently started clip with an active envelope for that target wins. If starts tie, the later clip in the track list wins. A launched slot repeats its own stored envelopes. Editing is in Arrange.

The same playback logic runs during WAV export. Gain and pan update per sample. Device controls update at the start of each processing block and at clip boundaries. Changing lookahead or EQ phase during playback can shift timing because delay compensation is calculated when the signal path is built. Writable VST3 parameters depend on what each plug-in exposes.

## Instrument envelopes

Open ARC and select **Filter + env** (or **Detail** at small sizes). The amp and modulation plots have three colored handles for attack, decay and release. Drag them vertically to change curvature. Double-click a bend to reset it. White nodes adjust time horizontally. The decay node also adjusts sustain vertically. The time axis expands short stages to make the handles easier to grab.

In full Devices, Wavetable has an ADSR graph and Sampler has attack and release. Their bends are available in the automation picker too. These are per-note envelopes. For a freehand shape tied to the song, use Draw on a track or clip.
