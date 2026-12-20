# Guitar tab and fretboard

Use **Guitar** at the bottom of Arrange or **Alt+G**. Drag the divider to resize the dock. Double-click the divider to reset its height. The dock remembers its height and zoom independently of the mixer, piano roll and devices.

## Hear the part

1. Select the part you want to practice. Click **Hear tab**. While the transport is running, playback joins at the current position. When stopped outside the part, the first note is the starting point.
2. Click the sound name or **Sound**. Choose **Sampler** for the electric and nylon guitars or **ARC** for synthesizer patches. The arrows step through presets. Select a bank in ARC, then click a preset on a wide display. **Done** returns to the scrolling notes.
3. Set **Level** for the guide. **Solo** isolates it at the monitor output. This leaves project solo buttons, the guitar input, NAM and the master chain unchanged. The project meters show the mix upstream of the guide.
4. Click **Tab on** to silence the guide while playback continues. Press **Space** to stop the transport. Starting a take or closing the dock also turns the guide off. Tab playback stays out of takes and mix exports.

The monitor plays the displayed frets, follows loops and retriggers a held chord on a seek. Pick attacks spread slightly across strings. PM and cut markings shorten the notes. Muting is approximated by timing and the envelope.

To play a guitar as a regular instrument, find **Sampler** in the library and choose **Clean Electric Guitar**, **Spanish Nylon Guitar**, **Muted Electric Guitar** or **Nylon Swell**. Place it on a MIDI track. The last two presets use different envelopes on the same recordings. The sampler plays up to 32 voices. Notes outside the recorded range use pitch shifting. Keep all three WAVs beside the other bundled assets.

## Play through the track's NAM tone

1. Select Guitar L or Guitar R. Open **Guitar** with **Alt+G** and click the current sound.
2. Choose **Sampler**, then **DI + Track NAM**. Press **Hear tab**. To compare, switch to **Clean DI Guitar** while the song plays. Use **Solo** to isolate the guide. On a small display, use the preset arrows.
3. Switch parts to load the corresponding track's tone. After editing NAM, toggle the guide off and back on to refresh it.

The guide loads a separate instance of the active Neural Amp Modeler VST3 on the track linked to the displayed tab. A generated tab uses the selected track. The copy needs both a local model and a cabinet IR. This was tested with NAM 0.8.2. If the plug-in or either file is unavailable, the amped monitor stops and shows the reason. The portable contains the sampled guitar. It uses your existing NAM installation, amp and cab.

The guide uses NAM's saved settings and insert trims. It plays in the center through the tab monitor, independently of the live guitar input, channel pan, automation, other effects and master. Recording silences it. To print the sound in a mix, put **Clean DI Guitar** on a MIDI track, then Ctrl-drag the configured NAM insert after Sampler.

The DI comes from a direct bridge-pickup recording. Each pitch zone cycles four picks, with separate soft and hard recordings through MIDI note 65. The electric preset from 0.40 already has clean amp processing. Use the DI preset when adding your own amp.

## Set the appearance

Choose **Neck** in the dock. Keep one part visible at a time.

- Switch between six-, seven- and eight-string guitars, four- through seven-string basses and Bass VI. The tuning selector includes Drop D, Drop A, Drop E and high-C bass. The instrument choice applies to the displayed part for this session. **Reset** brings back its original tuning and exact chart grips.
- The default is **Realistic** with **Rosewood** and all 24 frets. Choose **Modern** for even spacing. Both styles use the same display. Under Realistic, set **Finish** to Rosewood, Maple or Ebony. The three wood finishes use orthographic Blender renders with individually modeled strings. The host draws position markers over the image at playback time.
- Choose finger numbers, pitch names or fret numbers under **Dots**. The **Frets** row selects 8, 12, 16 or all 24 frets. A new layout starts with 24 frets. The neck follows your position and widens the view when needed to fit a chord.
- Close the options with **Done**. The display style, finish, dot style and visible fret count are saved with the desktop layout.
- Retuning preserves the pitches, seeks a nearby fingering and reports unsupported notes. It leaves the MIDI and sound alone. To map a bass MIDI clip on an empty chart, choose the bass tuning before mapping it.

## Follow a part

The dock displays one part. Selecting a matching guitar track follows its chart. The part buttons select the corresponding track when stopped or playing. While recording they only change the chart. Arming, monitoring, mute, solo, pan, insert settings and audio are untouched.

The tab moves under a fixed vertical line using the arrangement playhead in quarter notes. Numbered strings are shown high to low, matching common guitar tab. A number on the tab is a fret. The line after it shows the hold. Colored notes are sounding according to the chart. A dim shape marked Next previews the following grip during rests. By default the dots on the neck show suggested fingers from 1 (index) to 4 (little). Repeated finger numbers suggest a barre. Zero means play the open string and x means leave it silent. The display reads the chart, without listening to the input or identifying the player's actual fingers.

- Use the mouse wheel over the tab or the plus and minus buttons to adjust horizontal spacing.
- Click a number to seek, or use the section arrows. The left arrow returns to the start of the current section and a second click steps back. Seeking is blocked during recording.
- For a take, choose the chart, arm the guitar, set a count-in if needed and press R. Press Enter to stop. Loop returns and transport jumps update the display immediately.

## Make a chart

From a pitched Assistant MIDI draft, choose **Guitar tab**. Alternatively, select a MIDI clip and press **MIDI** inside the dock. The preview uses standard tuning on an empty chart or the loaded chart's tuning. It groups attacks separated by less than 0.035 quarter notes, favors compact shapes and tells you how many pitches fit. Fingerings and holds are a playable reduction. The generated preview stays in the current session. Repeat the command after editing the clip. No MIDI or audio is added or changed by this command.

## Load a prepared chart

Drop a .ghtab.json file onto the main window. To reopen it automatically with the project, keep a copy named **guitar.ghtab.json** beside project.json. When moving the project or saving a new copy, include the chart alongside it. The chart is read separately and contains no sound or executable code. If you change the arrangement, update the chart to match.

An assistant can supply a chart using this format. The four to eight open pitches and fret arrays run from the lowest string to the highest. Each event gives the start in absolute project quarter notes, duration in quarter notes, one fret per string (-1 to skip, 0 open, 1 through 24 fretted), chord name and an optional technique cue. Sort events by start. Group simultaneous notes into one grip, and end each grip before or at the next attack. Use a matching track name or an optional trackId. Give each part a unique name.

```json
{
  "format": "GHOVLZ-TAB-1",
  "title": "Drop D study",
  "tuning": [38, 45, 50, 55, 59, 64],
  "sections": [[4, "Verse"], [8, "Chorus"]],
  "parts": [
    {
      "name": "Guitar L",
      "events": [
        [4, 1.5, [0, 0, 0, -1, -1, -1], "D5", "PM"],
        [6, 1.5, [3, 3, 3, -1, -1, -1], "F5", ""],
        [8, 4, [5, 5, 5, -1, -1, -1], "G5", "ring"]
      ]
    }
  ]
}
```

