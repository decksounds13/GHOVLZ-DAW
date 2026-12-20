# Devices and plug-ins in GHOVLZ 0.49

For [Automation Listen](AUTOMATION.md), click **Auto Listen** beside **Auto Rec** or right-click the title bar of a hosted VST3 window and choose **Automation Listen**. Touch a control to focus its lane. If the plug-in reports only movement, use its matching GHOVLZ rack knob for a click without changing the sound.

Choose **Presets** in the Library or Add device picker to search native factory sounds. Adding one creates a new device initialized from the patch. Tags and favorites belong to that patch. Use the existing module menu to change its preset in place.

## Search and tags

The left Library combines native instruments and effects, MIDI tools and scanned VST2 and VST3 devices. Use **All**, **Native**, **VST** and the favorites star to narrow results. The Add device picker uses the same list, search, tags and favorites. Blocked or failed modules stay in **Manage plug-ins**.

Press **Ctrl+F** or **Ctrl+Shift+F** to focus the search field. If the Library is hidden, the shortcut opens it. Use **7** or **Library** to show or hide it without changing workspaces. Drag its right edge to resize. The width and visibility save with the layout. Use **Page Up** and **Page Down** while searching to move through long lists.

Combine terms in any order. Try `#synth fm` for ARC or `ott` for MB Dynamics. A leading **#** restricts a term to tag prefixes. A search for `#dyn` includes devices tagged `#dynamics`. Plug-in searches also match vendor, format, category and file path. Click a suggestion or press **Tab** to finish the last term. Use **Up/Down** and **Enter** to insert a result. **Ctrl+Backspace** clears the field.

Click a star to save a favorite. Click **#** on a device to manage its tags. Type a new tag and press **Enter**, or choose a suggested tag before adding it. Click an existing tag to filter by it. The **x** removes a custom tag. Built-in tags are read-only. Each device accepts 16 custom tags of up to 24 characters. Spaces become hyphens.

Native favorites and custom tags save in your user profile in `device-library.json`. Tags apply across projects and instances. Native tags follow the device type. Plug-in tags follow the module path, so moving a plug-in file can require retagging it.

## Drag from the Library

Click a result or press **Enter** while searching to insert on the selected channel. Drag the name onto an Arrange track header or lane, Session column, Mixer strip, or channel above the Devices rack. A purple preview names the channel and slot. In Piano roll, Perform and Assistant, drag toward the temporary row of channel names at the top. Scroll during a drag to reach hidden channels.

Drop on a rack boundary or the top or bottom half of a Mixer insert to pick the slot. Otherwise native MIDI tools go first and other devices go last. Stop recording before inserting. **Esc** cancels. **Ctrl+Z** undoes the insertion. If a plug-in disappears during a scan, a pending drop cannot substitute a different module.

## Move or copy a device

Drag a rack title onto a track header, arrangement lane or Devices channel. In Mixer, drag an insert to another strip, including returns or Master. Drop above or below the middle of an insert to choose the slot. Dropping elsewhere on a different channel appends. Hold **Ctrl** to copy, including within a chain. The preview shows the destination and slot. **Esc** cancels and **Ctrl+Z** undoes a completed transfer. Stop recording before moving devices.

A move keeps the device ID, track automation and learned MIDI controls. A copy gets independent settings and track automation. Only the original keeps learned controls. Copies on the same track also copy clip envelopes. Across channels, clip envelopes stay on the source clips and become inactive there if their device moves away. Plug-in transfers use the same state support and limits as project saves.

## First scan

1. Click **+ Add folder** and choose a trusted VST folder. Repeat for other locations. GHOVLZ checks subfolders automatically and skips directory links.
2. Leave **Also scan standard system folders** checked to include the locations marked **System**. Uncheck it to search only your custom paths. The excluded paths stay visible so you can review them.
3. Choose **Start scan**. The first scan runs in the background, and future launches check for new or changed files. You can close the browser while it works.
4. To work without scanning, choose **Skip for now**. GHOVLZ saves your folder choices and leaves startup scanning off. Open **Settings → Manage plug-in folders** when ready.

After setup, changing the folder list refreshes the catalog. Removing a folder leaves the files on disk. The **Auto scan on startup** switch controls what happens at launch. Settings, favorites, the block list and the cache live in your user profile, separate from projects and the portable executable.

