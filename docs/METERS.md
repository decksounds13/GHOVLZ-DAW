# GHOVLZ 0.23 · Top meter strip

Press **Ctrl+Shift+F8** or click **Meters** next to MIDI Learn. The strip lives above the tabs. Switch between Arrange, Mixer, Devices, Session, Perform, the Piano roll and Assistant without interrupting it.

## Quick setup for a guitar or mix

1. Start playback. Leave **Master** selected to inspect the sum of the mix, including the master effects and fader. The click and Assistant preview are added downstream and are excluded.
2. Click **Master** to follow the selected channel. Select the guitar channel. The left IN meter shows the audio entering its rack, including monitored guitar input when monitoring is active. The right OUT meter shows the signal after inserts, fader, pan and mute. Compare the two to check the effect chain's gain.
3. Click **Post** to inspect the pre-effects signal with the four central panels. Click **Pre FX** to return to the post-fader signal. Switching channels or taps starts fresh readings. For a MIDI track the input tap follows its first stock instrument or first VST insert, whichever comes first. Position the sound source before other plug-ins for this comparison.
4. Use **Hold** to pause the display without affecting playback. **Live** resumes measurement. **Reset** clears history and peak holds. Double-click Reset to restore the default module order. If the display falls behind, a **Gap** warning means samples were missed by the meters. Click it to restart measurement. Check **Ctrl+Shift+F10** separately for audio deadline overruns.
5. Click a panel to enlarge it. Click again to restore the row. Drag one panel onto another to exchange positions. Drag the bottom grip to change height or double-click it to restore the default. Use **Wave** to switch the heat map to a stereo oscilloscope and **Heat** to switch back.

## Settings and windows

Open **Settings → Metering** or right-click a graph on the strip. Click a setting to cycle forward and right-click it to go back. Both the strip and any floating windows share the same source, tap, analyzer and history.

* Choose **Mix** for six displays, **Compact** for five, **Detail** for seven or **ROG** for nine. A factory layout replaces the current strip arrangement, height and palette. Add or remove individual displays with the On and Off buttons. At least one pane stays in the strip.
* Drag a vertical divider left or right. Only the adjacent pair changes. Double-click a divider to equalize that pair.
* Click **Float** next to a display or hover its title and click the overlapping windows. Drag the title bar to another monitor or resize the window normally. **Dock** closes the extra view. The strip remains live.
* Double-click the graph or click **Full** to enter fullscreen. **F11** toggles the active floating view or a pane under the pointer in the DAW. **Esc** returns to the previous view. If you started from a floating window, pressing Esc a second time closes it.
* Choose **ROG tiled → Float** for the nine-panel view. Drag any internal divider or double-click it to restore its original position. Right-click a tile to open or close that individual window. Double-click a tile for fullscreen. The top **Full** button maximizes the entire tiled display.
* **Ctrl+Shift+F8** closes open meter windows when hiding the strip. Open meters before starting playback for a complete reading. Use **Restore defaults** on the Metering page for the original strip, tile proportions, source and settings.

## 3D spectrogram

1. Choose **Settings → Metering → 3D spectrogram → Float**. Use **Full** to fill a monitor or turn the pane **On** to put it in the strip. The ROG strip and tiled layouts include it automatically.
2. Drag the graph to orbit. Shift-drag to pan and use the wheel to zoom. Drag the title to exchange strip positions. Right-click the 3D graph in the strip or its standalone window to reset the camera. **Home** resets it in either floating view. In ROG tiled, right-clicking any tile opens its individual window.
3. Click **3D controls** on the Metering page. Choose Surface, Contours or Wire. Adjust the depth of the time axis, peak height, lighting, frequency direction, sides, smoothing, history rows and brightness. The Colors and Heat map options on the main page set the palette and time per row. At the default 40 updates per second, 128 rows show 3.2 seconds.
4. **Hold** stops new measurements while the camera remains interactive. All views share a single camera. The default Mix strip needs no 3D renderer until you show the pane.

### Inspect a peak

Float the 3D spectrogram and point at its upper surface. A gold marker selects a band and a time slice. The card shows the dominant FFT frequency and dBFS in the band, the age relative to the newest analysis frame and the strongest frequency across that slice. In larger panes the mini spectrum highlights the inspected band. **Hold** freezes the time reference while you orbit and examine other points. Click **Live** to resume.

