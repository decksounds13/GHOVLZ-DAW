# Devices in 0.48

Select a channel name to see its chain. Adjust another channel without switching editors by dragging its level or pan, or clicking M or S. The main Mixer and Devices share the same routing, meters, automation and channel state. Master stays in the last strip. The channel arrows scroll tracks. The lower arrows scroll the chain.

- **Hide mix** gives the rack more room. **Show mix** brings the strips back. Short windows start folded and use horizontal gain sliders when opened. The choice lasts for this session. At minimum heights, make the window taller or reduce UI scale if the toggle is hidden.
- Drag a vertical fader from anywhere on its rail. A single click leaves gain unchanged. Hold Shift while dragging for fine gain. Double-click gain for unity or pan for center. Click the stereo meter to clear its peak.
- Returns have gain and mute. Master also has balance. Solo is available on audio, MIDI and group tracks. Open Mixer for sends, arming and routing.
- **Wide** expands an effect. At the end of a chain, the preceding devices fill available space on the left. **Fit** returns to equal widths. Drag device titles or use the gaps to insert devices.
- Analog aligns the band controls with their transfer curves. On large displays each band has a Drive control, paired Spread and Lean, and paired Motion and Rate. The crossover row separates these from global controls. Smaller windows use the same parameters in draggable strips. EQ Eight, Glue, Tape and Saturator scale their graphs and controls with available space.

The Windows portable includes an offline Analog comparison. Choose a resolution and switch between builds to compare the same five-device chain.

# Compact device displays in 0.47

Open the device rack with Ctrl+Alt+4. The compact display sits above the existing controls between the input and output meters. Taller racks show scales on the graph. The shortest racks reserve space for the controls first. Open a device for the complete parameter set. The selected device has a gold title and underline. A dim readout indicates bypass.

| Device | What to read |
| --- | --- |
| EQ Eight and Filter | Log-frequency response. EQ retains draggable numbered bands. Filter shows the small-signal response at the current drive and mix. |
| Glue | Input dB horizontally and output dB vertically. The dashed diagonal is unity. The gold vertical marks threshold and the shaded band shows the knee width. The curve includes ratio, knee, parallel mix and makeup. The white point projects the measured input peak onto that static curve. Attack and release affect the actual output meter. |
| Gate and limiter | Threshold or ceiling transfer and input peak. Timing is separate from the static curve. |
| Multiband Dynamics | Crossover responses and band gain activity at larger sizes. |
| Saturator, Clipper and Crusher | Single-stage transfer or individual enabled shapers, wet clipping curve or sample-and-hold steps. Multistage, stereo and split routing have no single equivalent transfer curve. |
| Tape and Analog | Tape playback filters and head bump. Analog overlays the channel transfer functions in each active band. |
| De-esser and transient processor | Band response and detector reduction, or history of gain applied. |
| Delay and reverb | Relative echo levels and modelled low/high comb decay. |
| Chorus, flanger, phaser and autopan | Modulation curves and available phase telemetry. |
| Utility and Imager | Mid and side gain, measured levels, or stereo and correlation readouts. |
| Analyzer and tuner | Measured spectrum or pitch. The tuner retains its dedicated dial. |
| ARC, Wavetable, Sampler and Drum Rack | ADSR timing outline, oscillator waveform, attack/release outline or the kick model. Envelope sketches omit curvature and are independent of how long a note is actually held. |
| Drum Machine, Instrument Rack and Effect Rack | Interactive pads or macro levels. Compact racks retain their layer editor and save controls. |
| Arpeggiator, chord and velocity | C major example across the octave range, intervals for the selected mode, or velocity remapping. |
| External plug-ins and unknown processors | Input and output stereo peaks from the host. A missing processor has no signal to measure. Open the vendor window for proprietary response information. |

### Visual and performance checks

The display rim uses short cached Direct2D arcs and fading edges. The stronger highlight is at the upper left and the weaker reflection at the lower right. No reflection covers the plotted signal or arrangement. The display code runs in the interface and reads existing parameter targets, meter taps and processor snapshots. It adds no audio callback or audio buffers.

The Windows hidden-window audit renders 33 native types at 1680×980 and 1000×680, including disabled and focused controls. It changes Glue threshold through SDL input after processing a synthetic signal and checks the parameter hit areas. The other captures cover Arrange, Mixer, Session, Devices and Piano Roll. The 72-frame draw-and-present sample with the top strip visible measured 8.33 ms median before and after on the test machine. Presentation timing includes the display refresh wait. This is a static rack check. It does not predict project CPU load, interface latency or vendor plug-in performance.

---

# GHOVLZ 0.20 • Native effects and rack audit

This pass covers the 22 built-in audio effects and three MIDI processors. The five playable devices and third-party editors have separate interfaces. The audit checked layout, parameter access, signal feedback, timing and preset discovery.

## A quick listening pass

