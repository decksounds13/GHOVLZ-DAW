# GHOVLZ 0.31 • Split stems and Mix to MIDI

Open **Mix to MIDI** from the left Library. For audio stems, choose **Stems** or press **9** and open **Split stems**. Processing stays on this computer.

## Turn a song into a playable project

1. Set the project BPM to the song tempo if known. The detector preserves elapsed time and uses project BPM for the beat grid. It does not estimate a tempo map.
2. Choose **WAV file** for a bounce, **Full mix** for the arrangement or **Audio clip** for a selected dry clip. Choose **MIDI** or **MIDI + stems**.
3. Start with **Balanced** and **Stem assist**. Click **Analyze**. The separator extracts percussion before detecting hits. It checks attacks against the original stereo waveform and sends the remaining tonal audio to the bass and melody detector. Choose **Direct** in MIDI mode to compare with the previous full-mix detector. Try **Strict** for fewer false triggers or **Sensitive** for quiet attacks.
4. Review the notes. Click a part or an individual drum name to exclude it. Check the drum map below. Changing note assignments updates the generated MIDI and stock pads together.
5. **New project** opens a fresh arrangement with a muted source track, Drum Machine on drums and ARC on the pitched parts. The default patches are Steel Room, Deep Current and Glass Keys. Empty parts are skipped. Press **Space** to play. Use **Ctrl+Shift+S** to save to a new folder. Save any current edits before switching projects. The app asks for confirmation when there are unsaved edits.
6. **Add here** adds the chosen tracks to the current project in one undo step. Existing tracks stay unchanged. Mute them if you hear doubling. A WAV input adds its own muted reference. An existing audio clip keeps its timeline position.
7. Choose **Save .mid** for other DAWs. The type 1 file includes project tempo, track names, note timing, duration and velocity at 960 ticks per quarter. Drums use channel 10, bass channel 1 and melody channel 2. Inside GHOVLZ, replace the stock drum instrument with your matching kit on channel 1 or Omni.

## Rebuild the selected parts

After **Analyze**, choose **Rebuild** to audition a new arrangement. **Local rebuild** uses the built-in instruments and fixed settings offline. You can also send a prompt to adjust the groove, notes, levels, presets and movement. **Listen** plays a preview before **Create project** opens the new arrangement with a muted reference. See [Studio Assistant](ASSISTANT.md#rebuild-a-section-from-a-recording) for the note limits and exactly what is shared when you click Send.

## Check tom fills and cymbals

Stem assist uses the original recording to check the resonant tail of each drum attack. It looks for rack and floor toms during rolls, sustained crashes and repeated ride strikes. It keeps simultaneous kick and snare hits when it detects a layered fill. Direct mode uses the original single-pass detector.

Each drum has its own preview row. Hover over a drum card to highlight it. Click the name to toggle the drum, or drag its **Min vel** bar to exclude hits below a MIDI velocity from 1 to 127. The mouse wheel adjusts by one, or ten with Shift. Right-click the bar to turn filtering off. If the count reads **12 / 15**, the preview and export retain 12 of the 15 hits. Velocity measures how hard a note plays. Quiet correct hits can be filtered out too.

These edits update the preview, exported MIDI and generated clips immediately. They leave the analysis and stem audio intact. Reopening the panel resets the filters. Listen for ride notes classified as open hats and bass notes classified as toms, especially in busy mixes. Use the drum piano roll to correct individual notes.

## Use the separated audio

- **Stems** shows peak waveforms for drums, bass and remaining music. Switch between the three output tabs after an assisted analysis without running it again. Each preview scales to its own peak. The values show peak dBFS.
- Toggle each stem to include or exclude it. **Save WAVs** writes 24-bit WAV files into a new numbered subfolder. If any peak exceeds full scale, all stems are lowered by the same amount. Large exports may briefly occupy the UI.
- **Stems** creates playing audio tracks. **MIDI + stems** starts the retained stems muted when playable MIDI exists. In a fresh project the original audio always starts muted. To compare with the original, mute the generated parts and unmute the source.
- Separation uses harmonic and percussive time-frequency masks and a low-frequency crossover. The three unscaled signals sum back to the input. Bass instruments can share frequencies with drums, and vocals stay in Music. This build has no separate vocal stem.

## Play Drum Machine

Click **+ Drums** at the bottom of the Library for a new track with Warehouse 909, or insert **Drum Machine** from the instrument list. The device uses eight synthesized voices with velocity, open/closed hat choke and stereo width. Click pads to audition. Its factory kits are Deep 808, Warehouse 909, Pocket 606, Gated 80s and Steel Room. The sounds use original synthesis. No commercial samples are bundled.

Click the preset name to switch kits without moving your MIDI assignments. Use the control pages for individual levels and MIDI note assignments. Press **6** with a drum clip selected for named rows. Click the names to play them, draw notes on the grid, or move a group between rows. **All keys** returns to chromatic editing. Unmapped notes or duplicate assignments automatically show the full keyboard.

## Map by MIDI number

The first choice is **Modern & Massive / Halpern**. Check kick and snare against the instrument's map panel, as the names of presets and octave labels can differ. Left-click a number to raise it or right-click to lower it. Hold Shift for octaves. Click a preset to reset the numbers. Use unique numbers for enabled drums. Editing the map applies to this preview and future analyses in the same app session. The generated notes retain their pitches when you save the project.

| Kit mapping | Kick | Snare | Closed hat | Open hat | Rack tom | Floor tom | Crash | Ride |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| [M&M Halpern](https://drumverter.com/engines/ggd-modernmassive/) | 24 | 26 | 47 | 53 | 33 | 37 | 62 | 72 |
| [M&M GGD](https://drumverter.com/engines/ggd-modernmassive-ggd/) | 36 | 37 | 49 | 52 | 42 | 43 | 58 | 73 |
| [M&M GM](https://drumverter.com/engines/ggd-modernmassive-gm/) | 36 | 38 | 54 | 46 | 50 | 43 | 49 | 51 |
| [M&M 2](https://drumverter.com/engines/ggd-modernmassive2/) | 36 | 38 | 51 | 53 | 42 | 45 | 58 | 68 |
| General MIDI | 36 | 38 | 42 | 46 | 48 | 41 | 49 | 51 |

[GGD's guide to selecting preset MIDI maps in M&M 2](https://support.ggd.co/hc/en-us/articles/31476793134743-Use-preset-MIDI-map-configurations) explains factory and legacy choices. The portable includes the note assignments only. The commercial instruments and samples are separate.

## Source and limits

- **Full mix** renders the complete arrangement from zero through the last clip, with inserts, sends, master processing and mutes. Solo buttons, click, live inputs, Session overrides, loop selection and post-song effect tails are excluded. The renderer uses a private graph. Third-party plug-ins need to support offline processing.
- **Audio clip** uses the selected dry audio with its trim, fades and channel choice. Add here follows the source position. New project starts at zero. A standalone MIDI file always starts at the beginning of the analyzed audio.
- **WAV file** supports mono or stereo 16/24/32-bit PCM or 32-bit float at 8–192 kHz. The reader accepts up to 500 MB of audio data. Sources must fit both 125 million frames and 500 MB of 24-bit project media, about 29 minutes at 48 kHz stereo. Analysis holds multiple copies in memory.
- The detector uses transient energy, decay and spectral peaks. It estimates eight drum sounds, a single low line and a single higher line. Dense chords, overlapping instruments, distortion, ghost notes, toms and cymbals may require correction. Double-click a MIDI clip to edit pitches and velocities. Timing stays unquantized until you choose to quantize.
