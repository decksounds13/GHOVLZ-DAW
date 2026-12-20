# ARC wavetable layers

Open **Layers** in the wavetable editor. Each oscillator can store a stack of six processors with its own custom table. Changes affect the sound on release, so a slider gesture makes one undo step.

## Try a noisy vowel

1. Choose **Vowel Run** or a saw wave. Press **+ Noise / Drive / Vowel**. The processor order runs from the top down.
2. Hold a low note and scan the frame strip. The Noise layer blends in a repeatable noise cycle. Drive pushes it into saturation. The Vowel layer boosts several groups of harmonics. As the amount increases, the formants move through U, O, A, E and I.
3. Select **Vowel** and adjust **Start** and **End**. For a softer sweep, reduce **Mix**. **Flip ramp** reverses the direction and **Constant** matches the end to the start.
4. Press **Up** on Vowel to hear what changes when Drive follows the filter. Toggle **On** to bypass a layer. **X** removes it.
5. For a metallic tone, try **+ Layer → Resonator** after Drive. This applies unevenly spaced harmonic peaks and phase shifts to a single cycle. It does not produce a reverb tail.

## Work on one section

Select a frame on the strip, then Shift-click another frame. Open Modifiers, select a layer, and click **Use range**. Its ramp applies only to those positions. Without a range, **This frame** limits the processor to the current position. **All frames** resets the span. Purple shows the original wave and mint the result.

## Keep the source editable

**Edit source** temporarily bypasses the whole stack and returns to the original keyframes for drawing, formula generation, spectral edits and morph changes. Reopen **Modifiers** and click **Hear result** to reapply the stack. A change to a layer also returns to the processed result. Source mode persists if you save while editing.

**Flatten** renders the result and removes the stack. Save a patch first if you want both versions. The project and ARC preset store the original samples and recipe. WAV export writes what is currently playing, including dry samples if Edit source is active. Loading a whole replacement table replaces its previous stack.

Noise, filters and the resonator run when the table is built. Their frequency features follow the oscillator pitch. Use the synth's filter or an effect after ARC for a cutoff in fixed Hz or a time-based tail.
