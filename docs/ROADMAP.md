# GHOVLZ DAW roadmap

**Native desktop first.** The C++20 engine owns playback, recording and DSP. The shared SDL3 window handles desktop input. Windows draws with Direct2D where available. The software canvas provides the fallback and deterministic screenshot path. A shared GPU renderer such as Skia is a future evaluation.

## Studio assistant

Press **9** or choose **Assistant**. [Split stems and Mix to MIDI](MIX_TO_MIDI.md) run locally. The first three audio stems are drums, bass and remaining music. The [0.21 Windows assistant](ASSISTANT.md) creates chains and ARC patches, refines native parameters and FX order, and generates MIDI with an optional user-provided OpenAI key. Changes have a review step and one-step undo. Generated notes can be auditioned with stock instruments and saved to MIDI. Further work includes preview through the selected instrument, audio generation, isolated vocals and third-party control.

The examples below describe workflow goals. Output formats, providers, controls and the order of delivery are open for discussion.

| Planned tool | Example request | Proposed result | First acceptance check |
| --- | --- | --- | --- |
| Stem splitting | “Split this mix into vocals, drums, bass and other.” | Separate audio tracks grouped under the source, with solo and mute for comparison. | All stems match the selected range and start on the same sample. Keep the original intact and avoid doubled playback. |
| Audio to MIDI | “Turn the bass stem into an editable MIDI part.” | A MIDI clip with pitch, note timing, length and velocity. Further work includes chord transcription, instrument separation and confidence editing. | The first note retains its position even for a trimmed clip. Audition raw timing before applying optional quantization. |
| Prompt to MIDI | “Write a four-bar D minor bassline with space on beat one.” | A new take using the selected instrument, project tempo, meter and target range. | The take fits the selected bars, previews in context and leaves the previous take available. |
| Prompt to audio | “Make a two-bar brushed drum loop at this tempo.” | A project-owned WAV and an aligned audio clip, with alternatives available to audition. | The loop ends on the bar boundary and reopens without the generator. |
| Effect control | “Ease off the compression on the lead vocal.” | Show which device and parameters will change, with old and proposed values and an A/B preview. | Resolve the actual track and parameter IDs, respect ranges and automation, and undo in one step. |
| Effect chains | “Build a wide tape echo for the lead and place EQ before it.” | Preview an ordered list of devices, settings and routing. Support adding, moving, bypassing, replacing and saving chains. | Preserve existing devices by default, flag unavailable plug-ins, and revert the full edit together. |

### First end-to-end workflow

1. Select eight bars of audio and split the bass from the mix.
2. Audition the isolated bass, then transcribe it to a new MIDI clip at the same timeline position.
3. Ask for a variation over the last two bars and compare the two takes.
4. Preview a compressor and saturation chain, adjust the settings, then apply or discard the changes together.

### Suggested implementation order

1. **Editing foundation** — stable track, clip and device IDs, range selection, project revisions, grouped undo and redo, and a temporary audition path.
2. **Offline audio tools** — cancellable jobs with progress, temporary media cleanup and project import. Test stem timing, silence, overlapping notes and tempo changes with short reference recordings.
3. **Prompt generation** — common preview, regenerate, keep and discard controls for MIDI and audio. Store accepted media locally. Make seed and model metadata optional.
4. **Agent actions** — translate requests into a list of typed project edits. Resolve targets against a snapshot, show ambiguities and validate edits again before applying. Start with native devices, then evaluate hosted plug-ins.
5. **Combined workflows** — allow one request to chain analysis, generation and effects. Preview cost, missing dependencies and intended changes before committing.

### Decisions still open

- Which stem sets and transcription modes matter most for the first release?
- Which functions must work offline? If remote jobs are supported, what audio or MIDI may leave the machine, with what consent, retention and cost limits?
- Should changes always require confirmation, or can users permit specific edits within a selection? How should automation conflicts be handled?
- Which providers, model licenses and commercial output rights fit the product? What latency and CPU, GPU and memory budgets are acceptable?

### Engineering guardrails proposed for the first prototype

Keep inference, file access, network traffic and plug-in discovery off the real-time audio thread. Pass immutable inputs to workers. Return candidate media or a validated edit list to the application. If the project changes during a job, ask the user to review the new target. Cancellation, stale results and missing plug-ins should leave the session playable.