1. Select a channel in Arrange. Use **Ctrl+Alt+4** for its rack below the timeline or **5** for the full chain. In Mixer the same shortcut shows or hides the rack below the strips.
2. Open **FX chains** and choose **Append**. Try **Drum Edge** for drums, **Vocal Control** for vocals, **Moving Keys** on a keyboard or **Four Band Colour** on a bus. Place **Guitar Colour** after an amp and cabinet. Check the destination before using Replace, which removes native effects and their automation.
3. Compare the left input and right output meters. Match loudness with the trims and click the power dot to compare bypass. Red peak indicators identify the stage that ran out of headroom. Audio meters read signal levels. A gain reduction value in a plot shows how much a processor attenuates the signal.
4. Scroll along the chain or click a position in its overview. **Open** expands an insert from the dock. **Wide** isolates it visually and **Fit** restores the chain. Other stages keep processing. Hold Shift while dragging for precision. Orange arcs brighten with control position. Mint marks automation.
5. Drag a device title to move it. Ctrl-drag copies it. The preset menu on each device can save a custom patch. **FX chains → Save chain** captures all native audio effects on the channel. See [presets and compatibility](PRESETS.md).

## What the graphs tell you

| Processor | What to look for |
| --- | --- |
| EQ Eight | Numbered nodes and a response curve. Drag an enabled node horizontally for frequency, vertically for gain or Q on cuts, notches and band-pass filters. Choose 1–8 or More for phase, side controls and LFO. Band 3 has a sweep marker when modulation is enabled. |
| Filter | Drag the cutoff point to set frequency and resonance. The curve estimates the linear filter response at the project sample rate. Drive can also generate harmonics. |
| Glue | Threshold, ratio and knee shape with live gain reduction. Match makeup against bypass. |
| Gate | Check where the transfer curve drops below threshold. The live reduction readout shows whether quiet tails are being cut. |
| Limiter | Ceiling and gain reduction. Watch for sustained limiting and reduce upstream level. |
| MB Dynamics | Band response and individual cut and boost activity. Main, Curve, Split, Low, Mid and High tabs expose every parameter. Four to six bands share middle controls. |
| De-esser • new | Tune the detector using Listen, switch Listen off and compare the range curve to the live reduction. Try Vocal S or Pick Noise. |
| Transient Shaper • new | Attack and body gain history reveal when the initial transient gives way to sustain. Use detector HP to reduce triggering by bass. |
| Analog | Each band has stereo wet curves and a magnified difference trace. Control Spread and Lean separately from Motion and Rate. Switch to Classic 3 for the previous sound. |
| Tape | Tone response and a static wet transfer shape. Listen for memory, wow, flutter, wear and noise during playback. |
| Saturator | Check the wet transfer against the dry reference. Switch between Main and stages 1–3 for routing and individual controls. |
| Clipper • new | Four-times oversampled transfer, input marker and cut readout. The wet ceiling limits sample peaks. Dry blend and following gain stages can exceed it. |
| Bitcrusher • new | The stepped reference waveform illustrates bit depth and sample hold before filtering. The displayed effective rate follows the sample rate. |
| Delay | Tap spacing and feedback decay. Free uses milliseconds. Sync maps Time to straight, dotted and triplet divisions. Existing synced sessions now follow tempo. |
| Reverb | Predicted low and high comb decay shows the effect of damping and size. It is an estimate of one reflection network. |
| Chorus | Sweep range and live modulation position in milliseconds. |
| Flanger | Short delay sweep and live position. Check feedback by ear as the delay approaches its minimum. |
| Phaser | Stage sweep in Hz with a moving marker. |
| Auto Pan • new | Compare left and right amplitude curves, phase and depth. Rate runs freely in Hz. Match the two phases for tremolo. |
| Utility | Compare mid and side RMS levels and check correlation before summing to mono. |
| Stereo Imager • new | Vectorscope, mid and side meters and correlation. Use Listen to check sides and a mono crossover for bass. |
| Analyzer | Enlarged live FFT and correlation. Its gain changes the signal passing through the device. |
| Velocity | Preview the mapping from incoming to outgoing MIDI velocity. |
| Chord | The interval diagram shows the three pitches relative to the root. |
| Arpeggiator | C major example, octave count and milliseconds per step. Actual notes come from held input. Timing follows project BPM and note gates cross audio buffers. |

## Findings and limits

The chain picker previously stopped at ten entries. All sixteen factory chains now have visible routes. Compact cards use numeric controls where dials would overlap. Expanding an effect no longer hides newly appended chains. EQ modulation now advances in elapsed sample time. Delay Sync previously had no audible effect.

Gain staging uses sample peaks. Use a dedicated true-peak and loudness meter for delivery checks. Response plots are parameter or model views except where live readings are indicated. The rack does not measure a room impulse response. Host automation can override manual values. No external plug-in interface was redesigned.

Follow-up listening priorities include matching bypass loudness across presets, checking dense guitars for aliasing, testing mono compatibility on speakers and verifying latency with a physical interface.
