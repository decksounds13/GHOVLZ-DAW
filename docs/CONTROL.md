# Local DAW control on Windows

Control an open project from a script or a local agent without clicking, focusing, or reading a window. GHOVLZ still hosts the plug-ins and audio devices in the regular desktop session. The interface works while the window is minimized.

## Start a session

From the portable folder in PowerShell, launch the DAW with control enabled. Replace the example path with your project folder, or omit the `--open` argument and its path to use the showcase.

```powershell
& '.\GHOVLZ DAW.exe' --control --open 'C:\Music\My Song'
```

You can also append `--control` to the Target of a dedicated shortcut, outside the quotes around the executable. Closing the DAW closes the endpoint. Launch normally to leave it disabled. Only enable control if you trust the local processes running under your Windows account. They can start playback and change mixer levels, so check monitor volume before testing.

The PowerShell client works from the portable folder or repository root. If several DAWs are running, supply `-DawPid 1234` with the right process ID. Run `Get-Process -Name 'GHOVLZ DAW'` to see their IDs.

```powershell
$ctl = '.\tools\GhovlzControl.ps1'
& $ctl status
$page = (& $ctl tracks).data
$page.items | Format-Table id,name,db,pan,mute,solo
$track = $page.items[0].id
(& $ctl devices @{track=$track}).data.items
(& $ctl meter @{track=$track}).data
```

## Example edits

Choose your desired track ID from the listing first. Time is in quarter notes from zero, so in 4/4 a range of 16 through 32 starts at bar 5 and ends just before bar 9.

```powershell
& $ctl loop @{enabled=$true; start=16; end=32}
& $ctl seek @{q=16}
& $ctl track @{track=$track; db=-9; pan=0}
$fx = (& $ctl add @{track=$track; type='utility'}).data.id
(& $ctl params @{device=$fx}).data.items
& $ctl set @{device=$fx; param='gain'; value=-3}
& $ctl play
(& $ctl meter @{track='master'}).data
& $ctl stop
& $ctl undo
```

The last command reverses the gain edit. Transport commands do not create undo entries. The local undo command only reverses consecutive control edits to this project. An intervening manual edit ends that sequence. Normal DAW undo remains available. Save the project normally if you want to keep the changes.

## Commands

| Operation | Fields in the second argument | Result |
| --- | --- | --- |
| `status` | None | Name, play/record state, position, tempo and loop |
| `tracks` | Optional `offset` | Mixer strips including master |
| `devices` | `track`, optional `offset` | Device IDs and types on that strip |
| `params` | `device`, optional `offset` | Parameter IDs, bounds, steps, manual and effective values and automation activity |
| `presets` | `device`, optional `offset` | Native factory preset names |
| `effects` | None | Allowed native audio effect types |
| `meter` | `track` | Linear amplitudes for left, right, input and held peak. 1.0 is 0 dBFS |
| `play`, `stop` | None | Start or stop without toggling or rewinding |
| `seek` | `q` | Set playhead, in quarter notes |
| `loop` | `enabled` and optionally both `start` and `end` | Toggle or set the loop |
| `track` | `track` and one or more of `mute`, `solo`, `db`, `pan` | Set strip state. Gain is −60 to +6 dB. Pan is −1 to +1 |
| `add` | `track`, `type` | Append a native effect and return its ID |
| `set` | `device`, `param`, `value` | Set a native parameter in its own units. Existing automation still takes precedence |
| `preset` | `device`, `name` | Apply a native factory preset's parameter values |
| `bypass` | `device`, `value` | Set bypass on an existing device |
| `undo` | None | Undo the most recent consecutive local edit |

List commands with an offset return up to 32 entries. Pass the returned `next` value as `offset` while `next` is non-null. Use exact IDs from the listing. Mutations are blocked while recording or editing controls and during modal operations. This interface does not expose file operations, opening plug-ins, recording, arbitrary code or input simulation.

## Wire protocol

Connect to the local Windows message-mode named pipe `\\.\pipe\GHOVLZ.DAW.<pid>.v1`. The server grants access to the current account only and rejects remote connections. Send one flat UTF-8 JSON object per connection in a single write. Read one message, then close. Requests are limited to 4096 bytes and replies to 128 KiB. Use a new string `id` of at most 64 bytes per request. The last 128 IDs are checked for duplicates. The server releases stalled connections after three seconds. If a response is lost, query state before considering another edit.

```json
{"id":"agent-01","op":"meter","track":"master"}
```

Replies contain `id`, `ok`, `generation` and `revision` plus either `data` or `error`. Include `generation` and `revision` from a fresh status response to reject a write if the project or edit revision has changed. The client generates request IDs automatically. Use `-Raw` for a JSON response instead of a PowerShell object.

The DAW handles at most one request per UI update, including when minimized. Use low-rate meter polling. No pipe or JSON work runs on the audio callback.
