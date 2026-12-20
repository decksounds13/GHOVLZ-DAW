# GHOVLZ 0.30 | Device presets

## Preview before inserting

Open **Library → Presets** or **Add Device → Presets**. Try `#808`, `rave`, `#vintage` or `OTT+`. With **Auto** on, click a name or press **↑** or **↓** to hear it. Click a row's play button or press **Ctrl+Enter** to start or stop a preview. **Esc** stops the sound without stopping the song.

- Drag the sound onto a channel, double-click its name or press **Enter** to insert it. A preview leaves the selected channel and undo history untouched.
- Turn **Auto** off for single-click insertion. The play buttons and **Ctrl+Enter** still work.
- Drag the **Preview** volume beside **Auto**. Double-click the level to reset it to 75%. The DAW remembers this level and the Auto switch in your layout.
- Instruments play short phrases suited to the sound, including legato 808 slides, sustained pad chords and kit grooves. MIDI effects drive a stock synth. Audio effects play two beats marked **DRY**, then repeat the same groove through the preset at **FX**. The line on the waveform marks the changeover.
- Previews use the project tempo within 72–200 BPM and begin immediately after rendering. They play independently of the transport, skip the project mixer and stay out of exports. Recording disables previews. If you hear nothing, check the preview volume and **Settings → Audio**.

### Choose a source

| Presets tab | What you can hear |
| --- | --- |
| Stock | 191 native instrument, audio and MIDI effect presets |
| User | Saved ARC patches, native device presets and GHOVLZ snapshots of scanned VSTs |
| Chains | 16 factory chains plus saved native effect chains |
| VST | Programs exposed by a scanned VST2 or VST3 plug-in, its default state and compatible preset files |

**User.** Choose **Save preset** in a native device menu, save an ARC patch, or press **5** for Devices and click **Save preset** on a VST module. Choose a filename. The DAW remembers the saved file in the User tab. You can also drop an existing `.arc.json` or `.ghpreset.json` file onto the Library. A plug-in snapshot contains its saved state and exposed parameter values. You still need the original plug-in installed and enabled at the scanned path.

**Chains.** Click **Drum Bus** or **Dub Send**. The dry groove repeats through every active stage in order, with trims and bypass settings applied. The status area lists the stages. Drag a chain onto a channel or rack gap to insert all stages together, keeping the channel's existing devices. **Ctrl+Z** removes the entire insertion. The existing `.ghchain.json` format stores native audio effects only. To replace native effects, use the rack's **FX chains** menu.

**VST.** Use the VST tab *inside Presets* and choose a scanned plug-in. The VST tab beside Native lists the plug-in devices themselves. Use **< VST** to go back. If the plug-in has a private browser, load the sound in its editor and save a User preset. To add `.vstpreset` or `.fxp` files, first choose the corresponding plug-in and then drop the files onto the Library or add their folder. File compatibility is checked when you preview or insert. VST2 `.fxb` banks and VST3 program-data-only files are unsupported.

**Folders.** In User or Chains, **+ Folder** adds saved patches and chains to their respective tabs. In VST it associates the folder with the currently selected plug-in. Use **Refresh** after external changes. Compact panels may display **+ Dir** and **Scan**. Locations are remembered locally. The browser limits scanning to six subfolder levels, 20,000 visited entries and 2,048 imported rows per bank. Oversized or malformed files are skipped. A saved plug-in snapshot can be up to 16 MiB. Indexed snapshot and native file data share a 64 MiB budget.

**Playback and recall.** A plug-in helper reads programs and renders previews away from the live project. Allow extra time for instruments with large sample libraries. Cancel a preview with **Esc**. The DAW uses the state returned with a cached preview when you insert it. Dragging without a preview resolves the state in the helper first. The inserted plug-in runs inside the DAW, so use trusted plug-ins and preset files. Blocked plug-ins cannot be auditioned or inserted through this browser.

## Build an instrument or effect rack