The readout comes from the FFT before display smoothing. Frequency precision depends on FFT size and sample rate. The card stays hidden over unfilled history, the vertical side walls and very small panels. A silent bin reads **Below floor**.

## Reading the displays

| Panel | What it shows |
| --- | --- |
| IN and OUT | Stereo sample peaks, RMS body, held peak in dBFS and a red overload indicator. The scale runs from -60 to 0 dBFS. |
| Spectrogram | A rolling 7.5 seconds of stereo energy. Newest time is at right. Bass is at the bottom, treble at the top. The Inferno ramp runs from near black through violet to bright yellow. |
| Spectrum | A 4096-point Hann-windowed transform with stereo power combined across both channels. The thin line holds peaks briefly. Hover for frequency and level in the nearest display band. The low bins have limited resolution. |
| Phase | The goniometer shows centered audio vertically and opposite-polarity material horizontally. A negative correlation value warrants a mono check. |
| Loudness | M is a 400 ms window, S is 3 seconds and I uses overlapping 400 ms blocks with absolute and relative gates. The small tick is a -14 LUFS reference. Reset before a complete pass. Held intervals and missed display samples are excluded. |
| Waveform | A 15 ms stereo trace with a rising zero-crossing trigger. The left channel is above the right channel. |
| Stereogram | Relative channel magnitude by frequency. Treble is at the top. A centered trace indicates similar levels and can still hide a phase problem. |
| History | Integrated LUFS in violet, smoothed 3-second RMS in mint and the highest peak in each 100 ms column in amber. Choose 10, 20 or 30 seconds. |
| 3D spectrogram | Time runs along X, level along Y and logarithmic frequency along Z. At the initial camera angle low frequencies are closest, with new data at the right. |
| Harmonics | H2 to H8 estimates harmonic levels relative to a detected fundamental. Use an isolated tone. Residual shows non-peak energy in six bands, which includes normal musical content. |

The defaults above can be changed on the Metering page. Select a 2048, 4096 or 8192-point FFT, floor, fill and peak trace. Set the RMS and hold windows, decay speed, LUFS marker, spectrogram time, waveform length, history duration and palette. Changing FFT size, floor or heat map timing clears the frequency displays without clearing integrated loudness.

Use the readings as production guides. The loudness calculation uses the suite's K-weighting approximation and a bounded gate histogram. It has not been certified for delivery compliance. The default sample peak mode can miss intersample peaks. True peak uses the ROG histogram’s four-point Hermite interpolation at quarter-sample intervals. Treat this as an estimate.

## UI audit and implementation

| Issue found | Change in this build |
| --- | --- |
| Global audio feedback disappeared behind a device editor or required opening Analyzer. | The signal display stays above the main workspace. It needs no insert, routing change or saved project edit. |
| A synth's raw input was silent. | The MIDI source tap follows the sound generator so IN can be compared with the processed output. |
| A fixed strip cost too much vertical space on smaller layouts. | Fresh layouts at 710 logical pixels or taller show the 90-pixel strip. Short layouts start collapsed. The saved height is capped to fit and restored when space returns. Toggling it on a small display can reduce the fitted UI scale. |
| Moving meter panels could create a project undo entry. | The meter gestures now finish separately. Only local layout preferences change. |
| The static artwork cache could hold the first heat-map frame. | Direct2D keeps one mutable bitmap and uploads its current pixels. Window size and device resets release the bitmap. |
| An unresponsive display could stall a mixer or silently omit readings. | A bounded single-producer queue separates display analysis from the audio callback. The producer skips samples if the queue is full. A visible warning flags missing measurements. |

Local layout version 8 stores recording count-in, visibility, source mode, input/output tap, height, order, strip widths, tiled proportions, analyzer options and camera. Versions 1 through 7 remain readable. The unmodified 122-pixel Mix height in version 6 migrates to 90. Other saved heights are preserved. Hold, focused panels and signal history are transient.

## Source and checks

