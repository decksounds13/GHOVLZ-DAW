# ARC • Module layout review

ARC is a native insert. Use the plus button on a mixer strip or in a rack to add one on a MIDI track. Click its name to open the resizable editor. The main window stays on your current view. Select another insert to reuse the window. Closing the window leaves the device running.

The test for the editor was whether a player could hold a note, balance two oscillators, change the filter, shorten the decay and check headroom without switching sections. The original six equal panels split those tasks across two pages. Synth keeps them together.

## How to work across the instrument

| Area | Controls and decisions |
| --- | --- |
| Top strip | Step through patches, click the name to browse 90 sounds across eleven banks, load or save a patch, check stereo output, bypass and adjust gain. These controls stay put. |
| Left | Three oscillators share Wave, Tune, Fine, Width, Pan and Level positions. Sub has its own wave and octave. The four Level knobs line up. Width shapes the pulse wave and changes to Position for wavetables. |
| Center | Filters 1 and 2 share Cutoff, Resonance, Envelope, Key tracking and Drive positions. Choose serial or parallel in the first header. Click either plot for larger curves. FM below shows the three routes. Oscillators feed the FM paths before their level controls, so a silent oscillator can still modulate another. |
| Right | Amp and modulation envelopes share the same four control positions. The modulation envelope affects both filters and FM. Drag the white nodes horizontally to set stage times. Drag the decay node vertically for sustain. Colored midpoints bend each stage and double-click resets its shape. All six bends are automatable. LFO rate and four destination amounts sit together. |
| Bottom | Audition, octave, mono/poly, stack, detune, spread, glide and velocity are available on every page. |
| FX chain | One column per stage in signal order. Reorder with the arrows. Each column keeps its plot, meters, controls and bypass switch together. |
| [Wavetable](WAVETABLE.md) | Choose **WT** on OSC 1, 2 or 3. **3D** fills the display with a shaded stack. **Harmonics** restores the spectrum below it. Select a pen tool to draw. |
| DAW rack | A short row of sound controls replaces paging through 128 parameters. Open the instrument by its name. Larger changes belong in the editor. |

In **Synth**, the lower centre panel switches between **FM** and **Pitch**. Pitch shows the starting offset in semitones and how it returns to the played note. Drag the circle horizontally to change the time and the square vertically to change the bend. A positive starting pitch falls. A negative starting pitch rises. Mono adds a **Legato / Retrigger** switch here. Legato keeps the phases and envelopes going across overlapping notes, including a return to a key still held down. Glide sets the time to reach the next pitch.

The 808 bank defaults to C1 on the audition keyboard. The octave buttons override automatic switching. The project and MIDI input remain at concert pitch.

Select **Filter + env → Filter 1 → Pressure** to set how far pressure moves the cutoff in octaves. On the **FX chain** page, the Chorus style selector switches between Standard and Ensemble. The Ensemble graph shows the two delay taps moving in opposite directions.

The [ARC bank guide](PRESETS.md#arc-vintage-banks) lists starter patches. The editor stays in the bank when you load a sound so you can audition another immediately. Click **Synth** to edit it.

## Sound design from a recording

Use **Fit WAV** on either envelope to measure a sound without changing the oscillators. On the Wavetable page, open **Slice** to choose an interval. **Fit ADSR** carries that selection into the analyzer. **Layers** opens six processor slots on the current oscillator.

**Room** combines two short, damped feedback delays. Cutoff tunes their spacing and resonance lengthens the ring. The delay limit sets a lower tuning bound of about 189 Hz at 48 kHz. **Vowel** combines three band-pass peaks at approximately 1, 1.24 and 3.48 times the cutoff. Resonance controls the peak widths. Use serial routing with **Room → Vowel** and drive both filters to shape broadband noise. The graphs show the small-signal responses at 48 kHz, before input drive.

## Comparison and tradeoffs

- [u-he Hive 2](https://u-he.com/downloads/manuals/plugins/hive/Hive-user-guide.pdf) separates global control, synthesis, modulation and effects. ARC keeps the global controls and keyboard fixed while changing the workspace between them.
- [Arturia Pigments](https://www.arturia.com/products/software-instruments/pigments/overview) uses color coding and a simplified Play view. ARC repeats oscillator colors in its FM diagram. The rack offers quick edits while the instrument exposes the entire voice.
- [Vital](https://vital.audio/) pairs visual feedback with drag-and-drop modulation. ARC has fixed destinations. Dedicated amount knobs show the active assignments together. Free routing and modulation drag-and-drop remain gaps.

At 960 × 620 the main plots are small. Click a filter or envelope graph to expand both filters and both envelopes. Click again to return. The on-screen keyboard grows from three to five octaves as the window widens. CTRL+Z undoes changes, including preset selection.

## Reading gain and graphs

Drag In trim and Out trim in Devices. IN is measured after input trim. OUT includes output trim. Bypass passes the signal without either trim. The vertical meter on the left shows stereo input and the one on the right shows stereo output. Hover either meter to see both peaks and their difference. Click either meter to reset the held sample peaks. A red reading flags 0 dBFS or higher. OUT − IN compares the two peak holds, which can occur at different times. Reset after adjusting gain and replay the same passage. This comparison does not measure perceived loudness or intersample peaks.

Drive now has three internal distortion stages. Open its route selector and choose a multi-stage mode, then choose tab 1, 2 or 3. See [the distortion guide](PRESETS.md). ARC still has four built-in effect slots. For more effects, add devices after ARC in the channel rack. Use the arrows by Add device or Shift+scroll over the rack.

ARC shows input and output meters around its master controls and on each of its four effects. The synth gain sets the level feeding those effects. They process ARC's voices. Their output is added to the incoming channel signal. The rack output trim adjusts the combined level. A MIDI instrument with no incoming audio normally shows a silent input.

With the editor focused, Ctrl+S and Ctrl+O save and load patches. With the DAW focused they operate on projects. Escape closes the editor. On a MIDI track with ARC, use the Piano roll to add a note clip. The editor keyboard works without arming. Arming an audio track also enables input monitoring.

The effect plots illustrate settings. Drive shows the static transfer curve against a dashed unity line. Tone filtering and time-varying modulation can change the audio beyond that plot. The analyzer and meters use audio samples.