1. Open **Library → Presets → Racks**. Click a name to preview it, then drag to a channel or a gap between inserts. Try **808 Rave Split** below and above MIDI note 48, or **Velvet Glass** with velocities below and above 70. Effect racks preview a dry phrase followed by its processed version.
2. To start from scratch, search the native device list for **Instrument Rack** or **Effect Rack**. The first starts with ARC, the second with a dry path. To wrap existing devices, choose **Group rack** above the chain. It takes the first uninterrupted run of compatible devices, stopping at another instrument or an unsupported insert. Track and clip automation and MIDI assignments follow the controls.
3. Click **Build** or the rack title. **+ Layer** creates a parallel path. Use **Copy** to duplicate a layer with its settings and macro assignments. Drop a native device, stock preset or native effect chain on a layer row, or choose **+ Device**. A layer processes its devices from left to right. Use the arrows beside the remove button to change that order. Use the preset arrows to change the selected device's sound.
4. Set gain, pan, **M** for mute, and **S** for solo. Instrument racks offer inclusive low and high MIDI key and velocity limits. Overlapping ranges play together. An empty instrument layer is silent. An empty effect layer passes the original signal. Watch output levels when adding parallel paths.
5. Choose **Map** under a macro, then click one or more stage controls. Assignments use the macro color. Set the low and high endpoints in 5 percent steps, or select **Invert**. Choose **Done**. To revise a range, click the mapped control outside mapping mode. In mapping mode click an assigned control again to remove it. Direct automation of a destination has priority while its lane is active. Right-click a macro for automation or use MIDI Learn.
6. Use **Save rack** to write a portable `.ghrack` file. Its filename becomes the name in **Presets → Racks**. Reopen a folder from that bank to find saved files on another machine. **Ungroup** can return a neutral, unmapped single layer to the channel chain. **Ctrl+Z** reverses edits.

Each rack has up to eight layers, eight devices per layer and 32 devices in total. Each instrument layer can start with ARC, Wavetable, Beatbox or Drum Rack. Both rack types take native audio effects. Keep VSTs, samplers, MIDI processors and other racks in the channel chain outside the rack. Layer delay compensation follows the longest active path. The host picks up latency changes on the next processing block. If a new MIDI channel already has ARC loaded, group it to start from that patch, or bypass it before adding an instrument rack to hear only the rack.

## Choose a preset on an existing device

Press **5** for Devices. Click the dropdown beside a device name, then choose a starting point. The menu also works in the docked rack below Arrange. The current match is highlighted. Editing a control shows **Custom** until the settings match a factory entry again. **Ctrl+Z** undoes a preset change.

## ARC modern banks

In **Library → Presets**, search for `#modern` to browse all 48 or combine tags such as `#808 #drill`, `rave stab`, `dnb reese`, `tech house` or `trap bell`. Drag a result onto a track to add an instance. To switch sounds in an existing ARC, click its preset name. Each of these six banks has eight sounds.

| Bank | Start here | Playing tip |
| --- | --- | --- |
| 808s | Foundation 808, Spinz Tail, Short Zay, South Slide, Redline 808 | Play F1 (MIDI 29). Draw a second note overlapping the first by a sixteenth for a slide. Leave a gap to restart the punch. |
| Rave | Hoover Lift, Warehouse Hit, Laser Choir, Hard Donk | Play single notes on Warehouse Hit for minor chords. Hold Hoover Lift through the rising pitch sweep. Try Laser Choir in octaves. |
| Bass | Underpass, Depth Charge, Gargoyle, Speed Dial | Hold low notes to hear the beating, filter wobble and FM movement. |
| Club | Back Room, Tension, Deep End, Orbit Log | Try short offbeat notes with Back Room. Play Deep End one note at a time for a minor seventh sound. |
| Pop | Ice Chain, Glass Jaw, Satin Room, Air Gap | Use a sparse top line with Ice Chain. Play wider chords on Satin Room. |
| Waves | Hollow Wobble, Hollow Response, Hollow Growl, Sand Formant, Throat Crush, Room Bark, Air Whistle, Wake Snarl | Play F1 in short bursts. Compare the slower attack of Room Bark with the shorter Wake Snarl. Use Throat Crush to hear the noise layer. |

