# Measure an envelope in ARC

Choose **Fit WAV** on either envelope, or **Wavetable → ADSR** on an ARC insert. Drop a WAV onto the panel or choose **Open WAV**. Pick a recording of a single note, including a little quiet audio before the attack and after the release. Analysis itself leaves the patch unchanged.

## Estimate the contour

1. Drag the blue boundaries in the overview to select one note. Release the mouse to recalculate the envelope. **All** selects the full recording.
2. Start with **Full range**. If other sounds obscure the note, click the band button to try **Low** (about 35–150 Hz), **Body** (170–1,800 Hz), **Air** (1.8–6.2 kHz) or **Vowel** (a narrow fourth-order band-pass centered on 700 Hz). These analysis filters do not isolate stems.
3. Compare the blue measured level to the mint ARC envelope. **Err** reports root mean square difference in percent of the normalized peak. Smaller errors indicate a closer match to the level contour. A close match cannot establish the original synth settings.
4. Drag the nodes from left to right to adjust the onset, attack peak, decay and sustain, estimated note-off in gold, and end of the release. **Refit** discards these manual changes. Changing band or selection also refits.
5. Choose **Apply amp** to set ARC's amplitude envelope or **Apply mod** to copy the contour into the modulation envelope. Both commands set attack, decay, sustain, release and three curve bends. One Undo restores the previous envelope. Save a patch to keep the settings.

**Gate** estimates the MIDI note length from onset to note-off. The analyzer leaves MIDI timing, gain and modulation routing unchanged. Match the length in the piano roll and audition the result. Release starts at the current level when you release the key, even if the decay has not finished.

## Shape a wobble

Select one pulse between the kick and snare and measure the Vowel band. Compare it with Body to check whether nearby drums or bass mask the movement. Apply the clearer contour to **Mod** and raise the filter envelope amount or wavetable **Env** depth. Compare the result with the source. If volume stays steady between pulses, leave the amplifier open and use modulation to create the movement. A repeating wobble may need LFO or lane automation in addition to ADSR.

## Limits

Use mono or stereo PCM or float WAV, 8–384 kHz, up to 90 seconds and 4,194,304 frames. Select at least 16 ms. Measurements combine channel energy so opposite stereo polarity does not cancel the note. The analyzer smooths short-term RMS levels and fits ARC's attack, exponential decay, sustain and release curves. This blurs very fast transients. Silence, overlapping notes, compression, reverb and sustained distortion can obscure the real gate or suggest a misleading release. The panel flags clipped selections and large residual errors. The measured trace and selection stay in the editor session.