## Find a plug-in

Select a track and press **Ctrl+Shift+P**, or click **+ Plug-in** in its device rack. Press **Ctrl+F** and type a name, vendor, category, path or format such as VST2. Click a vendor or category filter to open its menu. Use the arrow keys and **Enter** to choose, or **Esc** to dismiss. Page Up and Page Down move through long lists. **Clear filters** resets the search. Click the star to save a favorite.

Use **Up/Down** to highlight a result and press **Enter**, or click **+ Insert**. To insert at a particular position, click a rack gap or use **Add device → Position**, then choose **Browse VST plug-ins**. Check the channel and destination at the top. Drag the device title to reorder it later. The rack exposes host parameters, bypass and trim. Use **Open** on a rack device to show its VST2 or VST3 window when available. For MIDI instruments use a channel with a MIDI source.

## Multi-output instruments

1. Insert the VST3 instrument on a MIDI track. Set the output destinations in the instrument's mixer. Its first output plays through the MIDI track and any effects after the instrument.
2. Click **Outs** to add audio returns for the remaining buses. For stereo pairs, output 2 is 3/4 and output 3 is 5/6. Each return keeps its plug-in bus number when you rename or reorder tracks. Clicking **Outs** again fills in missing secondary buses.
3. Mix each output independently with its own fader, pan, inserts, sends, mute and solo. Route the MIDI track and returns to a group to control the whole kit. Arm the MIDI track to record notes.

Projects with an explicit first return keep that strip and their original kit-wide source mute and solo. To move the first pair onto the instrument track, save a copy, transfer any processing, routing and automation from that first return, then remove just that return. Keep the instrument's output assignments unchanged. Save and reopen the copy to verify the sound.

### Mono sources

Open the strip's **I/O** or **Out** selector in Mixer. For an instrument or a plug-in return, the **Channels** row applies to just that output before the strip's downstream effects. Leave overheads, rooms and other stereo signals on **Stereo**. For a kick arriving only on the left, select **Mono L**. Use **Mono R** for the right side. Either copies one channel at unity to both sides, so the strip pan can place the signal in the mix. **L + R** averages both channels. A silent side reduces the average by 6 dB and opposite polarities can cancel.

For a guitar on interface input 1, select the 1/2 pair in Audio settings, then **Mono 1** on the audio strip. Choose **Auto** and arm that strip to monitor through its effects. **Off** lets you record while monitoring at the interface. The channel choice is saved with each take. Changing inputs later leaves earlier takes intact.

### Instrument recall

Some instruments expose MIDI controller events as VST3 parameters. An untouched controller can read zero even when the patch is audible. GHOVLZ 0.37 compares controls with the loaded plug-in before sending changes, including when opening an editor. Saved overrides and active automation still apply. A patch saved with a muted internal mixer may need its original instrument snapshot restored.

Each instance has its own output buses. A drum template can leave a label like KICK IN on a separate bass instrument's first stereo pair. Check the instrument header, its output meter and the receiving strip before changing a global template. Solo leaves the Master mute setting unchanged.

## Scan controls

- **Scan** checks for new, changed and removed files. **Rescan all** also probes unchanged files. Each VST3 package is treated as one module.
- **Cancel scan** stops discovery. You can scan again later.
- Review **Blocked** for failed plug-ins. Crashes and timeouts stay blocked across rescans. After fixing or updating a plug-in, click **Retry**. Unrelated DLLs are ignored.
- Keep `GhovlzPluginScan.exe` beside the DAW. The scanner runs third-party code in a separate process to contain scan crashes. Only choose folders you trust. Inserted plug-ins run inside the DAW.

## Windows x64 preview limits

This build supports 64-bit VST3 and legacy VST2 DLLs. It has no 32-bit bridge or VST2 shell enumeration. The VST3 host selects the first audio class in each module. Legacy processing uses mono or stereo audio and incoming short MIDI events. Additional output buses and plug-in-specific tempo sync may be unavailable.

Save and export capture supported VST2 preset chunks and VST3 processor and controller state up to 32 MiB per part. A slow plug-in can briefly interrupt playback during a save. Inserting or reordering devices keeps existing live processors. Save private editor changes before undo, project reload or another full graph rebuild. Keep a vendor preset for valuable sounds, especially when the plug-in uses larger state or whole banks.