In **Synth → Pitch**, set the starting pitch offset, time and bend. Use **Mono → Legato** for slides with one attack. Use **Retrigger** to restart the envelopes on each note. The pitch sweep is separate from amp and filter envelopes. Existing patches retain zero pitch sweep and Retrigger. Older ARC versions do not read the new 110-control patch files.

**Switchyard** is a ten-track 140 BPM example with nine ARC instruments and a native 909 kit. Its first eight bars feature 808 slides. Bar 9 switches to rave stabs and hoovers. The LFO rates in Flashbulb, Depth Charge and Air Gap are set for 140 BPM in Hz. For a different tempo, scale Rate by the new BPM divided by 140.

The portable's **808 One Shots** folder contains mono 24-bit, 48 kHz renders at F1 (MIDI 29) and C2 (MIDI 36). Set the sampler root to the note in the filename. Each WAV is peak matched to about -1.5 dBFS. Turn down the channel before layering hits. For continuous pitch slides, play the ARC preset.

## ARC vintage banks

Choose **Presets** in the Library. Search for `#vintage` to see all 32 vintage sounds or combine terms such as `juno strings`, `blade runner brass`, `#moog bass` and `#cs80 #lead`. Drag a sound to a channel to add ARC with that patch. To replace the sound in an existing ARC, click the preset name in the rack or the top of the editor. The **Original** bank keeps all ten earlier patches.

| Bank | Start here | What to play |
| --- | --- | --- |
| Juno | June Strings, Velour Pad, Boardwalk | Hold a wide minor ninth chord, then try a short brass stab. The pulse and saw share a pitch. Ensemble spreads the sound across the stereo field. |
| Cinema | Offworld Brass, Rooftop Horn, Glass District | Hold a chord for three seconds and slowly add pressure. Leave space for the brass to open and the bells to decay. |
| Poly | Arena Brass, Europa, Midnight Tines | Play short chords on the brass, sustained octaves on the strings and vary velocity on the electric piano. |
| Mono | Model Bass, Silk Ribbon, Acid Line | Play a low single-note riff. Overlap the notes for glide and use the wheel for vibrato. |

In the floating editor, click a patch card and play the keyboard below. The browser stays open. Click **Synth** to edit the sound. Wide cards show a two-second note through the amp envelope and one cycle of oscillator 1. **Ctrl+Z** restores the previous sound.

Under **Filter + env**, Pressure sets filter 1 modulation in octaves. Both live MIDI channel pressure and polyphonic key pressure are supported. The stronger of the two controls each held note. Without a pressure keyboard, draw or record **Cutoff 1** automation for a similar swell. A MIDI clip stores notes and velocities. The pressure messages themselves are live only.

Under **FX chain → Chorus**, Ensemble uses opposed stereo delay sweeps. Rate sets their speed, Depth sets the excursion and Mix balances the dry and delayed signals. Older patches keep Standard chorus and zero pressure depth.

These are original ARC sound designs. The instrument and soundtrack references describe their musical character. No hardware samples, manufacturer patch files or film audio are required.

## Try this first

In the showcase, select **Drums** and add **MB Dynamics**. Press Space, open its **Default** menu and choose **OTT**. Turn **Amount** down, then raise it until the quiet hits come forward. Match the output level with Out trim and click the device power light to compare against bypass. The showcase also has an MB Dynamics instance on Master.

## Tape and Analog

Open **Devices → FX chains → Reel to Console** on a track, group or Master. Start with **Append** to keep the current inserts. You can also drag either device from the Library. Monitor input and output levels and trim the chain before comparing with bypass. Both effects support track and clip automation, MIDI Learn and preset saving.

### Tape

Click **Speed** to switch between 7.5, 15 and 30 inches per second. Slower speeds lower the head resonance and dull the top end. **Drive** pushes the record head. **Bias** changes its asymmetry and treble, and **Memory** makes the response depend on recent magnetization. **Bump** sets the head resonance and **HF loss** adjusts the roll-off.

