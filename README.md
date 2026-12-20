# GHOVLZ! DAW

Decksounds GHOVLZ digital audio workstation. Version 0.52 is an internal C++20 build with no JUCE dependency.

**0.52** fixes a Windows MIDI shutdown failure after USB removal. If an active input or output disappears during a take, the DAW stops and keeps the captured part. See [reconnecting an interface](docs/ASIO.md#reconnecting-an-interface).

**0.51** adds a [magnifying-glass ruler](docs/ARRANGE.md) under section markers. Drag down to zoom in, up to zoom out and sideways to scroll. Startup waits for the fitted window size before showing the workspace. Project prompts now use the DAW’s own interface.

**0.50** adds an [adaptive Arrange grid and portable project copies](docs/ARRANGE.md). Zoom in for finer snap divisions, lock the current resolution with **Ctrl+5**, or use **File → Save Portable Copy…** to create a separate project folder with its media.

**0.49** adds [Automation Listen](docs/AUTOMATION.md). Enable **Auto Listen**, touch a VST3 or native control, then draw in the lane that opens under its track.

**0.48** adds a [channel mixer and responsive expanded panels](docs/FX_AUDIT.md) to Devices. Wide keeps neighboring devices in signal order when space permits.

**0.47** adds [compact device displays](docs/FX_AUDIT.md), metering details and a focus and legibility pass across the main views.

**0.46** adds [individual lane sizes and Windows shortcuts](docs/ARRANGE.md). Right-click a track header to enable take lanes. H and W toggle height and width fitting.

**0.45** updates [Windows editing and navigation](docs/ARRANGE.md) with relative snap, safe range edits, shaped fades, context shortcuts, Session keyboard navigation and native loading feedback. Check the updated gestures before recording.

**0.44** adds [Arrange editing and routing](docs/ARRANGE.md). Right-click track headers to insert tracks or enable take lanes. Edit pan and routing in place. Roll shared cuts, zoom at the pointer, and trim during playback without restarting the plug-in chain.

**0.43** adds a [clip pitch editor](docs/VOCAL_PITCH.md) for single voices. In Arrange, double-click a recorded vocal, or select its clip and choose Pitch. Drag to retune, hold Shift for fine control, drag the dots between notes to blend pitches, and compare against the untouched take. In Arrange, drag across grid cells or the lower part of a clip, then press **Ctrl+L** to loop or right-click to set punch markers. Drag the red flags to adjust them. Clip edges snap to project divisions. Audio setup now has drop-down lists for devices and channel pairs.

**0.42** adds a draggable horizontal channel scrollbar to the full and docked mixers. Click the rail to jump, or turn the mouse wheel over the channel strips. The Master stays pinned. Live input and inserts now have additional checks for invalid samples, with a final output guard for Windows audio. See the optional [Stratus articulation helper](tools/STRATUS.md) for offline MIDI preparation.

**0.41** adds a dry [electric guitar DI](docs/GUITAR.md#play-through-the-tracks-nam-tone) instrument. The Sampler cycles four recorded picks per note. In the Guitar dock choose **DI + Track NAM** to hear a tab through an isolated copy of the linked track's Neural Amp Modeler amp and cab.

**0.40** adds [tab playback](docs/GUITAR.md#hear-the-part), ARC sound selection and two sampled guitar banks in the polyphonic Sampler. The arrangement keeps long clip labels in view as you scroll. Buttons, device titles and track headers have subtle lighting. Keep the WAV files in the portable assets folder. [Recording credits](assets/Guitar-Credits.txt).

**0.39** adds a [scrolling guitar tab and fretboard](docs/GUITAR.md) under Arrange. Choose **Guitar** or **Alt+G**. The dock follows one guitar at a time. Drop a .ghtab.json chart, map a MIDI clip, or choose **Guitar tab** on a pitched Assistant draft.

**0.38** adds a native **Tuner** for single notes. Insert it before an amp on a guitar or bass track. Use **Thru** to hear the signal or **Mute** to tune silently. In the bottom rack, EQ Eight shows the response curve above the selected band's knobs. Drag a node or choose a band from 1 to 8. On a VST device, click **Open** to show the plug-in window. For optional local Windows automation, see [Local DAW control](docs/CONTROL.md).

**0.37** puts a song overview below the meters in Mixer and Arrange. **Overview** or **Ctrl+Alt+O** toggles the strip independently of the meters and remembers your choice. Click to seek, Shift-click to snap to a bar, drag sideways to scroll, drag down or use the wheel to zoom, and double-click to fit. While recording, navigation leaves the transport alone. The VST3 host also skips redundant controller writes when loading instruments and opening editors.

**0.36** adds channel selection to instruments and their individual returns. In Mixer, click the strip's I/O or output selector. Use **Mono L** or **Mono R** to center a one-sided source at unity. **L + R** averages both sides. Choose **Mono 1** for a guitar plugged into input 1 of the active 1/2 pair. Existing recordings keep their original channel selection.

**0.35** keeps the first VST3 output on its instrument track. Click **Outs** beside **Open** to add the remaining channels. A stereo Kontakt kit can mix KICK IN on the MIDI track at 1/2 and KICK SUB on the first return at 3/4. Each has its own fader, mute and solo. See [multi-output instruments](docs/PLUGINS.md#multi-output-instruments) for existing sessions.

**0.34** adds File → Recent Projects. Open the menu and click a folder or press 1–8. The x removes a history entry without deleting files. Use `--open "<folder>"` for a project shortcut or `--register-project "<folder>"` to verify the project and its media and add it to history without running plug-ins.

The native desktop uses an SDL3 event loop for the DAW and a floating device editor. Windows uses Direct2D on D3D11 with DirectWrite text and a WARP fallback. The shared software canvas draws on Linux, for screenshots and when Direct2D is unavailable. The engine has no SDL dependency.

Audio I/O uses miniaudio with WASAPI on Windows and ALSA on Linux. The optional Windows ASIO backend is built by default. Plug-in hosting uses the Steinberg VST3 SDK directly and a legacy VST2 host on Windows x64.

On first launch, choose trusted plug-in folders and whether to include standard system folders. **Start scan** enables automatic discovery at launch. **Skip for now** leaves it off. Press **Ctrl+Shift+P** to open the [plug-in browser](docs/PLUGINS.md).

## Studio assistant preview

Press **9** or select **Assistant**. Split stems and Mix to MIDI run locally. Try the offline Guitar Colour and Polar Veil examples, or configure the [optional OpenAI integration](docs/ASSISTANT.md) on Windows to create and refine native effects, chains, patches and MIDI phrases. Each proposal needs an explicit Apply action. See the [roadmap](docs/ROADMAP.md) for upcoming tools.

## Working in the studio

**0.33** adds [sample slicing](docs/WT_SAMPLE.md), [editable wavetable layers](docs/WT_MODIFIERS.md), and [ADSR fitting](docs/ENVELOPE_FIT.md). Try the Waves bank in ARC for the new Room and Vowel filters. **Fit WAV** measures a note from either envelope without changing an oscillator. The WAV reader also accepts extensible PCM and IEEE float exports.

**0.32** adds [ARC wavetables](docs/WAVETABLE.md) on all three main oscillators. Click **WT** on an oscillator, hold a note and drag vertically in **3D**. **Ghost** shades the other frames. Draw a cycle, edit its spectrum, import a WAV or generate keys with a formula.

**0.31** adds [Mix to MIDI → Rebuild](docs/ASSISTANT.md#rebuild-a-section-from-a-recording), native instrument previews, follow-up note corrections and a masked Windows API key dialog. The default portable has no bundled credentials. For a private build, set the CMake file path `GHOVLZ_STUDIO_CODEX` to a trusted Windows Codex CLI. Studio prefers the installed Codex Store package and requires local ChatGPT sign-in. Leave the path empty for distribution.

**0.30** adds [instrument and effect racks](docs/PRESETS.md#build-an-instrument-or-effect-rack) with parallel layers, key and velocity ranges, eight macros, and eight playable factory racks. **Library → Presets → Racks** previews a rack before insertion. The [production guide](docs/PRODUCTION.md) covers WAV and MIDI previews, multitrack paste and missing audio recovery.

**0.29** extends [preset auditioning](docs/PRESETS.md#preview-before-inserting) to saved native and VST settings, ARC patches, all 16 factory chains, saved native effect chains and VST2/VST3 programs. Choose **Library → Presets** and select **User**, **Chains** or **VST**. VST program discovery and rendering run in the plug-in scanner process. Inserting a plug-in opens it in the DAW.

**0.28** adds [factory preset previews](docs/PRESETS.md#preview-before-inserting) to the Library and Add Device picker. Select **Presets**, then click a sound or use the arrow keys. Hear a short instrument phrase or compare a dry groove with its processed version. Drag to a channel, double-click or press **Enter** to insert.

**0.27** adds [40 modern ARC sounds](docs/PRESETS.md#arc-modern-banks), including eight tuned 808s and eight rave synths. Try `#modern` or `808 drill` in Library → Presets. Overlap notes for mono legato slides. Click **Pitch** beside **FM** to change the attack sweep.

**0.26** adds [32 vintage and cinematic ARC sounds](docs/PRESETS.md#arc-vintage-banks). Open the preset menu on ARC or search **Library → Presets** for `juno`, `cs80`, `moog` or `blade runner`. The new Ensemble chorus and filter aftertouch are opt-in on older patches.

**0.25** adds [linked multitrack editing](docs/PRODUCTION.md#link-multitrack-edits), [foldable track groups](docs/PRODUCTION.md#group-a-set-of-channels) and [punch recording](docs/PRODUCTION.md#punch-a-replacement). Select track headers with Ctrl or Shift. **Link** connects edits and **Ctrl+G** groups the audio path. Drag on the ruler, then use **P.In** and **P.Out** to turn punch in and out on or off.

**0.24** adds [audio and MIDI take lanes and comping](docs/PRODUCTION.md#build-a-comp). Drag the ruler to set a recording loop. Hold **Listen** to compare passes and drag a phrase to use it. Press **Z** to focus a selection and **X** to go back. Open [Sources](docs/PRODUCTION.md#trace-a-mix-from-its-destination) on a group, return or Master to trace and edit its incoming routes.

**0.23** adds a [recording count-in and live take previews](docs/PRODUCTION.md#capture-a-take). Press **Shift+M** to choose the lead-in, then **F9** to record. The metronome now plays its full click at small buffer sizes. Hover a floating [3D spectrogram](docs/METERS.md#inspect-a-peak) for time, frequency, level and a spectrum slice.

**0.22.1** starts with a 90-pixel Mix strip. Open **Settings → Metering → 3D spectrogram → Float** for the native interactive height field. Click **3D controls** to change its appearance. Drag to orbit, Shift-drag to pan and scroll to zoom.

**0.22** adds a resizable [Analyzer Suite meter strip](docs/METERS.md) above the workspace. **Ctrl+Shift+F8** toggles it. Monitor the master or follow the selected channel, click to focus and drag to swap panels. Open **Settings → Metering** for 11 displays, four strip layouts and the ROG tiled window. Double-click a graph for fullscreen.

Drag a MIDI preview or a saved phrase from **Library → MIDI** onto an arrangement lane. Drag a clip back to the Library to save it, or drop in a folder from Explorer. See [MIDI drag and drop](docs/PRODUCTION.md#drag-midi-between-the-library-assistant-and-arrangement).

Press **Ctrl+Shift+F10** or click **DSP** for the [performance monitor](docs/PRODUCTION.md#find-an-expensive-channel). Sort by audio load, peak, buffer time, audio data or estimated channel memory, then click a track to open its devices. The monitor also reports late buffers, project totals and application CPU and memory.

**0.21** adds [Tweak rack, follow-up prompts and MIDI generation](docs/ASSISTANT.md). Select a track and press **9**. Preview a variation, inspect parameter changes, or listen to a new phrase before inserting it. Use **Save MIDI** to keep a file without modifying the project.

**0.20** adds [six native effects and a redesigned rack](docs/FX_AUDIT.md), four-band Analog, draggable EQ and Filter graphs, tempo-aware Delay and Arpeggiator and sixteen factory chains. Try **5 → FX chains → Four Band Colour** and open **Wide** on Analog. See [device presets](docs/PRESETS.md) for controls and compatibility.

**0.19** adds [Tape and Analog](docs/PRESETS.md) with stereo transfer plots, new chain presets, automatic audio interface discovery, Windows ASIO, take alignment, low-latency monitoring and per-track playback offsets in milliseconds. See [Record guitar with NAM](docs/ASIO.md).

**0.18** adds tom roll, crash and ride detection in Stem assist. Hover a drum to check its hits. Drag its minimum velocity bar to remove quiet notes before export. The [Windows portable release guide](docs/RELEASE.md) covers private build rotation.

**0.17** separates drums, bass and remaining music. Stem assist runs before MIDI detection by default. Use New project to start with a muted reference and playable Drum Machine and ARC parts. Click + Drums for a blank drum track. See [Split stems and Mix to MIDI](docs/MIX_TO_MIDI.md).

**0.16** adds [Mix to MIDI](docs/MIX_TO_MIDI.md) for full mixes, selected audio clips and WAV files. Choose Mix to MIDI to generate editable drums, bass and melody, choose Modern & Massive mappings and export a multi-track MIDI file.

**0.15** adds automatic recovery snapshots, audio device and buffer settings, piano-roll zoom and group edits, ARC keyboard recording and beat or bar launch timing. See the [production guide](docs/PRODUCTION.md) for controls and recovery limits.

**0.14** adds previous-save recovery under File, selection loops, a piano grid and Ctrl+U quantization, factory preset search, Session clip transfer, a Perform mixer and per-track stereo or mono inputs. See [the full audit](docs/APP_AUDIT.md) and [the production guide](docs/PRODUCTION.md).

See the [production guide](docs/PRODUCTION.md) for the mixer rack, shared returns, MIDI takes and export options.

The left Library stays available in every workspace. Press **Ctrl+F** or **Ctrl+Shift+F** to find native devices and scanned VST2 and VST3 plug-ins together. Filter by All, Native, VST or the favorites star. Combine words and tag prefixes, such as `#synth fm` or `vst3 #warm`. Click a suggestion or press **Tab** to complete the last word. Use the star to save favorites and **#** to manage tags. See [device search and tagging](docs/PLUGINS.md#search-and-tags).

Drag a Library result onto a channel or a specific insert. Click a result to add it to the selected channel. Drag a device title onto another channel or drag an insert between mixer strips. Hold **Ctrl** to copy. Track automation travels with the device. Copies get separate controls and automation, while the original keeps its MIDI mappings. Clip envelopes stay with their clips across channels.

**Neutral Dark** is the default for new users and older layouts without a theme. **Settings → Theme** also offers **Cool Dark** and **Warm Dark**. Changes appear immediately in the workspace and ARC. The theme saves on normal exit with the other layout preferences. Saved choices take precedence over the default.

Drag a device title to move it in the chain. The orange line marks the destination. Scroll during a drag to reach hidden slots and press **Esc** to cancel. In long chains, click a segment above the rack to jump to a device. Click a gap before a module or use the **Position** controls in **Add device** to choose where to insert a native device or plug-in. **Auto** puts MIDI tools first and other devices last.

Open **Settings** with **Ctrl+,**. UI Scale changes the main window and the ARC editor between 75% and 150% of the system setting. The default is 100%. The slider applies on release. Use the arrow keys for 5% changes and 0 to reset. Windows that cannot fit all controls at the requested scale temporarily fit to the available space. Scale is saved on normal exit. **F11** toggles full screen in the main window.

**Tab** switches between Arrange and Session. **Ctrl+Alt+4** toggles the channel rack in either view. **Shift+Tab** switches the lower Devices and Piano roll panels in Arrange. Keys **1–6** open Arrange, Session, Perform, Mixer, Devices and Piano roll. Use **7** or the **Library** button to show or hide the sidebar without switching workspaces. **Space** toggles playback. **Enter** stops. The showcase opens paused. See the [workspace review](docs/WORKSPACE_AUDIT.md).

- Right-click an Arrange header or Mixer strip for **Duplicate Track**. Right-click a device title for **Copy Device**, **Duplicate Device** or **Paste Device**. See [track and device editing](docs/ARRANGE.md#tracks-and-devices).
- Right-click an audio or MIDI header to turn **Record New Takes** on or off. **Show Take Lanes** opens saved takes independently. See [take cleanup](docs/ARRANGE.md#recording-and-cleaning-up-takes).
- Use **+** on a mixer strip or **+ Add device** in the rack to insert [ARC](docs/ARC_LAYOUT.md) on a MIDI track. Click its device name to open the floating editor. Audition with the piano or A W S E D F T G Y H U J K. Click the patch name for the bank. Click a filter or envelope plot to expand it or return.
- In Arrange toggle **Devices**, **Mixer** or **Piano roll** in the bottom bar with Ctrl+Alt+D, Ctrl+Alt+M or Ctrl+Alt+3. In Mixer use **Out** to route a track through a group. Click a return name to create a send, drag the send amount, or click Pre/Post.
- Double-click a MIDI clip to open the piano roll below the timeline. Click another clip to follow it. Click the ruler to seek, scroll to change the pitch range and drag velocity stems below the notes. Expand the editor or use **Dock** to return. Delete and Ctrl+D follow note or clip focus.
- Drag the edges of the browser, track headers, lower panel and velocity lane. Drag the bottom edge of a track header to resize all lanes. Double-click a divider to restore automatic sizing. Devices, Mixer and Piano roll each remember their own height. Normal exit saves preferences per user.
- **Ctrl+M** toggles MIDI Learn. Click a control, turn an absolute MIDI knob and exit Learn. **Maps** selects the input and shows saved assignments. Click a VST3 name for its editor on Windows. Use **Auto Rec** with these controls to record movements.
- Press **5** and select Saturator, or choose Drive in ARC's FX chain. Choose Serial, Parallel, Multiband or Mid/Side to use three stages. Hold Shift and scroll over the channel rack to reach additional devices.
- **Ctrl+Shift+A** arms touch automation. Play and drag a device control. Release to commit. In Arrange use **+ Lane** to stack envelopes and **Show used** to restore populated lanes. Each module meters stereo input on the left and output on the right.
- Press **A** in Arrange, select **Gain**, **Pan** or **Device** and pick a parameter. Use **B** to draw. Alt+drag between points bends the segment. Right-click a continuous device control to jump to its lane. Select a clip and switch **Track** to **Clip** for a local override. Click **Active** to suspend it or **Clear** to erase it. See [Automation and envelopes](docs/AUTOMATION.md).
- Use **FX chains** in the rack to append or replace native audio effects, or save the current effects for reuse. Instruments, MIDI tools and external plug-ins stay in place.
- Ctrl-click clips or Shift-click notes to toggle selection. Ctrl+A selects all in the active editor. Drag to move the group, Ctrl+D to duplicate or Delete to remove. Drag a fade square across a touching cut for a linked crossfade. Select both and press **Ctrl+Alt+F** to toggle the link.
- Drag from empty arrangement space to select clips across tracks. Drag onto compatible tracks to move or hold Ctrl to copy. Esc cancels. Ctrl-drag also copies notes inside a clip. Drag the white handles under the audio clip title to fade in or out. Double-click a handle to reset it. The original recording stays intact.
- The menu beside each native device name opens its factory presets and Load / Save commands. Try **MB Dynamics** on drums. Start with **Drum Punch** or **OTT**, then reduce Amount or Mix to taste. See the [preset guide](docs/PRESETS.md).
- **5** opens the selected track's inserts. Drag In trim and Out trim to adjust gain. Double-click to reset. Click a meter to clear peak hold. Use the arrows on the device header to move it.
- **Ctrl+Shift+T** adds a MIDI track with ARC. **Ctrl+T** adds an audio track. Arm audio or MIDI tracks and press **F9** to record. At 44.1/48 kHz takes can run up to 10 minutes. The transport shows the remaining time.
- Drop a WAV or use **Import**. Select a clip, use **Ctrl+E** to split at the playhead in Arrange or **Ctrl+D** to duplicate. **Ctrl+Z** undoes and **Ctrl+Y** redoes.
- **Ctrl+O** opens a project folder. **Ctrl+Shift+S** saves to another folder. **Ctrl+Shift+R** opens WAV export with mix, range and tail choices. Use a separate working copy for this preview.

## Build

Exact clone, configure, and Visual Studio steps are in [BUILDING.md](BUILDING.md).

Linux, from a clean tree:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
cmake --build build
ctest --test-dir build --output-on-failure
```

The app binary is `build/bin/RELEASE/GHOVLZ DAW`. On Windows the same target is `build\bin\RELEASE\GHOVLZ DAW.exe`.

```bash
"./build/bin/RELEASE/GHOVLZ DAW" --screenshot docs/screenshots
```

## What v0.39 runs

- Transport, tempo, time signature, metronome, loop, locators
- Audio, MIDI, return, and master tracks, pre/post sends, plugin delay compensation
- Arrangement clips, session scenes, performance pads, mixer, device chain, piano roll, browser
- ARC virtual analog synth with three oscillators, sub, FM, dual filters, reorderable effects and standalone patches
- Device response plots, spectrum analysis, stereo sample peak meters and per-insert trim
- Native devices ported from the GHOVLZ EQ / DYN / analyzer work: EQ Eight, MB Dynamics, compressor, limiter, gate, saturator, filter, delay, reverb, chorus, flanger, phaser, utility, analyzer, wavetable, sampler, drum rack
- Background VST3 and Windows x64 VST2 discovery, isolated probes, favorites, cache, blocked list and in-process hosting
- Project folders (`project.json` plus 24-bit WAV). See [docs/PROJECT_FORMAT.md](docs/PROJECT_FORMAT.md)
- Offline WAV render

## Notes for the next JUCE-free apps

[docs/JUCE_PORTING_NOTES.md](docs/JUCE_PORTING_NOTES.md) is the running guide: what replaced each JUCE facility, the licenses, the DSP and UI recipes, and what is worth sharing as `ghovlz-core` / `ghovlz-ui`.

Screenshots and a concept comparison are in [docs/SCREENSHOT_AUDIT.md](docs/SCREENSHOT_AUDIT.md).

Third-party notices are in [third_party/NOTICE.md](third_party/NOTICE.md).
