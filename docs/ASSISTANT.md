# GHOVLZ 0.31 • Studio Assistant

Press **9**. **Split stems** and **Mix to MIDI** analyze recordings locally. **Generate MIDI** writes a new musical phrase from a description or a built-in example. See [Mix to MIDI](MIX_TO_MIDI.md) for transcription.

## Try it without an API key

Select a channel, open **Assistant → Effect chain** and click **Try example**. Review the three stages in Guitar Colour. Click **Try variation** to adjust the preview. **Previous** steps back through up to five previews. **Append chain** adds the devices after the existing inserts. For a guitar channel, insert NAM and set up the model and cabinet first.

Use **ARC preset → Try example → Create MIDI track** for Polar Veil. Press **9** again to tweak the same ARC patch. Try the example and click an edited row to see parameter changes. **Ctrl+Z** undoes an applied proposal in one step.

Offline examples use fixed rules and ignore typed prompts. They never contact a service. For free-form requests, configure the optional key below.

## Tweak a device or chain

1. Select a channel and open **Tweak rack**. Use the top arrows to switch tracks. Use the second row to select **All native** or one insert. The numbers in the preview identify the selected native devices in signal order. A third-party plug-in such as NAM stays in place.
2. Try “Move Tape ahead of Glue, then lower Tape drive by 2 dB.” On ARC try “Keep the oscillators and filter, lengthen the amp release to 900 ms and reduce reverb mix.”
3. The app keeps the current proposal while you type. Ask “Keep that order and reduce the second compressor’s ratio to 2 to 1.” Click an edited row to see values before and after. Use Previous to go back a turn or Discard to clear the proposal.
4. Choose **Apply edits**. Only changed manual values and approved order changes are written. Automation lanes, assignments, device identities, bypass and trims stay in place. An active automation lane can override a manual setting. If the selected rack changed since the request, start a fresh preview.
5. To continue after applying, press **9** again. A newly added chain or ARC patch is selected as **Last added**. A follow-up now edits those instances in place. Choose **Effect chain** to append more devices or **ARC preset** to create a separate sound.

The editor supports up to 32 native devices in one selection. Only audio effects can move, within a contiguous set of selected native audio effects. Existing instruments, MIDI processors and plug-ins cannot be moved by this tool. Drum Machine note assignments are protected. Device settings are reviewed as values. Listen to the rack after applying, then undo if needed.

## Generate MIDI

1. Set the tempo and meter and put the playhead where the phrase should start. Choose **Generate MIDI** and select **Melodic** or **Drums**. Click the bar count to cycle through 1, 2, 4 and 8 bars. The default is four.
2. Try “Syncopated D minor bassline with rests under the verse vocal” or “Half-time rock groove with kicks under the rhythm guitars and a tom fill at the end.” After the first preview, try “Keep the kick and snare. Open the hi-hat on the final upbeat.”
3. **Listen** plays up to 32 seconds through ARC Glass Keys or the stock 909 kit, with a short release tail. This local monitor feed can play over the song and is excluded from exports. It does not play through your guitar amp, Kontakt or other inserts. The full clip is retained for insertion and MIDI export.
4. The position button beneath the preview uses the current playhead, snapped to the grid. **New track** creates a separate instrument track. Toggle to **Selected track** and use the arrows for an existing MIDI channel. Insertion refuses overlaps, so existing takes stay intact. Move the playhead, refresh the position or use a new track.
5. **Save MIDI** writes a standard MIDI file with tempo, meter, velocities and the full phrase length, including trailing rests. **Create MIDI track** or **Insert clip** opens the editable result in Piano roll. Return to Assistant for a variation based on the last generated notes. Later edits in Piano roll are separate.