The adaptation follows the [GHOVLZ-EQ Analyzer Suite snapshot](https://github.com/decksounds13/GHOVLZ-EQ/tree/bde1c9820cccf521437ad320fd4ae4358b835dc9/Source) from August 12, 2026. The integration uses the suite's ScopeModules IDs and default order, spectrogram palette, mid/side goniometer, loudness windows and filter parameters. The DAW's existing FFT and biquad helpers perform the native processing. The DAW combines left and right energies for loudness and adds rolling windows and a bounded two-stage gate. The separate plug-in, desktop overlay and JUCE runtime are unnecessary.

The private ROG handoff adds the August 13 ParametricEqProject working copy (base b9b2aca), including newer local edits. The port follows MainComponent’s adjacent-fraction constraint and fullscreen restoration, ScopeViewport’s split geometry, the supplied strip and tiled presets, and selected saved color ramps. StereogramComponent, HistogramComponent and ThdMeterComponent inform the balance, peak and harmonic displays. The live windows use the DAW's own SDL and Direct2D surfaces.

The 3D spectrogram follows Spectrogram3DComponent’s camera basis, 35-degree elevation, -40-degree yaw and time-frequency geometry. On Windows it uses Direct3D 11 shaders, a depth buffer and a shared texture for Direct2D compositing. The software canvas projects the same history as a wire mesh. The original particle effects, cinematic post-processing, custom ramp and theme editors, arbitrary split-tree authoring, named layout library, AnalyzerLink and plug-in XML import remain outside this native implementation. The Studio and ROG palettes are built in. Active windows and fullscreen state are temporary.

### Zenbook playback measurements in 0.23

At 48 kHz with 64-frame buffers, all 6,480 measured audio blocks across the three meters-on tests finished within the 1.333 ms processing budget. Each view ran for 180 measured display frames with the same offline showcase. The three-window case includes the ROG strip, ROG tiled and Spectrum. These runs measure the playback engine and hidden display surfaces. They exclude physical interface latency, live recording and third-party plug-ins.

| View | Median audio off | Median audio on | Audio p95 on | Maximum audio on | Median display on | Display p95 on |
| --- | --- | --- | --- | --- | --- | --- |
| Mix | 0.0603 ms | 0.0613 ms | 0.1134 ms | 0.9565 ms | 7.53 ms | 7.72 ms |
| ROG | 0.0719 ms | 0.0730 ms | 0.1338 ms | 0.6499 ms | 7.84 ms | 10.62 ms |
| ROG and two windows | 0.0696 ms | 0.0696 ms | 0.1246 ms | 0.3460 ms | 10.39 ms | 13.65 ms |

### Zenbook playback measurements in 0.22.1

The hidden Direct2D window ran the same showcase passage at 48 kHz on a 2880 × 1800 display with a 1440 × 900 logical layout. Alternating runs discarded 22 warm-up frames and measured 180 display frames per condition. Each frame advanced 768 samples in blocks of the indicated size.

| Buffer and view | Available time | Median audio, off | Median audio, on | Audio p95, on | Median display, on | Display p95, on |
| --- | --- | --- | --- | --- | --- | --- |
| 64 Mix | 1.333 ms | 0.0532 ms | 0.0547 ms | 0.1098 ms | 7.63 ms | 7.82 ms |
| 128 Mix | 2.667 ms | 0.1237 ms | 0.1174 ms | 0.2152 ms | 7.58 ms | 7.98 ms |
| 256 Mix | 5.333 ms | 0.2201 ms | 0.2259 ms | 0.3465 ms | 7.62 ms | 7.84 ms |
| 64 ROG | 1.333 ms | 0.0488 ms | 0.0489 ms | 0.0916 ms | 7.68 ms | 7.86 ms |
| 64 ROG and two windows | 1.333 ms | 0.0587 ms | 0.0631 ms | 0.1222 ms | 9.25 ms | 12.16 ms |

ROG ran all nine strip panes including the live 3D mesh with an 8192-point FFT and four-point intersample estimation. The two extra windows showed ROG tiled and Spectrum. All 8100 timed audio blocks with meters enabled finished within the buffer duration. In the three-window case the slowest of 2160 measured blocks took 0.392 ms. The median display time grew by about 1.58 ms compared with ROG alone.

Display times include analysis, drawing and presentation. Scheduling and visible track count vary between runs. Small differences in either direction can be normal variation. These short offline timings exclude driver latency, guitar hardware and third-party instruments. They do not predict the lowest reliable ASIO buffer or sustained frame rate on a second monitor.

To repeat the diagnostic, set GHOVLZ_METER_BENCH to 64, 128 or 256, set GHOVLZ_UI_CAPTURES to an output directory to size the test window to the display and launch the executable with --window-smoke. Set GHOVLZ_ROG_BENCH to 1 for the nine-pane test and add GHOVLZ_MULTI_BENCH set to 1 for both extra windows. Clear these environment variables afterward.
