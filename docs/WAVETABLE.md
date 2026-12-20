# ARC wavetable editor

Click ARC on a MIDI track. Select **WT** on OSC 1, 2 or 3 to enable wavetable mode for that oscillator. The header **Wavetable** button opens the last selected oscillator. This changes its waveform if it was using an analog shape. Use Undo to restore the old sound. The dedicated sub stays independent.

## New in 0.33

- [Slice](WT_SAMPLE.md) selects part of a recording and lets you hear the source or the extracted cycles before applying.
- [Layers](WT_MODIFIERS.md) stores up to six processors in order. Each can affect a different range. Try **+ Noise / Drive / Vowel**.
- [ADSR](ENVELOPE_FIT.md) measures a note in one of five bands. Use the Vowel band for a narrow view around 700 Hz.
- Open the **Waves** preset bank for eight starting points. **Wake Snarl** uses a grainy wavetable plus white noise, driven Room reflections and a Vowel filter in series. Start near F1 and compare it with **Room Bark**.

## Hear a moving bass

1. Start with a fresh ARC. Click **WT → Hollow BP** in the top right. This loads the whole Hollow Wobble patch, including two tables, through-zero FM and a band-pass filter. Save a patch you want to keep first.
2. Hold a low note on the piano or a MIDI controller. Click **3D** and drag up through the stack. Turn **Position** to set the starting frame, **Env** to move it during each note and **LFO** to repeat the movement. Negative amounts reverse the direction.
3. Click **Synth**. Sweep the cutoff of Filter 1 to hear the difference between the filter moving and the table moving. **Filter + env** gives you larger curves. For a slower pulse, reduce the LFO rate. The table and cutoff can follow the same LFO.
4. Choose **Bend +**, **Bend -**, **Asymmetry**, **Sync** or **Fold** under Position. Turn **Warp** to set its strength. The plots show the raw table, before warp, FM, filtering and effects.
5. Set up a device automation lane for the oscillator's position or warp amount to draw a precise rhythm. All three oscillators expose table, position, table envelope, table LFO, warp and amount.

## Read the display

**Ghost** is on by default. Blue and violet waves show 24 evenly spaced snapshots from the table. The mint line shows your selected cycle. Hold a note to see the moving read position in gold. A polyphonic chord shows one voice. The right-hand preview is available in taller windows.

- **3D** expands the stack. Select **Harmonics** to bring back the spectrum, or **Expand** to hide it. **Shade** cycles through Soft, Medium and Strong. These affect the flat view too.
- **Wave** or any drawing tool returns to one cycle. Toggle **Ghost** for a clean grid. The wheel zooms around the pointer. Shift-wheel pans through a zoomed cycle.
- The strip below the graphs has 256 positions. Dots mark stored keys. Drag to scan, or turn the wheel for one frame at a time. Shift-wheel moves by eight. Shift-click sets the end of a range.
- Display choices are local to the editor. Undo and Redo keep the display settings when stepping through frame edits.

## Build a table

Click the table name to browse fifteen factory tables. Editing creates a **Custom** table on that oscillator. Each of the three oscillators has one custom slot. Loading another custom table into that slot replaces its contents. Use **Save patch** before trying alternatives.

| Task | Gesture |
| --- | --- |
| Draw | Choose Pen, Line, Brush, Curve or Step. Right-drag to erase. X and Y set the snap grid. Release to hear the edited cycle. |
| Shape harmonics | Drag the upper bars to change strength and the lower bars to change phase. Right-drag resets bins. Wheel to zoom from 16 to 1,024 harmonics and Shift-wheel to scroll. |
| Store an in-between cycle | Choose **+ Key**. Editing an interpolated frame also creates a key. Use the two arrows beside **+ Key** to jump between stored keys. |
| Move a key | Start on the key, Shift-click an empty destination on the strip, then choose **Move**. |
| Copy across oscillators | Select **Copy**, switch oscillator, choose a destination and press **Paste**. **Dup** uses the next free slot. |
| Interpolate | Cycle between Hold, Crossfade, Spectral and Phase lock. **Bake** turns the interpolated range into stored frames. With Frame selected, Bake fills the whole table. |
| Process | Set Frame, Range or All keys. Click the processor name under the five basic waves. Set Amount and press Apply. **Ramp** varies the amount from Start to End and creates intermediate keys where needed. |
| Reverse | **Reverse** flips the table order. The **Reverse cycle** processor flips time inside each selected wave. |

Processors include normalization, DC removal, phase alignment, seam repair, smoothing, inversion, cycle reversal, folding, low and high pass, odd and even harmonics, bit reduction, rotation, drive, mirroring and sync. Operations write new frame samples. Use Undo to reverse an operation.

## Generate from a formula

Click the formula field, type or paste an expression, then press Enter. Escape cancels entry. For example, try `sin(tau*x+5*t*sin(tau*x*3))`. The third harmonic modulates the phase more strongly as you scan forward.

- `x` is the position within one cycle, from 0 up to 1. `t` is the position in the whole table, from 0 to 1.
- Constants include `pi` and `tau`. Functions include `sin`, `cos`, `tanh`, `saw`, `tri`, `pulse`, `fold`, `mix`, `min`, `max`, `clamp` and `pow`. Use explicit multiplication.
- Generate replaces up to 17 evenly spaced keys across the selection, removing old keys within it. In Frame mode this affects the whole table. The expression limit is 512 characters and 128 operations.

## Import, export and save

Set the import mode beside the table name before clicking **Import** or dropping a WAV on the editor. Mono and stereo PCM or floating-point WAV files up to 64 MiB and 4,194,304 samples per channel are accepted. Stereo is averaged to mono.

| Mode | Use |
| --- | --- |
| Table | Load 1 to 256 cycles of exactly 2,048 samples each. Try the included Vowel Run.wav. |
| Auto pitch | Extract cycles from a clean monophonic recording. Chords, percussion and full mixes can confuse pitch tracking. |
| Cycle | Choose a period in samples. Complete cycles are sampled across the file. |
| Single | Fit the entire recording into one cycle at the selected position. |

**Export** renders all 256 positions as 2,048-sample cycles. **1 cycle** writes just the selected frame. Both produce 24-bit mono WAV files at 48 kHz. The WAV contains rendered samples. Projects, ARC patches and native device presets retain custom key positions and interpolation. Use ARC 0.33 or later for patches with layers, new tables or Room and Vowel filters.

ARC does not read Serum or Phase Plant preset files. The formula syntax and processors are native to ARC. The imported sample and slice selection remain in the open editor. Save the resulting cycles and layer settings in the patch.
