# Estimate Stratus 3.5 articulations from a GHOVLZ tab

Run this offline helper from the repository root with Python 3.10+ and NumPy. Use one part or two parts ordered left then right. Supply a GHOVLZ-TAB-1 performance chart, a constant tempo reference and a new results directory. The chart supplies grip pitches, markers, timing and sections. Use an aligned PCM WAV or a GHOVLZ project with an unwarped WAV clip. The project option uses the first clip on the numbered reference track. Track numbers begin at 1. The optional drum track helps flag masked picks.

```shell
python tools/infer_stratus.py "guitar.ghtab.json" "review" --project "project.json" --track 1 --drums 2
python tools/infer_stratus.py "guitar.ghtab.json" "review" --wav "mix.wav" --bpm 121 --offset 2.641775
```

Use the project quarter at WAV frame zero for --offset. WAV input must be mono or stereo integer PCM at 16, 24 or 32 bits, at least 22.05 kHz. Keep the reference and tab on the same timeline. Long recordings require memory for the decoded audio. The analysis works in memory without using audio devices or editing the project.

The helper writes Articulations.json and a self-contained Stratus review.html. It scores the decay of harmonic energy around each grip in 5 ms steps, attenuates center content for stereo references and compares abrupt endings on each side. Drum proximity, short dark decays and tab markers inform the articulation choice. The results are heuristics. Check passages with dense drums or doubled guitars by ear. The timeline and MIDI use 4/4 and constant tempo.

Open the review file and export one MIDI file per part. The page also saves cue sheets as CSV. Edits are local to the page and are lost on close. The original JSON is unchanged. For material below MIDI 40, the export raises the played notes on both tracks by the same amount to clear the default low effects keys. Set the Kontakt instrument Tune knob as shown above the table. Keep track transpose at zero. Check this against your loaded TACT map. Confirm the playable range for any unusual register. Verify note-off release settings and timing in your own instrument.

Default switches are 24 for sustain, 25 for palm mute, 28 for staccato and 30 for a new dead stroke. A release is a shortened note. One switch leads each grip on MIDI channel 1, followed by actual fretted pitches. Keep strum mode off. Use separate instruments for the two parts. The tool does not select exact strings in Kontakt or open the instrument. See the [Impact Soundworks manual](https://impactsoundworks.com/manuals/Shreddage%203%20Stratus%20Manual.pdf#page=32) for the reference layout.
