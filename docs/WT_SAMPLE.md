# ARC sample slicing

Choose **WT → Slice** on a main oscillator. Click **Open WAV** or drop a WAV on the open slicer. WAV drops on the ADSR panel load the analyzer. Outside Slice and ADSR, the normal Import button and WAV drops load cycles directly.

## Find the part you want

- Blue shows the source waveform and gold shows a smoothed RMS contour. Use the contour to find the start of a hit, its body and where it dies away. The contour adapts to zoom.
- Drag on the waveform to move the closest green edge. Shift-drag to move the selection without changing its length. Right-click to select everything.
- **Zoom in** fits the selection. **Zoom out** shows the whole recording. Wheel over the waveform for finer zoom.
- Drag Start or End for a broad edit. Wheel over either control to adjust by one sample, or Shift-wheel to adjust by 64.
- **Hear source** previews the first four seconds of the selection. **Fit ADSR** passes the chosen interval to envelope analysis. Select a single note including the release for the most useful estimate. Other notes and drums can change the result.

## Extract cycles

| Mode | Best for | How it works |
| --- | --- | --- |
| Pitch | A single clean note with changing pitch | Finds a local period and ignores windows without a reliable pitch. |
| Fixed | An existing table or a known period | Takes complete, non-overlapping windows of the chosen length. |
| Sliding | A noisy bass, vowel or changing texture | Distributes windows from the first to the last complete start position. Adjacent windows can overlap. |
| Single | A hand-selected cycle | Fits the whole selection to the currently selected frame. |

**Window** controls the period in samples. The frequency shown assumes one cycle per window. Drag for large changes or use the wheel for single samples. **Key limit** caps the number of stored keys at 256. The lilac ticks show window starts and a shaded block marks the current window in Fixed and Sliding modes.

**Align** rotates each cycle to a strong rising zero crossing. **Fix seam** blends the edges of the cycle to reduce clicks. **Normalize** brings each cycle to peak level individually. Leave it off to retain differences in loudness.

## Listen and apply

Drag the thumbnails to inspect frames and choose the starting position. **Hear table** sweeps through the raw table at A2 for two seconds. The piano still plays the current instrument, including its filters and effects.

**Apply table** replaces the selected oscillator's custom slot in one undo step. In Single mode, **Apply frame** changes just the chosen frame. For a layered table, switch to source editing or flatten it before changing a single frame.

Close leaves the current table alone. The editor keeps the working selection in memory so you can reopen Slice to try other settings. Save an ARC patch or project to retain the applied cycles. The original sample and slice settings are not embedded in the patch.

Slice accepts the same WAV files as Import. Mono and stereo PCM or floating-point files are supported up to 64 MiB and 4,194,304 samples per channel. Stereo is mixed to mono.
