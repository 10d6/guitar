# Acoustic Guitar

A physically modelled acoustic guitar, nylon-string and steel-string: six
strings that share one bridge and a resonating body. It is a synth built on
[synthkit](https://github.com/10d6/synthkit), and runs in the browser and as a
VST3 / AU plugin.

**Status:** playable: nylon and steel, as a guitar or as a keyboard, with strumming,
slurs, slides, bends, vibrato, palm mutes and harmonics, a pair of microphones and a room. Still to come: see [the plan](docs/PLAN.md).

## Playing it

- **In the browser:** every PR gets a preview link (posted on the PR), and
  `main` is at the repo's GitHub Pages site. This needs GitHub Pages turned
  on once: Settings → Pages → Deploy from a branch → `gh-pages` / root.
- **In your DAW:** each PR's CI run has a **plugin-windows**, **plugin-macos**
  and **plugin-linux** download (under *Checks → CI → Summary → Artifacts*).
  Unzip it and follow `INSTALL.md` inside. Tagging a version (`v0.2.0`)
  publishes them as a release.

**Play As:** *Guitar* has a guitar's limits: six strings with one note on each, from E2 to B5. A new note takes a
held note's string only if the hand can't hold them all. *Keyboard* has none of them: up to 16 notes together, as close or as low as
you like, from E1 to C7. A chord a guitar can play sounds the same in both.

**The left hand** puts notes where a guitarist would: near where it already is, and within reach of the other keys you hold. A chord
a guitarist could hold keeps all its notes, in whatever order you press them. *Position* keeps the hand at one place on the
neck. *String* puts every note on one string; the keys C0 to F#0 switch it (C0: any string, then low to high). *String per
Channel* is for guitar controllers and parts written by string: MIDI channels 1 to 6 are the strings from high to low. The neck
on the page shows it all.

**Strumming:** hold a chord and press a strum key. C2 strums down and D2 up; C#2 is a downstroke over the chord's lower half, D#2 an
upstroke over its upper half. C1 to D#1 do the same, and are the ones to use as a Keyboard, which plays C2 to D#2 as notes. With *Chord
Keys* at *Silent* the keys only hold the chord, like a left hand. *Strum Time* is the time from string to string, and *Accent* makes a
stroke harder towards its end or its start. *Fill Strings* also sounds the strings between your lowest and highest note, with more of the
chord's own notes where the hand can reach them: C3, G3, C4 and E4 become the open C chord. *Auto Strum* strums chords as you play them; every note then sounds later by *Chord Wait*.
The arpeggiator picks the chord you hold, and turns strumming off.

**The left hand:** the pitch wheel bends and the mod wheel adds vibrato. With *Slurs* at *Hammer*, a key pressed while the last one is
still down is tapped on, or pulled off to, when it is within five semitones on the same string; let go of it and the first note comes
back. With *Slide* the finger slides there instead, up to an octave. G0, G#0 and A0 switch between plucked, Hammer and Slide.

**Muting and harmonics:** *Palm Mute* rests the plucking hand on the strings by the bridge: 50 % is how most players do it. *Harmonics*
touches the string as it is plucked, for a note an octave, an octave and a fifth, or two octaves above the key. Hold A#1 to palm-mute and
B1 for octaves, next to the strum keys (as a Keyboard, A#0 and B0). *Squeak* is the finger's noise on wound strings as it slides.

**Pick Scrape** is the grit of a pick dragging over steel's wound strings as it lets go. 50 % is as recorded.

**Key Up** is what happens when you let go of a key. *Ring*, the default, is a guitar's way: the string sounds until it dies
away or its next note. *Lift* takes the finger off, so a fretted note stops and an open string rings on. *Stop* stops the note,
in the *Stop Time* you set. As a Keyboard, keys always stop. The sustain pedal lets everything ring; the soft pedal (CC 67)
rests the hand on the strings and stops all but the keys you hold. *Ring* is how freely the strings you aren't playing join in.

**Position** is where the string is plucked: thin and bright near the bridge, round over the sound hole.

**Sustain** is how long the strings go on sounding, and so how loud a held note still is after a second or two. 1 is as measured.

**EQ** shapes the guitar before the mics and the room hear it.

**Mics** are a pair in front of the guitar. *Along* places them along the strings, from behind the bridge (below 0) past the sound hole (16 cm, more bass)
to the 12th fret (36 cm, leaner and softer) and up the neck. *Distance*, *Up / Down* and *Width* are what they say. Wherever they are, the guitar stays about as loud, and further
away there is more **Room**. **Compress** brings soft playing up towards loud, for a mix.

**Dynamics** is how much louder and brighter a harder key is. **Evenness** brings notes the body favours and notes it
doesn't to the same loudness; at 0 they are as on the measured guitars. **Variation** makes each pluck a little different.

## Building

```
git clone --recursive <this repo>
cmake -S . -B build && cmake --build build
./build/guitar_render --check . --out renders     # every check; WAVs into renders/
```

The browser page and the plugins are built the same way as in synthkit: see
[`synthkit/API.md`](synthkit/API.md) §11–12.

## Layout

| | |
|---|---|
| `synth.json` | identity (name, IDs, plugin codes) and kit features |
| `src/Synth.cpp` | the synthkit side: parameters, notes, pedals |
| `src/model/` | the guitar, in plain C++ with no synthkit in it. `Tables.h` is generated by `tools/tables.py` |
| `docs/` | [the plan](docs/PLAN.md) and what has been learned so far |
| `tools/` | `tables.py` makes the tables, `play.cpp` plays and times the model alone, `listen.py` plays a piece on it and on the research model |
| `presets/` | factory presets (`init.json` is what a new instance starts on); a subfolder is a category |
| `tests/` | render scenarios and model tests, run in CI; `tests/reference/` is what the research model plays, and the recorded guitars' measurements |
| `ui/layout.json` | the panel layout (and `ui/custom.js` for custom widgets, `ui/style.css` for styles, or `ui/page.js` for a page of the synth's own: API.md §9a) |
| `synthkit/` | the kit, as a pinned submodule |

## Licence and sources

No licence has been chosen yet, so all rights are reserved for now.

The strings and bodies are taken from, or fitted starting from, two papers, both
[CC BY 4.0](https://creativecommons.org/licenses/by/4.0/); their values were changed by the fits:

- J. Woodhouse, E. K. Y. Manuel, L. A. Smith, A. J. C. Wheble & C. Fritz, "Perceptual thresholds for acoustical
  guitar models," *Acta Acustica united with Acustica* 98:475–486 (2012), doi:10.3813/AAA.918531.
- S. Carcagno, R. Bucknall, J. Woodhouse, C. Fritz & C. J. Plack, "Effect of back wood choice on the perceived
  quality of steel-string acoustic guitars," *JASA* 144:3533–3547 (2018), doi:10.1121/1.5084735.

The timing of strums, and the depth and speed of vibrato, are measured from the annotations of GuitarSet (CC BY 4.0): Q. Xi, R. M. Bittner, J. Pauwels, X. Ye & J. P. Bello,
"GuitarSet: a dataset for guitar transcription," ISMIR (2018), doi:10.5281/zenodo.3371780.

Palm mutes and harmonics are fitted to AG-PT-set (CC BY 4.0): D. Stefani, G. A. Giudici & L. Turchet, "On the Importance of Temporally
Precise Onset Annotations for Real-Time Music Information Retrieval: Findings from the AG-PT-set Dataset," Audio Mostly (2024),
doi:10.5281/zenodo.10159492. The squeak follows J. Pakarinen, H. Penttinen & B. Bank, "Analysis of handling noises on wound strings,"
J. Acoust. Soc. Am. (2007).

The steel guitar was then fitted to measurements of the
[Meta Steel Guitar](https://github.com/facebookincubator/Meta-open-sound) (CC0), and the nylon one to
measurements of the University of Iowa Musical Instrument Samples guitar. No recordings are included here.
