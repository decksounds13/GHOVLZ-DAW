# Project format

A GHOVLZ project is a folder. Version 1 of the format is what `Project::saveToFolder` writes and `Project::loadFromFolder` reads. There is no ValueTree and no XML.

```text
MySong/
  project.json
  audio/<media-id>.wav
```

`project.json` is UTF-8 JSON, indented. Audio files are stereo or mono 24-bit PCM WAV at the media's own sample rate. The engine plays them at the project rate.

Normal saves replace the manifest after writing new media. One prior manifest is retained as `project.previous.json`. Existing media with different samples is preserved under its current path. A replacement receives a numbered filename. Read the file path in the manifest rather than deriving it from the media ID. Unreferenced WAVs are retained.

The optional `fixedLoop` flag protects a user-defined selection from automatic length changes. Tracks store `inputSource` and `monitoring`. A mono playback choice is stored in `recordedSource` on the clip. Both channels remain in the stereo media file.

## Root object

| Field | Meaning |
| --- | --- |
| `format` | Integer. `1` for this version. |
| `name` | Project name. |
| `bpm` | Quarter-note tempo. |
| `timeSignature` | `[numerator, denominator]`, for example `[4, 4]`. |
| `loop` | Whether transport loops. |
| `loopStart`, `loopEnd` | Loop range in quarter notes. |
| `playhead` | Transport position in quarter notes. Bar 1 beat 1 is `0`. |
| `metronome` | Boolean. |
| `metronomeLevel` | Linear click level. |
| `scenes` | Array of scene names, in slot order. |
| `markers` | `{name, quarter, color}`. `color` is `#RRGGBB`. |
| `macros` | Eight numbers, the performance macros. |
| `master` | The master track, same shape as a track. Not inside `tracks`. |
| `tracks` | Audio, MIDI, group, and return tracks. |
| `midiBindings` | Optional project mappings. Each entry stores a zero-based `channel` (0–15), `cc` (0–119) and an automation target `id`. One assignment per target and channel/CC pair. |
| `automation` | Lanes. A lane id looks like `track:<track-id>:gain` or `track:<track-id>:pan`. Points are `{q, v}` in quarter notes and the parameter's own unit (decibels for gain). |
| `media` | `{id, file, sampleRate, channels}`. `file` is relative, `audio/<id>.wav`. |

## Track

`type` is `audio`, `midi`, `group`, `return`, or `master`.

Also stored: `id`, `name`, `output` (usually `master` or a group id), `volumeDb`, `pan` from -1 to +1, `mute`, `solo`, `arm`, `color`, `devices`, `clips`, `slots`, `sends`.

A send is `{target, db, pre}`. `pre` true taps the signal before the fader.

Audio, MIDI and group tracks can route through nested groups up to 16 levels. Unknown, cyclic and invalid output paths fall back to Master.

A slot is a clip or JSON `null`. Slot index matches `scenes`.

## Clip

`id`, `name`, `startQ`, `lengthQ`, `offsetQ`, `mediaId`, `color`, and `notes`. A note is `{startQ, lengthQ, pitch, velocity}` with pitch as a MIDI note number and velocity from 0 to 1. Note times inside an arrangement clip are relative to the clip start. Audio clips name a `mediaId`.

The editor preserves notes beyond a trimmed MIDI clip boundary. Extending the clip makes them available again. A tempo change rescales unwarped audio length, source offset, fades and clip-local automation in quarter notes to preserve timing in seconds. The start beat stays fixed. These edits use the existing version 1 fields.

Audio clips can also store `fadeInQ` and `fadeOutQ` as lengths in quarter notes. Missing lengths default to zero. Fades follow clip time. The optional booleans `powerIn` and `powerOut` switch the respective edges from linear to equal-power curves. Manual fades are independent edges. A linked crossfade adds optional `linkIn` and `linkOut` objects with `peer`, `restoreQ` and `restorePower`. Reciprocal clip IDs identify a linked pair on one track. The stored edge values let the editor restore the earlier fade when the clips separate. Older projects keep their unlinked fades. If their combined duration exceeds the clip, the editor scales the two fades to fit. Splitting retains fades at the original outside edges and leaves both new inside edges unfaded. The source audio file is unchanged.

Layout preferences live in the desktop user's `layout-v1.conf`, independently of the project file.

## Device

`id`, `type`, `name`, `bypass`, `pluginPath`, `state`, `params`, `inputTrim`, `outputTrim`.

The optional trims are in dB, default to zero and are limited to −36 through +18. Bypassing an insert also bypasses its trims. Meter readings are transient.

An `arc` device uses the same parameter map. Its `order` selects one of the 24 permutations of Drive, Chorus, Delay and Reverb. The standalone `.arc.json` file contains `version` (1), `name` and a complete `params` map. Rack trims and device bypass stay with the project.

`type` is a native id (`eq`, `dyn`, `compressor`, `limiter`, `gate`, `saturator`, `filter`, `delay`, `reverb`, `chorus`, `flanger`, `phaser`, `utility`, `analyzer`, `wavetable`, `sampler`, `drumrack`, `arpeggiator`, `chord`, `velocity`) or `vst3`.

`params` is a map of parameter id to a plain number. EQ band ids are `onN`, `typeN`, `freqN`, `gainN`, `qN` for N from 1 to 8, plus `phase`, `side`, `sideAmt`, `sideHp`, `sideLp`, `lfoRate`, `lfoDepth`.

`state` stores a VST3 processor stream as base64, or `V3:<processor>:<controller>` for separate base64 streams. Windows x64 VST2 devices use type `vst2` and keep their DLL path in `pluginPath`. When available, their current preset is stored as `V2:<unique ID>:<base64 preset>`. Each decoded part is limited to 32 MiB. Normalized VST2 parameter keys use the zero-based index, such as `p0`. Host parameter values in `params` apply after private state so an active automation curve cannot replace a saved manual setting. Native devices keep their values in `params`.

## Round trip

A project lane uses `track:<track-id>:gain`, `track:<track-id>:pan` or `device:<device-id>:<parameter-id>`. The reserved device keys `@input`, `@output` and `@bypass` address trims and bypass. Clip objects and session slots may also contain an `automation` array with the same targets and times in quarter notes from the clip start. Media offsets never shift an envelope. Optional `enabled` defaults to true. The optional point property `curve` ranges from −1 to 1, defaults to zero and bends the segment to the next point. Discrete controls hold the previous value.

Active clip points override that target for the clip interval. Ungoverned targets follow the project lane or the manual setting. Preset values are stored separately from playback overrides. The preset menu writes the complete device parameter map to the song. No preset file is needed to reopen it.

Saving and loading restores tracks, devices, parameters, clips, notes, scenes, markers, automation, macros, and the audio files. The test `project round trip` covers a track volume and an EQ gain. `offline wav render` writes a 24-bit stereo 48 kHz file from the showcase project.
