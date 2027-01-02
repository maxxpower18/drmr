# DRMR 1.2

DRMR is a MIDI drummer for iPad. Open the standalone app to audition grooves with its preview kit, or put the AUv3 MIDI effect before a drum sampler in your host. The host supplies tempo and transport. The sampler supplies the sounds.

[Download DRMR.ipa](https://github.com/maxxpower18/drmr/raw/refs/heads/builds/DRMR.ipa) · [Build and simulator checks](https://github.com/maxxpower18/drmr/actions/workflows/build.yml)

The builds branch updates after all checks pass on main. The IPA requires signing for your device. Install the app and its extension together, then open the app once before scanning for MIDI effects in your host. DRMR has its own identifier and preset folder. You can keep DRMXR and DR4MM3R installed alongside it.

## Try a verse and chorus

1. Select **Verse 1**, pick a genre, drummer and groove, then tap **Preview**. Move the pad right for more activity or up for more intensity. Double-tap the pad to return home.
2. Select **Chorus 1** and choose a busier groove. Set **Fill every (bars)** to **4**. You can switch fills **Off** or schedule one every **1, 2, 4 or 8 bars**. Tap **Fill** to request one during playback.
3. Open **Percussion**, tap **Percussion is off** to enable the second player, then try **Leave space**. Tap **Close** to return to the pad.
4. Open **Song** and tap Verse 1 and Chorus 1 in order. Set their lengths and drag the song to a track.

## Studio grooves and slots

DRMR 1.2 uses Studio for all 20 slots. Choose from 12 genres and 36 drummers. Each drummer plays 15 genre grooves and 10 personal patterns. The engine supports 4/4, 3/4, 6/8 and 12/8.

**Drummer to all** asks before applying the selected genre and drummer to all 20 slots. **Cancel** leaves the project alone. **Apply to all slots** keeps each slot’s pattern number, so a new drummer or genre may play a different groove. Slots that change drummer or genre start with fresh takes. Applying this change clears shuffle history for all slots. Slot names, locks, mutes, kick and snare steps, settings and percussion layers stay in place.

**Opening older work.** Earlier Studio-only projects, presets and favorites load with lane edits and pins ignored. Older fill intervals and slot export lengths above eight bars become eight. Open Sessions favorites and any project or preset containing Sessions slots, including mixed projects, in the previous version. Export the MIDI there to keep the original performance.

## Song

Open **Song** and tap slots in playback order, or use **Suggest** to build an arrangement from your slot names. Tap a section to edit it. Drag the body to reorder it or drag its right edge to change its length. In 4/4 and 3/4, edges snap to whole beats and each tap on **Beats** changes the length by half a beat (one eighth note). In 6/8 and 12/8, edges and the **Eighths** control both move by eighth notes. Use **Bars** for whole bars.

The timeline’s **+** and **−** zoom around the selected part. Drag the scrollbar to move along a long song or tap **Fit** to see it all.

### Put a fill before the chorus

1. In 4/4, add four bars of **Pre-Chorus** followed by four bars of **Chorus 1**. Select Pre-Chorus and tap **+ Fill only**. The inserted bar leaves three beats silent, plays a fill on beat four, then lands on Chorus 1. The chorus now starts at bar 6.
2. To keep the chorus at bar 5, shorten Pre-Chorus by one bar. To use an existing one-bar section as the transition, select it and change **Section type** to **Fill only**. Conversion keeps its place and length. **+ Silence** inserts a rest after the selection.
3. For a pickup on the **last eighth note**, leave the transition at one bar and reduce **Fill length** to half a beat. The rest grows to three and a half beats. Adjusting **Silence** changes the total length and moves the chorus with it.
4. Pick **Auto** or one of 18 styles. **Intensity** changes the force of the strokes and **Complexity** adjusts detail. Tap **Regenerate** for another take and **Lock** to disable regeneration. **Crash on landing** places a single crash at the start of the following groove, subject to its cymbal mute and percussion solo. With the host stopped, tap **Preview** to hear the approach, pickup and landing.

To hear the groove until the last eighth note of bar 4, set Pre-Chorus to three bars plus 3.5 beats. Set the following **Fill only** section to half a beat with **Silence** at zero. The chorus still starts at bar 5.

A song holds up to 48 sections of up to 64 bars each. A **Fill only** section ends with up to one bar of fill and replaces the preceding groove’s automatic exit fill. **Ending** adds a final bar for **One hit** or **Big finish**. Choose **None** to end at the section boundary.

Select a groove and open **Shape** to adjust energy and density, set **Percussion enters**, or **Ramp** over 1, 2, 4 or 8 bars. **Fill in last** reserves the last 1–4 beats for a fill. Enable **Play with my project** and choose a start bar to follow your host. Tap **Done** to close Song.

## Editing a slot

- **Shuffle** varies unlocked parts. Tap **Back** or hold **Shuffle** to return to an earlier take. Kick and snare have separate locks. Hats and cymbals share a lock, as do toms and percussion.
- Tap a part’s name to mute it or the triangle to hear it. Tap steps in the kick and snare rows to write your own hits. Tap high for accents, low for soft notes, or tap the same level again to remove a hit. Tap the **1-bar loop** label to switch to two bars. **Clear** empties the row and **Reset** restores the drummer’s part.
- **Percussion** adds Layla, Liv or Min to the current slot. Pick a pattern and choose **Independent**, **Leave space** or **Answer**. Adjust **Density** and **Intensity**. **New take** varies the rhythm. **Mute** silences the layer and **Solo** lets you hear its response to the main groove. Amber dots mark slots with percussion enabled. Tap **Perc on** to reopen the controls.
- Tap the star to save a groove. **Favorites** recalls it in any slot. **Presets** saves the complete setup and lets you load it with or without the kit map. The standalone app and plugin have separate preset lists.
- Outside Song, tap slots live or switch them with MIDI notes. **Kit map** sets the first slot key and switch timing. **Stop** immediately silences all notes. Tap a slot to restart.

## Match your sampler in Kit map

Open **Kit map**, select one of the nine basic drums, then tap its MIDI pad or turn on **MIDI learn** and play the note your sampler uses. **Hear it** auditions three velocities. Use the trim to balance that drum. **Reset balance** restores the main drum trims and velocity range. Tap **Save new** to keep the map.

Under **Extras**, tap **Add a drum** and name it. You can add up to eight sounds. DRMR suggests a part from the name. Check the part under the drum’s name or tap **Choose part** to change it. Assign the MIDI note your sampler uses and check that the extra is on. Changing the part keeps its pad assignment.

The four **Perc** parts work with the **Percussion** genre and the optional percussion layer. Mapping a stroke sends it to the extra’s pad instead of its usual drum. For example, map **Darbuka doum** and **Darbuka tek** to two different MIDI pads. Each unmapped stroke keeps its original kit sound and uses the usual substitute if needed.

| Part | Stroke | Example name |
| --- | --- | --- |
| Perc low | Bass or low drum | Darbuka doum |
| Perc open | Open or high tone | Conga open |
| Perc rim | Rim or slap | Darbuka tek |
| Perc time | Timekeeping | Riq |

**Shaker** and **Tambourine** default to their written parts. They sound when the groove calls for them. For a steady pulse, choose **Every beat**, **8th notes**, **Off-beats** or **16th notes** explicitly.

## Export MIDI

Choose **1, 2, 4 or 8 bars** for the current slot. Drag the teal bar to a host track or tap it to share the file. In **Song**, the drag exports the whole arrangement, including long sections, transitions and the ending.

**Export: All** combines both players. **Drums only** includes the main drummer, including any main percussion groove. **Percussion layer only** exports the second player. To put them on separate tracks, export once per player. Both clips use the kit’s MIDI channel.

## Keyboard shortcuts

With the editor focused, use the arrows to change slots, **F** for a fill, **D** to switch the drummer on or off, **S** to shuffle and **P** to stop. Shortcuts pause while naming items or learning MIDI.

## Development

C++20 and CMake 3.22 or newer are required. To run the engine checks without JUCE:

```sh
cmake -B build -DDRMR_PLUGIN=OFF -DDRMR_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Apple workflow builds JUCE 9.0.7, runs processor regression tests, renders the editor at tablet and compact sizes, packages the app and verifies the AUv3 inside a simulator host. App bundle `com.maxxpower18.drmr`, manufacturer `DrmR`, subtype `DRMR`.

See [NOTICE](NOTICE) for source revisions and third-party licensing, [LICENSE](LICENSE) for the project license, and Assets for the font licenses.
