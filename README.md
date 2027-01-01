# DRMR 1.1

DRMR is a MIDI drummer for iPad. Open the standalone app to audition grooves with its preview kit, or put the AUv3 MIDI effect before a drum sampler in your host. The host supplies tempo and transport. The sampler supplies the sounds.

[Download DRMR.ipa](https://github.com/maxxpower18/drmr/raw/refs/heads/builds/DRMR.ipa) · [Build and simulator checks](https://github.com/maxxpower18/drmr/actions/workflows/build.yml)

The builds branch updates after all checks pass on main. The IPA requires signing for your device. Install the app and its extension together, then open the app once before scanning for MIDI effects in your host. DRMR has its own identifier and preset folder. You can keep DRMXR and DR4MM3R installed alongside it.

## Try a verse and chorus

1. Pick **Verse 1** and leave the library on **Studio**. Choose a drummer and a groove. Move the XY pad right for more activity or up for more intensity.
2. Pick **Chorus 1**, switch to **Sessions** above the genre grid, and choose Rock, Ash and First Light. Open **Touch** to enable four-pass evolution. Try another fill style and compare passes A through D.
3. Use **+ Perc** for a second player. Try **Leave space** so the percussion responds to the main drummer. Open **Lanes** and pin the kick before shuffling.
4. Open **Song** to combine the two slots. Use **Shape** for a ramp into the chorus. Drag the song handle to the host for a single MIDI clip.

## Two libraries, one performance

| Library | Players | Written scores | Choices per player | Playable selections |
| --- | ---: | ---: | ---: | ---: |
| Studio | 36 | 540 | 25 | 900 |
| Sessions | 39 | 780 | 30 | 1,170 |

A selection pairs a drummer with a score. Some scores are shared within a genre. Each of the 20 slots remembers its library. Both libraries feed the same kit, lane editor, percussion layer, arrangement, MIDI scheduler and export.

**Studio** uses the DRMXR 3 engine. Its native grooves and fills support 4/4, 3/4, 6/8 and 12/8. **Touch → Evolve** keeps the first 16 bars and varies touch and timing over the next 16. Choose a 32-bar export to capture both passes.

**Sessions** uses DR4MM3R 1.8.1’s two-bar scores, individual player profiles and original fill engine. Its written 4/4 scores adapt to the other supported meters. **Touch → Evolve** plays four 4-bar passes over 16 bars. Under **Pass**, choose a letter to repeat that interpretation or return to Automatic. This chooses variation, while **Pin** captures exact lane events. **Fill style** offers Auto and 18 orchestrations. Sessions fills occupy up to the last two beats of a bar. Longer transition windows retain the groove before the fill.

## Song

Open **Song** and tap slots in playback order, or use **Suggest** to build an arrangement from your slot names. Tap a section to edit it. Drag the body to reorder it or drag its right edge to change its length. In 4/4 and 3/4, edges snap to whole beats and each tap on **Beats** changes the length by half a beat (one eighth note). In 6/8 and 12/8, edges and the **Eighths** control both move by eighth notes. Use **Bars** for whole bars.

The timeline’s **+** and **−** zoom around the selected part. Drag the scrollbar to move along a long song or tap **Fit** to see it all.

### Put a fill before the chorus

1. In 4/4, add four bars of **Pre-Chorus** followed by four bars of **Chorus 1**. Select Pre-Chorus and tap **+ Fill only**. The inserted bar leaves three beats silent, plays a fill on beat four, then lands on Chorus 1. The chorus now starts at bar 6.
2. To keep the chorus at bar 5, shorten Pre-Chorus by one bar. To use an existing one-bar section as the transition, select it and change **Section type** to **Fill only**. Conversion keeps its place and length. **+ Silence** inserts a rest after the selection.
3. For a pickup on the **last eighth note**, leave the transition at one bar and reduce **Fill length** to half a beat. The rest grows to three and a half beats. Adjusting **Silence** changes the total length and moves the chorus with it.
4. Pick **Auto** or one of 18 styles. **Intensity** changes the force of the strokes and **Complexity** adjusts detail. Tap **Regenerate** for another take and **Lock** to disable regeneration. **Crash on landing** places a single crash at the start of the following groove, subject to its cymbal mute and percussion solo. With the host stopped, tap **Preview** to hear the approach, pickup and landing.

To hear the groove until the last eighth note of bar 4, set Pre-Chorus to three bars plus 3.5 beats. Set the following **Fill only** section to half a beat with **Silence** at zero. The chorus still starts at bar 5.

Each section can span up to 64 bars and the song holds up to 48 sections. A fill occupies at most one bar and always ends at the section boundary. The rest of that section is silent. Both libraries use the same standalone fill generator here. Groove lanes, pins, slot mutes and the percussion layer apply to groove sections. A transition takes over the preceding groove’s automatic exit fill. **Ending** adds a separate final bar for **One hit** or **Big finish**. Choose **None** to stop at the last section boundary.

On a groove, **Shape** adjusts energy and density by up to 50 percentage points. **Percussion enters** controls when the second player joins. **Ramp** eases the change over 1, 2, 4 or 8 bars. **Fill in last** assigns the final 1–4 beats to the slot’s own fill engine. Drag the song to your host for a single MIDI clip, or enable **Play with my project** and set the starting bar. Tap **Song** again or **Done** to close the builder.

## Controls

- **Editing a favorite** leaves the original intact. Change its settings and tap the star to update a matching variation or save a new one. Tap a filled star and choose Remove to delete it.

- **Slots**: 20 grooves with names. Keys C2 to G3 switch between them (G#3 = fill, A3 = stop). Arrange a song with a MIDI clip of slot notes, or tap slots live; a tapped slot waits for the next bar. The selected slot is outlined, and the slot currently playing fills up with its progress.
- **Stop**: the header **Stop** button is a panic button — all notes off, immediately (your own notes passing through included, and the built-in preview kit in the standalone app), and the drummer stays stopped until you tap a slot (or the host loops/jumps). That holds in Song mode too, and a slot tap or preview jump made just *before* Stop cannot restart it. Use it when things get away from you live. Host all-notes-off (CC 120/123) now does the same.
- **Shuffle**: a new variation of the same groove by the same drummer. **Back** returns to the ones before — **long-pressing Shuffle** (about 0.6 s, fired while you are still holding it; the button brightens) does the same as Back, and a plain short tap shuffles on release as usual. If everything left is locked, muted, or replaced by your own kick/snare steps, Shuffle tells you there is nothing audible left to change instead of silently "shuffling" silence. Close the **padlock** on a part to keep it while the rest is shuffled (hats and cymbals share one, so do toms and perc).
- **Star**: keeps the groove as you hear it, with its shuffle, pad and knob settings. **Favorites** lists them; tap one to put it in the current slot of any project. Favorites are one tap away in the patterns area, and which of Grooves/Favorites you left open is remembered.
- **Pad**: right is busier, left is simpler. Up is louder and looser (hats open up), down is softer and tighter (hats close, crashes become rides, accents drop more than ghost notes). The small plus (+) marks the groove’s home position. Double-tap the XY pad to return there. The knobs below shape swing, feel, humanize, dynamics, ghost notes, hats and fills.
- **Your own kick and snare**: tap steps in the Kick or Snare row. High in the step is an accent, low is soft. The drummer keeps playing everything else.
- **Mute** a part by tapping its name; tap the triangle to hear that drum.
- **Percussion layer**: tap **+ Perc** in the head band above the knobs and the layer editor replaces the pad/knobs panel — the layer does not start yet. Tap **Percussion is off** in the editor to switch the layer on for the current slot; while it plays, the head-band button reads **Perc on** (and **Close** while the editor is open). Tapping **Close** brings the pad/knobs straight back and leaves the layer exactly as it is — it never switches anything off. The editor offers: **Second player** — **Layla** (darbuka and riq), **Liv** (frame drum) or **Min** (janggu); **Layer pattern** 1–3, three original grooves written for this plugin, each player's take in their own spirit but not transcriptions of traditional rhythms (Layla: dum-tek figures with the riq out of the way; Liv: mallet tone against the stick; Min: buk and chae breathing in turn); **With the drums** (the interaction mode, below); **Density** (thins soft strokes first, accents keep the skeleton) and **Intensity** (overall velocity); **Percussion on/off**, **Mute**, **Solo**, and **New take** for a fresh deterministic variation of the same pattern. Slots carrying the layer show an amber dot; the layer's notes read amber in the groove view and in exported MIDI they are just notes on the same channel. Each layer rides with its slot: it is carried through fills, song sections and Evolve automatically, and the star and presets keep it with everything else.
  - **With the drums — Independent**: the pattern plays as written, thinned only by Density.
  - **Leave space**: a strike that would land on or right beside a loud primary attack is not simply dropped — it moves to the nearest free 16th in the same bar and lands there as a soft offbeat ornament; if there is no free 16th, or a fill or stop leaves no room, the stroke yields. The main drummer's accents always poke through.
  - **Answer**: leave space, plus in every fourth bar and the passage's last bar the layer plays only where the primary is sparse: each surviving empty half beat gets at most one answer strike, off the beat half the time.
  The layer is generated after the main drummer and only ever appends notes — it never edits, moves or removes a primary note, and if both strike the same drum at the same moment the layer yields. **Solo** isolates the mixed layer: it is still generated against the full groove — Leave space and Answer keep listening to the primary, and fills, a Lead ending, mutes and collisions still apply — and only afterwards are the primary notes stripped away, so you hear exactly the layer the mix heard (with no automatic crash or kick on top). It is not an override. The slot's **Perc** mute silences the whole layer; muting any other piece also hushes the layer's strikes that live on that piece. The layer plays drums every basic kit already has (kick, toms, rim, hats), so it is audible without kit-map changes and never touches your channel setup.
- **Lanes**: the **Lanes** button next to **+ Perc** in the head band opens the lane editor for the selected slot — one lane at a time: Kick, Snare, Hats, Cymbals, Toms, Perc and the percussion layer (where it can switch the layer on or off). The grid shows what the drummer actually plays — dot size is loudness, a dash is a rest — over a **Shape** tab and a **Steps** tab. Steps are 16 per bar in 4/4, 12 in native meters, one or two bars shown. A lane left untouched changes nothing, so the groove plays exactly as written.
  - **Shape** trims the lane: **Density**, **Accent** and **Human** are trims around centre (**as written** at centre, ±50 at the stops), **Swing** adds 0–100 % on top of the groove's own swing, **Time** leans the whole lane up to ±30 ms. **Pattern** reshapes the lane — Generated, Sparse, Driving or Syncopated — and **Bars** stretches its phrase to one or two bars. **Mute** silences the lane (the grid dims).
  - **Steps** override individual cells: tap a step to select it, tap it again to flip between sounding and rest, or pick **Inherit / Rest / Hit**. Then **Velocity** (inherit, or 1–127, ±4 per tap), **Chance** (0–100 %), **Timing** (±40 ms), **Repeats** (x1–x4, a roll spread across the cell), **Flam**, and **Voice** (Auto, or one specific drum that belongs to this lane). Overridden steps read amber in the grid.
  - **Pin** freezes the lane exactly as it is sounding and replays it verbatim for the whole performance, every other edit on that lane ignored and the drummer's automatic kick/crash additions on it held back; tap it again (**Pinned**) to release the lane back to the living groove. It differs from Shuffle's padlock, which protects *written* parts from reshuffling — a pin captures *played* notes. While a lane is pinned, shaping, step edits, Clear, A/B and Undo are off; Mute still works.
  - **A** and **B** each store a copy of the lane's shape and steps, and **Swap** exchanges the live lane with the stored side; **Undo** steps back the lane's recent changes. Both live in the editor panel, not in the slot, so they are gone when the editor closes. The lane's own shape, steps and pins *are* part of the slot, so Copy/Paste, favorites and presets carry them.
  - **Shared-note conflicts**: when two lanes of the slot land on the same drum at nearly the same moment — for example a pinned lane crossing the generated kick — the lane editor header shows an amber **Shared-note conflicts** chip, and a warning banner appears when you start a MIDI drag. Open Lanes to rest one lane down or release a pin until the chip clears.
- **Drag**: next to the logo. Choose how many bars, then hold the teal bar and drag it to a track. Tap it to share the file instead. What the drag hands over is set by **Export: All / Export: Drums / Export: Perc** next to it — see **Exporting the percussion layer** below.
- **Drummer off**: once your clips are on the track, switch the drummer off. Your own MIDI then plays straight through to the sampler.
- **Kit map**: nine basic drums. Pick one, tap pads until you hear it, then Next drum. Under **Extras** you can add up to eight more: name it, choose what it plays, tap its pad, switch it on or off. Parts for drums you don't have move to the nearest one you do. **Loudness** evens out a drum that is too loud or too quiet in your sampler; turning it up lifts soft hits the most, so accents keep their room. Save as many kit maps as you like.
- **Reset balance** restores the nine basic drums’ factory trims and the initial MIDI velocity range of 8–122. It keeps your note assignments, MIDI channel and extras.
- **Presets**: a snapshot of everything, or everything but the kit map when loading. The loaded preset's name shows on the **Presets** button in the header.
- **Reopening**: DRMR remembers your last page (main / kit map / presets / song), genre, drummer, slot and Favorites tab inside each project, so the screen comes back as you left it.

### Exporting the percussion layer

**Export: All** next to the drag bar offers *Everything: drums + percussion*, *Drums only* or *Percussion layer only*. Each choice writes its own single-track MIDI clip — same length, same playing meter, same kit channel, never a multitrack file and never separate channels; the clip's name carries the part (`Drums` or ` Perc`). **Drums only** hands over the primary drummer's notes — the kit's built-in percussion (hats, cymbals, toms and all) included — with none of the added layer's strikes. **Percussion layer only** hands over just the added layer's notes. The whole-song drag honours the same choice. What you drag is what you heard: lane edits and pins are part of the rendered performance, so the clip matches. If two lanes of the slot share a drum, a banner appears as the drag starts — check **Lanes** before exporting. If you want the two players on separate tracks in your DAW, export twice and drop one clip on each track; both clips share the kit channel, so point each track's sampler at that channel.

Presets, kit maps and favorites are stored with the plugin on the iPad (`DRMR` app-data folder), so every project sees them. Sideloading again over the top keeps them; deleting the app deletes them. Each project also saves its own copy of the full set-up. The standalone app keeps a separate list.

### Keyboard shortcuts (external keyboard, editor focused)

Only active while the DRMR editor has keyboard focus, and never while you're typing in a name sheet, MIDI-learn is listening, or Cmd/Ctrl/Alt is held — so they don't fight your host's transport. Letters work shifted or not (`S` as well as `s`); a shortcut that cannot do anything right now (Fill while the drummer is off, an arrow at the first/last slot) is left alone rather than swallowed, and `S` explains itself with the same message as the Shuffle button when there is nothing left to shuffle:

| Key | Action |
| --- | --- |
| `←` `→` (also `↑` `↓`) | Previous / next slot |
| `F` | Fill now |
| `D` | Drummer on/off |
| `S` | Shuffle |
| `P` | Stop (panic, all notes off) |


## Development

C++20 and CMake 3.22 or newer are required. To run the engine checks without JUCE:

```sh
cmake -B build -DDRMR_PLUGIN=OFF -DDRMR_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The Apple workflow builds JUCE 9.0.7, runs processor regression tests, renders the editor at tablet and compact sizes, packages the app and verifies the AUv3 inside a simulator host. App bundle `com.maxxpower18.drmr`, manufacturer `DrmR`, subtype `DRMR`.

See [NOTICE](NOTICE) for source revisions and third-party licensing, [LICENSE](LICENSE) for the project license, and Assets for the font licenses.
