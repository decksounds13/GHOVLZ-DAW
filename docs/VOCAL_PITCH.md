# Clip pitch editing and arrangement controls

## Tune an isolated vocal

In Arrange, double-click the audio clip, or select it and click **Pitch** in the footer. Ctrl+Alt+3 also opens Pitch. MIDI clips use the piano roll. The lower editor shares the note editor's resizable dock. The detector works locally in the background. Use a single clean voice, ideally before reverb, mic bleed and doubling.

- **Drag up or down** to change the pitch. Shift-drag for one cent per pixel or use the -1 and +1 buttons. Releasing the mouse applies the change. Double-click a note or use Center to tune its center to the nearest semitone.
- **Steady** reduces pitch variation in 25% increments. Click again after 100% to return to natural movement. **Reset** restores the selected note's pitch and variation.
- **Right-click a note** at a syllable boundary to split it. Extremely short slices cannot be split. The waveform is unchanged.
- **Drag the small dot between two notes** to blend their pitches. A click starts an 80 ms transition. Drag right to widen, left to shorten. Double-click or right-click the dot to remove the blend. The available note lengths limit the transition. Adjacent notes share a continuous pitch clock. Short gaps remain dry, and gaps longer than 120 ms separate phrases.
- **Compare** switches the clip between the edited and original performance. The Original button switches back. Both states and note edits are undoable. Resetting a note leaves transitions independent.
- Click empty space to seek. Use the wheel to pan in time, Ctrl+wheel to zoom, and Fit to see the clip. Playback follows the playhead.

The original media stays intact. Project files save analysis and edits, and GHOVLZ reconstructs only the corrected passages from the source when loading. Save a separate copy before opening with an older build, which does not understand these edits. The pitch view uses the original recording's timeline. A looped source repeats the same edits. This first version targets single notes from one singer, with up to six semitones of change. Stacked voices, drum bleed, rasp and very fast phrases can mislead it. Listen in context before keeping a correction.

## Select and loop time

- Click blank space in a track to select one grid cell. Clicking close to a division snaps the playhead to that line. Drag across blank space or the lower third of a clip for a time range. A reverse drag works too. Drag the clip title or upper body to move the clip. Shift-click keeps multi-selection.
- Press **Ctrl+L** or right-click the range and choose **Loop selection**. L toggles looping. With no time range Ctrl+L still uses selected clips. Use Escape to dismiss the menu or clear the time selection.
- Right-click the range to set **both punch markers**, or set just one. Drag the red IN and OUT flags to adjust them. They share the loop boundaries. I toggles punch-in, O toggles punch-out. These controls never start recording. Start before IN for a lead-in.
- Drag either clip edge when the horizontal resize cursor appears. Snapping uses project time, including for a clip starting off-grid. The left boundary of audio stops at the start of its source. Alt while trimming or turning the grid off allows free placement. Fade controls remain separate.

## Audio setup

Click the bottom-right audio status. Click a device name or ASIO channel pair to open its list. A dot marks the current draft selection. Use the wheel or arrow keys, Enter to choose, and Escape to dismiss. Apply reconnects audio and saves the choice. Playback stops on Apply.

For playback without an input device, select WASAPI, choose the specific playback output and set Input to Off (playback only). System default follows Windows and can move to a newly attached interface.