**Wow** adds slow pitch variation and **Flutter** adds faster motion. Leave both at zero for timing-critical parallel work. **Wear** introduces irregular level dips and **Hiss** adds stereo noise. **Output** trims the wet signal before **Mix**. The two graphs show the playback tone response and static record curve. Magnetic memory and transport motion are audible during playback.

Start with **Studio 15** for a bus, **Fast Reel** for guitars, **Drum Slam** for parallel punch, **Old Cassette** for a weathered sound or **Warped Keys** for pitch movement.

### Analog

Choose **Four Band Colour** and open **Wide** on Analog. Follow each column from the transfer plot down to the controls. The four bands run from low to high. The three frequencies below the matrix are the crossover points. The middle split stays between the two outer splits. Hold Shift while dragging for finer changes.

- Click a **Circuit** to cycle through Tube, Transformer, Console and Diode. Right-click to go back. Narrow cards shorten Transformer to Iron and Console to Desk. **Drive** sets saturation per band. Leave it at zero for a clean contribution.
- **Spread** sets how different the left and right curves can be. **Lean** pushes one side harder. Double-click Lean to center it. Set Spread to zero and Lean to center for matched bass. **Tolerance** scales stereo differences across all four bands.
- **Motion** sets the amount of movement. **Rate** multiplies **Speed** for that band. **Drift** scales motion globally. **React** changes the response to signal level. Try zero Drift while dialing in the stereo image.
- Cyan and dashed amber show the wet transfer curves before Mix and Output. The purple strip magnifies the signed left minus right difference tenfold. Wider plots also show the largest gap as a percentage of full scale. This number describes curve separation. Use the edge meters for audio peaks.
- The oversampled path reports eight samples to the mixer. The dry path is aligned. Output adjusts the blended signal. Old 0.19 projects, presets and chains reopen in Classic three-band mode. Its Motion controls combine drift and stereo difference. Switching back to four bands restores independent controls.

Try **Stereo Circuit** as a starting point, **Still Iron** for static colour, **Linked Motion** for matched channels, **Split Personality** for stronger separation or **Classic Console** for the previous topology. Try **Guitar Colour** after the amp and cabinet for a rumble filter, Amp Bloom and Fast Reel.

## New dynamics, stereo and texture presets

| Device | Starting points |
| --- | --- |
| De-esser | Vocal S, Cymbal Tamer, Pick Noise |
| Transient Shaper | Extra Snap, Tight Room, Round Pick |
| Stereo Imager | Open Sides, Center Bass, Side Check |
| Auto Pan | Slow Sway, Amp Tremolo, Chopped |
| Clipper | Drum Caps, Hard Stop, Soft Edge |
| Bitcrusher | Vintage Keys, Eight Bit, Broken Radio |

See the [effect graphs and metering guide](FX_AUDIT.md) for an explanation of each display.

## Multi-stage distortion

Select **Saturator** in Devices or enable **Drive** in ARC’s FX chain. Click the route selector to advance and right-click to go back. Existing sessions default to Single. Select **Main** for overall Drive, Tone and Mix, plus output gain in Saturator. The three numbered tabs expose independent power, shaper, drive, bias, high cut and level. The plots show static waveshaping before frequency-dependent processing. Compare the stereo meters to match levels.

| Route | Signal path | Saturator starting points |
| --- | --- | --- |
| Single | Original soft saturation. Numbered stages are inactive. | Bass Harmonics, Drum Crunch |
| Serial | Each enabled stage feeds the next. | Valve Stack, Folded Lead |
| Parallel | Enabled paths process the input separately and are averaged. | Crushed Drums |
| Multiband | Stages 1, 2 and 3 process lows, mids and highs. Set the two splits under Main. A bypassed band passes through. | Split Bass, Three Band Heat |
| Mid/Side | Stage 1 shapes the center, 2 the stereo difference and 3 the recombined signal. | Side Sparkle |

Try **Soft** or **Tube** for rounded peaks. **Hard** and **Clip** flatten peaks. **Fold** and **Sine** bend the waveform back on itself. Bias shifts the shaping curve. The multi-stage modes process at twice the project sample rate. Each added parameter supports track and clip automation and MIDI Learn.

## MB Dynamics

