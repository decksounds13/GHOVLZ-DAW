# Record guitar with Neural Amp Modeler

## Connect the interface

1. Connect the interface, switch the guitar input to instrument or Hi-Z mode if available and plug your headphones into the interface. Install its manufacturer's 64-bit Windows ASIO driver if needed.
2. Launch GHOVLZ. Open **Settings → Audio setup** with **Ctrl+,** and the Audio setup button. Check the active driver and sample rate at the top. A previously saved manual selection takes priority.
3. **Auto detect** looks for a registered driver that matches both active Windows endpoints. It can also try a single ASIO candidate that exposes no Windows endpoints. When no driver stands out, it looks for one matching USB input and output pair, then uses the Windows default. Check that it selected the right hardware. A registered driver can outlive its interface.
4. To choose manually, click **ASIO**, use the arrows beside **Interface**, choose **48000 Hz** and **128** frames, then **Apply**. If the interface is already running at 44100 Hz, try that rate. Check the actual block size. Try **64** if the signal stays clean. Move up to **256** if you hear clicks or gaps. Some interfaces require changes in **Driver panel**.
5. The first connection queries the available channels. The default is 1/2. Choose a different input or output pair and apply again if necessary. All audio tracks share the selected pair. WAV playback, MIDI instruments and effects feed the selected output.
6. Leave **Auto-align takes** and **Low latency monitor** on. Both are enabled on a fresh ASIO setup.

Changing a setting and applying it pins the selection for this Windows user. To resume automatic selection, click **Auto detect → Apply**. GHOVLZ checks for missing Windows audio endpoints during playback and recording. **Refresh list** checks again on demand.

## Reconnecting an interface

When an active named Windows endpoint disappears or the stream stops, GHOVLZ stops transport, finishes the captured part of a take and requests a recovery snapshot. The snapshot is asynchronous. Check the take and use **Save As** to keep it in a separate project before continuing. Audio that never reached the application cannot be recovered.

- With a specific Windows output and a specific input (or input off), GHOVLZ can reopen that routing when Windows reports both endpoints available again. It leaves transport stopped. A new input, output or driver choice requires **Apply**.
- After an ASIO reset or stopped default stream, reconnect the interface, open **Settings → Audio setup**, check your input and output, then use **Restart audio**. Check the input meter before recording. If you use **System default**, Windows controls that route.
- The Windows MIDI input handles notes, controllers, pitch bend and pressure. It drops events from retired handles and can reconnect a single matching MIDI port. If several devices have identical names and manufacturer and product IDs, select the input manually. SysEx recording is unsupported.

## Record a dry take and hear the amp

1. In the left **Library**, open **Plug-ins**. Scan the standard VST3 folders or add the folder containing your installed Neural Amp Modeler VST3. The plug-in, models, cabinets and driver are separate downloads.
2. Press **Ctrl+T** to add an audio track. In **Mixer**, open its input control. For a guitar on input 1 of pair 1/2, select **Mono L**. For input 2 select **Mono R**. The same left/right rule applies to 3/4 and higher pairs.
3. Choose **Auto** monitoring and arm the track with its **R** button. Disable hardware direct monitoring to avoid hearing the clean signal twice. To monitor through the interface alone, use **Off** in GHOVLZ.
4. Search for **NeuralAmpModeler** in the Library, drag it onto the track, open the plug-in editor and load your .nam model. Use a cabinet IR when the model needs one. Keep the input and output meters below clipping.
5. Leave some lead-in, press **F9** to record, then **Enter** to stop. Disarm and listen back. The take contains the dry input. Change the amp or bypass it to compare tones without recording again. Use **Ctrl+Shift+S** to save a project folder.

## Timing controls

**Auto-align takes** uses the ASIO driver's input and output frame counts when both are available. GHOVLZ latches the correction for each take. If backing clips are active at punch-in, it includes their compensated mixer path and Master delay. With only the click running it uses driver latency alone. Silence before a backing clip starts can therefore affect the correction. The complete source audio is retained when a corrected clip reaches the start of the project. MIDI capture is unchanged.

**Low latency monitor** removes extra mixer alignment delay from monitored audio paths. The inserts on that path, including group and Master processing, can still add delay. Try bypassing look-ahead or linear-phase processors while tracking.

**Offset** in the Mixer moves scheduled audio and MIDI playback by up to 500 ms either way. Drag up for later, down for earlier, hold **Shift** for 0.1 ms steps or double-click to reset. The setting follows the project and export. It leaves live input, source recordings and note positions intact. Material shifted before zero needs lead-in.

The requested block duration is only one buffer. The displayed round trip comes from the driver and excludes plug-in processing. Unknown means the app has no reliable driver value and skips automatic take correction. WASAPI reports an output period only. Start with track offsets at zero. A consistently late track can be moved earlier with a negative offset.

## Validation for the 0.19 preview

The automated tests simulate removal during recording, MIDI callback shutdown, reconnection, ASIO resets, channel formats and latency changes. The separate NAM 0.8.2 VST3 test used a generated signal at 48 kHz and 64 and 128 frames, with no model or IR loaded. Physical interface latency, live unplug/reconnect behavior and a loaded amp model still need a hardware session.