You can also **drag the note preview** onto an arrangement lane or the **+ New MIDI track** strip. Press Esc to return to the preview. Saved files appear under **Library → MIDI**. See the [drag and drop guide](PRODUCTION.md#drag-midi-between-the-library-assistant-and-arrangement).

Drums default to **Modern & Massive / Halpern**. Other options include M&M 2, GM, GGD and M&M GM. A new stock kit uses the chosen mapping. If the destination already has Drum Machine, the clip follows its current pad assignments. For Kontakt select the mapping used by the loaded kit. The generator supports eight drum voices and up to 512 notes per phrase, with 96 ticks per quarter note. It rejects overlapping gates on the same pitch.

## Rebuild a section from a recording

1. Set the project tempo, click **Mix to MIDI** and choose **WAV file** or **Audio clip**. For a specific drop, select a trimmed clip in Arrange. Choose **MIDI** with **Stem assist**, then **Analyze**.
2. Check the drum map, disable unwanted pads and pick the parts to keep. Click **Rebuild** in the analysis window. It uses the filtered notes and the selected drum assignments. It keeps the original recording available as a muted reference. Export stems separately if needed.
3. **Local rebuild** uses fixed settings with no connection. To direct the sound yourself, try “Keep the syncopation, use a 909 kick on every beat, add an FM growl with a clean sub and lower the lead.” Click **Send to OpenAI** or **Send to Codex** in the Studio edition. Ask for a revision like “Keep the current kit and notes, remove the sub and lower the bass 2 dB.”
4. **Listen** renders up to 30 seconds locally. Stop transport first if you want to hear the draft alone. **Previous** restores up to five earlier versions. **Discard** clears the draft and keeps the original analysis for another attempt. A local variation changes timing, movement and sub settings, ignoring text in the box.
5. Save the current project before switching. **Create project** opens the reviewed parts on new tracks with a muted copy of the input. The DAW prompts before discarding unsaved work. Press **Space** to play and **Ctrl+Shift+S** to save a new project.

The proposal chooses native kits, a layered bass rack, an ARC lead, an optional sub, track levels, quantization and automation. Empty parts stay out. Kick and snare repair requires evidence of those drums in the transcription. Check breaks and syncopated rhythms by ear. Detection errors can survive, particularly in dense mixes.

For online Rebuild, the DAW sends tempo, meter, duration, drum map, counts, current arrangement settings and up to the first 256 detected notes per part at 96 ticks per quarter. A response can make up to 96 individual note edits, including additions and removals. Sound and groove settings apply across the entire selection. Use short clips for detailed changes. The model receives no waveform and cannot judge the original timbre by ear.

## Connect the shareable Windows edition

Press **9 → Add API key**. Enter your personal OpenAI API key in the masked dialog and choose **Use key**. By default the key lasts until you exit GHOVLZ. Check **Remember on this PC** to store it in Windows Credential Manager for this Windows account. Select **Key set** to replace it or **Forget** to remove both session and saved keys. Saving or forgetting a key does not change your environment variables.

The key indicator shows that a value is present. Account access is checked when you send a prompt. A session key takes precedence over a previously saved key until exit. The saved key takes precedence over the optional **OPENAI_API_KEY** environment variable. A key from that variable can become active again after **Forget**. For standalone distribution, never include keys, login files or prompts containing secrets. Use only trusted plug-ins. The default API model is **gpt-5-mini**. **GHOVLZ_OPENAI_MODEL** can select another Responses API model with strict function calling.

## Studio edition

This separate private build uses the local Codex CLI signed in with ChatGPT. It asks the CLI to check the sign-in before each proposal. It will stop if that sign-in is unavailable. Studio does not switch to API billing. Codex plan limits and data settings apply. It starts an ephemeral read-only task in a temporary directory with project instructions and tool integrations disabled. GHOVLZ accepts a structured music proposal and validates it locally before preview. Do not share your account or login data. See [Codex authentication](https://developers.openai.com/codex/auth/) and [non-interactive use](https://developers.openai.com/codex/noninteractive/).

## Sending requests

Click the description box and type or paste your request. Ctrl+A selects the text for replacement, Backspace removes the last character and Enter finishes typing. Choose **Send to OpenAI** in the shareable build or **Send to Codex** in Studio. API requests can incur charges. Example requests include

- “Give my double-tracked rhythm guitars a tight low end and soften harsh pick attacks. Leave amp tone intact.”
- “Make a three-device parallel-style drum chain with punch, subtle tape and restrained clipping.”
- “Create a dark stereo ARC pad with a slow attack, gently detuned oscillators and a filtered delay. Leave the sub centered.”

GHOVLZ submits a proposal request only when you click Send. A follow-up can include the last three successful prompt texts in this conversation. For sound design the app includes the native device catalog or selected native settings. For MIDI it includes timing, the requested part type and, when refining, prior generated note events. It does not attach recordings, track names, project files, external plug-in state or file paths. Anything you type in a sent prompt leaves the machine.

The shareable Windows edition uses the OpenAI Responses API with **store=false**, direct HTTPS and no system proxy. It accepts only structured proposals within local device and note bounds. No model tool is exposed for shell commands, arbitrary file access, recording, or loading external plug-ins. A discarded request may already have been billed. Conversation state is in memory and is cleared when you switch modes or open another project. Testing uses offline responses and fixed examples. Live service behavior requires an authenticated account.

[OpenAI API quickstart](https://developers.openai.com/api/docs/quickstart) · [Function calling](https://developers.openai.com/api/docs/guides/function-calling/) · [API key safety](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety)