| Starting point | Use it for |
| --- | --- |
| OTT | Three bands with downward and upward compression, 80% Amount and up to 18 dB of upward gain before scaling. |
| OTT+ | A more aggressive setting with a lower downward threshold, faster timing, full Amount and a 24 dB upward limit. Try it in parallel with Mix. |
| Bus Glue | Gentle compression with a slower attack. |
| Drum Punch | Preserve the initial hit and blend in the compressed signal. |
| Bass Control | Focus compression on frequencies below the first crossover. |
| Vocal Lift | Bring up quiet syllables with a 6 dB cap on upward gain. |
| Tame Highs | Compress the high band above 5.2 kHz. |

These are original GHOVLZ settings. **Amount** scales dynamics, band gain and makeup. **Mix** blends the result with the dry signal. Down dB and Up dB are the thresholds. Ratio 1 disables compression in that direction. The noise floor tapers the upward boost on quiet tails. In Devices, choose **Curve** for timing and ratios, **Split** for crossovers, or **Low**, **Mid** and **High** to adjust each region. With four to six bands, the interior bands share the mid controls.

## More starting points

| Task | Try |
| --- | --- |
| Vocals | EQ Eight → Vocal Clarity, Glue → Vocal Leveler, Delay → Slapback |
| Bass | Wavetable → Round Bass, Saturator → Bass Harmonics |
| Keys | ARC → Glass Keys, Chorus → Light Double, Reverb → Bright Chamber |
| Drums | EQ Eight → Kick Definition, Saturator → Drum Crunch, MB Dynamics → Drum Punch |
| MIDI | Place Chord → Minor Triad or Velocity → Soft Touch before an instrument |
| Returns | Delay → Echo Send or Reverb → Hall Send |

The bank covers all 30 native devices. ARC has 42 sounds including Init Saw. Sampler and drum settings contain controls only. Analyzer trim presets attenuate the audio itself.

## Keep your own settings

Choose **Save preset...** and pick a file name. Use **Load preset...** on another instance of the same device. The `.ghpreset.json` file contains the native device type and parameter values. Bypass, input and output trim, routing, media and device identity stay with the destination. Projects retain their own copy of the settings. The floating ARC editor also supports its original `.arc.json` patches.

## Effect chains

Open **FX chains** in the rack. **Append** adds a chain after the current inserts. **Replace** removes the current native audio effects and the automation targeting them, retains instruments, MIDI processors and third-party plug-ins, then appends the new effects. **Ctrl+Z** restores the entire previous setup. Reordering an existing device retains its automation.

| Starting point | Signal path |
| --- | --- |
| Lead Vocal | Gate → EQ Eight → Glue → MB Dynamics for sibilance → Reverb |
| Drum Bus | MB Dynamics for punch → Saturator → Limiter |
| Kick Focus | EQ Eight → parallel compression → Limiter |
| Mono Bass | Utility → Saturator → MB Dynamics → Limiter |
| OTT Lead | Filter → MB Dynamics with OTT → Chorus → Delay → Limiter |
| Wide Pad | Filter → Chorus → Phaser → Reverb |
| Tape Keys | Filter → Saturator → Chorus → Reverb |
| Radio Echo | EQ Eight → Saturator → slapback Delay |
| Dub Send | Filter → wet Delay → Flanger → Reverb |
| Four Band Colour | Tape → Analog with Stereo Circuit |
| Reel to Console | Tape → Analog with Moving Console |
| Guitar Colour | Filter → Analog → Tape |
| Vocal Control | De-esser → Glue → Tape |
| Drum Edge | Transient Shaper → Clipper |
| Moving Keys | Bitcrusher → Auto Pan → Stereo Imager |
| Mix Bus | Glue → Saturator → Limiter → Analyzer |

**Save chain** stores 1–32 native audio effects in order as a `.ghchain.json` file. It includes parameters, bypass and input/output trim for each stage. The destination gets fresh device identities. Automation, channel routing, MIDI tools, instruments, plug-ins and samples remain local to their projects. Load with **Load chain** in the same menu. Check peak meters and match output levels before comparing chains.
