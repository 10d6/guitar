# The plan

A playable acoustic guitar, nylon and steel, from the offline model in
10d6/instrument-research (`docs/plucked_strings/guitar_model.md` there, commit
`ab69f12`), built the way 10d6/horn and 10d6/flute were. Each PR from 3 on has a
preview to play.

| PR | What | Done when |
|---|---|---|
| **1. Identity, tables, references** (done) | Scaffold, `synth.json`. `tools/tables.py` writes both guitars' strings, bodies and radiation as C++ tables, and what the research model plays as numbers | The tables regenerate identically; CI passes |
| **2. The guitar in C++** (done) | Six strings, bridge, body and radiation in `src/model/`, without synthkit. A pluck with no delay. SIMD | It matches the research model within limits set there; energy never grows; speed is measured natively and in the browser |
| **3. First playable guitar** (done) | Nylon and Steel, E2 to B5, played as a guitar or as a keyboard. Letting go damps a note; the pedal lets it ring. Velocity, pluck place, brightness | It plays in the preview; every note stops, in both modes. *Listening* |
| **4. Touch and evenness** (done) | Strings ring on by default. One smooth curve from soft to hard, level across the neck, small differences between plucks | Neighbouring notes within 1.5 dB at any velocity with Evenness up; hard strums stay out of the limiter. *Listening* |
| **5. Fingering** (done) | Which string and fret a key gets: hand position, string choice by keyswitch, a string per MIDI channel. The neck on the page | Common chord shapes land on playable strings; no string is stolen while another could take the note. *Listening* |
| **6. Strumming** (done; #7 on GitHub) | Chords spread across the strings, down and up, with speed and accent; the kit's arpeggiator for picking patterns | A strummed chord progression sounds strummed from a plain keyboard. *Listening* |
| **7. The left hand** (done; #8 on GitHub) | Hammer-ons, pull-offs, slides, bends, vibrato | Every slur up to 5 frets lands; ±2 semitones of bend stays in tune; no clicks. *Listening* |
| **8. Muting, harmonics, noises** (done; #9 on GitHub) | Palm mute, dead notes, natural harmonics; pick and nail noise, squeaks, perhaps buzz | Each is playable, and at zero changes nothing. *Listening* |
| **9. Mics, room, level** (#11 on GitHub) | A pair of modelled mics, synthkit's reverb and EQ, Compress | The default place keeps the approved tone; every place is about as loud. As loud as the horn only with Compress, which is off until the owner decides. *Listening* |
| **10. Blind tests** | Against the Meta and Iowa guitars, and the fixes that follow | Harder to tell apart in the second round than the first. *Blind tests* |
| **11. Page, presets, multis** | Layout, presets, keyswitches, `links`, a few multis | Presets pass `--check`; every control does something and none breaks a note. *Listening* |
| **12. Performance and v0.1.0** | Worst case in the browser, Ableton Live 11, licences, last look at permanent names | Tagged release |

PRs 1 to 4 must go in order. After that, 5 to 9 can be reordered by what playing
turns up; 6 needs 5. Gaps found in synthkit become small PRs there. What is learned
goes back to instrument-research.

## Decided

- **Name** Acoustic Guitar, id `acoustic-guitar`, plugin code `Guit`. Permanent once released.
- **One synth, with a Guitar choice** (Nylon, Steel): it is one model with two sets of numbers.
- **Two ways to play,** a choice called Play As:
  - **Guitar** keeps a guitar's limits. Six strings, one note on each; a new note takes another note's string only if no
    other string can play it. So E2 and F2 can't sound together.
  - **Keyboard** has none of them. Every key gets a string of its own, so any notes sound together, however low or close.
- **A key let go leaves its string ringing** until it dies away or its next note, as on a guitar (the owner, after PR 3). Lift and Stop are
  choices. As a Keyboard, a key let go stops its note, or sixteen strings would pile up; the pedal lets them ring.
- **Keyboard mode keeps the notes below E2** (the owner, after PR 3). Those above B5 are kept too, until someone minds.
- **The nylon is approved as it is** in the research's demo (31 December 2026).
- **The tables are public; recordings are not included.** No licence chosen yet.

## Each PR in more detail

### 1. Identity, tables, references
- Commit the untouched scaffold to `main` first, so PRs have a base. Turn on Pages.
- Use only the presets `steel_meta` (body `meta_fit`) and `nylon_mis` (body `iowa_fit`).
- Store physical constants, not filter coefficients, so that one table serves 44.1, 48 and 96 kHz.
- **Export the body modes' angles.** They come from NumPy's random generator, which C++ can't repeat.
- References: pitch, level, partials and decay for notes on every string at three strengths; a few notes sample by
  sample (one alone, one beside a ringing string, one with the stretching off); the recorded guitars' numbers as targets.
- This repo is public and instrument-research is private, so CI checks only the committed tables. No recordings here.
- Credit Woodhouse et al. 2012 and Carcagno et al. 2018 (CC BY 4.0) in the README from the start.

### 2. The guitar in C++
- Port `_run()` in double precision, one sample at a time, and match the traces. Then change the pluck, then go to
  SIMD, and to single precision if the traces allow.
- **Replace the pluck** (below). Everything else in the physics stays.
- **Any number of strings on the bridge,** not six, for Keyboard mode. Find out how many the browser can carry, and check that
  a string can join or leave the bridge while others sound without a click.
- A note's coefficients are worked out as it starts, from its exact pitch, because scales and A4 move pitches off the frets.
- After the engine: the hole's filter, the 250 Hz one-pole, the radiation curve. The research uses a 1,024-tap
  filter for that curve; try a short run of biquads.
- Bring over the research's checks: energy balance, and the independent frequency-domain solution.
- **The stretching loop is the first thing to make faster** (below). Levers, in order: rest it on quiet strings, fewer
  lengthwise modes, a cheaper way to square the slope.

### 3. First playable guitar
- The sound comes from `processGlobal`, with silent voices tracking the keys (synthkit API.md §4a), as in string-model.
  Notes come from `ctx.events()`, so that the arpeggiator and sequencer work.
- **Guitar mode:** strings are chosen simply here, lowest fret on a free string. PR 5 does it properly.
- **Keyboard mode:** the six strings are there as before, and a key that finds its string taken gets a spare copy of it on the
  same bridge, which leaves once it has died away. A chord a guitar can play should sound the same in both modes: test that by equality.
  A silent spare hardly changes the others, and joins and leaves without a click if it is damped for 50 ms first (PR 2). But six
  silent ones move a nylon chord by −22 dB, so take spares off as soon as they are still.
- **How many spares:** sixteen strings run at 7.5× real time in the browser. Ten spares, then, unless a multi needs the room.
- Switching modes stops held notes cleanly.
- **The hands also rest on idle strings.** In the research all six ring freely, and too long for the kit's checks (below).
- Apply a zone's `gain` to the pull, not the velocity, so that a crossfade in a multi keeps the tone. Check the sum tones, which don't scale in step.
- Random playing with `stress.py`, both modes: every note must stop.
- Questions for the owner: which mode should be the default, and does a key let go stop the note as quickly as it should?

### 4. Touch and evenness
- The research has three strengths per guitar (`touch_db`, pull, contact width). Join them into one curve over velocity.
- **A fixed pull isn't even across the neck** (below). Let the pull depend on string and fret, and measure the result.
- From soft to hard the recorded guitars differ by only about 7 to 10 dB. Players at a keyboard will want more, as on the horn: add a Dynamics control.
- Vary each pluck's place, angle and strength a little, from a random stream per string. The recorded players did, and the model doesn't.
- Soften the nylon's dull D string (−8 dB in the fit) if it bothers: it is that one guitar's.
- Set full scale from hard strums *and* hard single notes high up each string, measured before the limiter.

### 5. Fingering
- This is about Guitar mode. Keyboard mode uses the same choice of string for its tone, and never has to steal one.
- No look-ahead: a key must sound at once, so a ringing note never moves to another string.
- Prefer the current hand position, then a free string, then the string whose note is oldest or already let go.
- Controls: Auto or a fixed position; keyswitches for a string, as in string-model.
- Later, if wanted: capo and drop tunings.

### 6. Strumming
- Two ways in, the owner's choice: strum keys by default, and Auto Strum, off by default, as it has to wait for the chord (25 ms).
- **Strum keys are C2 to D#2 as a Guitar,** just under its lowest note, so they're in reach on a small keyboard. They aren't keyswitches of the kit:
  a Keyboard plays those keys as notes, and keyswitches skip a multi's zones. C1 to D#1 are, and strum in both.
- **Measured from GuitarSet's annotations** (180 accompaniments, six players; 2895 strokes over four or more neighbouring strings): 7.4 ms per string
  down, 7.5 up, the middle 90 % 3.4 to 17; players' own medians 5.5 to 13. Gaps within a stroke differ by 0.46 of their size. Downstrokes are 73 %.
  No stroke of more than 60 ms between two strings was counted, and the annotations have no loudness: Accent is the player's, and 0.
- **A note must never end, or start again, in the sample it started in.** The kit puts note-offs before note-ons in each sample, so the end is lost and
  the note stays on. Random playing found it; `tests/strum_test.cpp` now orders events as the kit does.
- Nothing strums while the arpeggiator or sequencer is on: it plays the keys then.
- A preset with silent keys can't be a factory preset: the kit's check wants a sound from every key.
- **Fill Strings** (off by default, the owner's rule): only strings between the player's lowest and highest note, only the chord's own notes. `Hands::fill`
  plans the hand for the chord, then takes the most notes it can reach with four fingers or a barre. It finds the open C, A minor and E and the F and G barres.
- **A stroke has one strength,** also in Auto Strum (the keys' average). Accent at first changed only the level, and each key's own velocity, so nobody heard it.
  Now it changes how hard each string is struck too: -12 to +12 dB moves treble against bass by 12 dB. At 7.5 ms a string that is how it's heard, not as a swell.
- Left for later: muted strokes (PR 8).

### 7. The left hand

- **Learned in PR 7.** A string can change length while it moves. Its shape and speed between finger and bridge are carried over exactly, as sums of the new
  length's modes (`Guitar::slur`). Held to: shape within 2 %, pitch within 0.15 cents of a plucked note, no energy gained as a finger leaves.
- **A landing finger must be felt at the bridge only when its wave gets there.** At first the whole string was levelled at once, which clicked as sharply as
  a pluck. The finger takes 0.3 ms (`Slur::hold`): quicker pumps energy in (at 0.15 ms up to 5 dB), slower blurs into the bridge.
- A bend keeps the length and changes the tension (`Guitar::bend`). Without losses, energy over frequency stays within 0.03 %, as it should for a slow bend.
- A hammer-on also taps the string down onto its fret, a pull-off also plucks it a little. **How hard is a guess**, raised once by ear (0.36 of the pull a pluck as hard has
  for a hammer-on, 0.5 for a pull-off, which is softer): on a string that has rung for a second, 3 to 4 dB under a pluck. Slur Level is for the owner's ear.
- A slide goes fret by fret, as the frets make it, without a squeak so far (PR 8). The finger presses the string onto each fret it passes (0.42 of a
  hammer-on) and harder where it stops (1.05, but softly), both guesses. Without that nothing feeds the string, and slides landed up to 17 dB under a pluck.
- **Vibrato measured from GuitarSet's pitch curves** (180 solos, 239 clear cases among 2074 notes over 0.45 s; under 8 cents wasn't counted): median 4.9 Hz and
  20 cents from end to end, the middle 90 % 3.3 to 7.2 Hz and 9 to 47 cents. Steel only goes up, nylon both ways.
- **What slurs:** one new key, 30 ms or more after the last, while that is held, with at most two others held, within 5 semitones (a slide: 12). Never a strum. Off by
  default, as held broken chords would slur too. The note slurred from waits while its key is down, and comes back (a trill) 20 ms after the new one is let go.
  The same in both ways to play.
- A string let go bent rings on bent, and follows the wheel back, never away.
- **Missing in the kit's docs:** API.md doesn't name the pitch wheel's event type (`MidiEvent::Type::PitchBend`, -1 to 1). To fix in a synthkit PR.

### 8. Muting, harmonics, noises

- **AG-PT-set opened** (Stefani, Giudici & Turchet 2024, CC BY 4.0, doi:10.5281/zenodo.10159492): seven steel-string guitars through their own pickups, each fret
  three times at three strengths; palm mute, natural harmonics, picked near the bridge and over the hole, and four percussive hits are labelled, bends,
  hammer-ons, staccato and vibrato are not. 6.7 GB, but one file at a time can be fetched by range. Medium takes used. A pickup colours the tone, so only differences on the
  same guitar and string are trusted.
- **Palm** (817 pairs of a muted and a plain note): partials fade by 27, 76, 148, 239, 297 and 330 dB/s in the octaves from 80 Hz to 5 kHz, where plain ones fade by 9 to 46.
  Flesh from 13 to 72 mm from the bridge explains it, with no trend left over frequency (`Guitar::palm`). Strength 58 to 233 per second among the seven recordings; 50 % on the knob is 200. A
  muted pluck also starts duller (9 dB off its highs).
- **Harmonics** (666 notes): what the finger silences starts 25, 19 and 13 dB under what rings (octave, fifth above it, two octaves), the model 23, 17 and 12. The finger also holds
  the string back while it is pulled; without that the thump of its release set the other strings ringing.
- **Squeak** follows Pakarinen, Penttinen & Bank (2007): pitch and loudness in proportion to speed, and the string's own lengthwise tones. The winding comes from each
  string's weight and stiffness (steel: .016 .026 .035 .045 .056 in, close to a light set). Its loudness is a guess. Only slides squeak; shifts between chords don't yet.
- **Hammer-ons checked** against 840 real ones, found by pitch, as they are unlabelled: 5.8 dB under the pluck before, half of them 3.5 to 9. Ours are a little louder, as the owner asked.
- A squeak must stop by itself unless it is told to go on: a note struck again in mid-slide left one that grew for ever.
- Not done: buzz (no model), strums with fully muted strings, and the percussive hits on the body, for which AG-PT-set has recordings.

### 9. Mics, room, level
- `hole` above 1 sounded boomy to the owner. Leave it at 1 unless the mics give it a reason.
- The research has no directivity for the guitar, only that it radiates evenly below about 300 Hz. The mics will be partly judgement.
- **Learned in PR 9** (`src/model/Mics.h`). Two mics, placed along the strings, up or down, and out from the top. Each hears the top and the hole by distance, the hole's part taken from the radiation
  filter; above 250 Hz something that differs between the two ends of the top, as Perry (thesis, Cardiff, 2014) found single sources below about 300 Hz and double ones above; and less of the highs from the side.
  The last two strengths are judgement: no open measurement above 2 kHz was found.
- **The default place** (8 cm from the bridge, 80 cm away, 50 cm apart) keeps the tone: each ear within 0.4 dB of the sound before in every octave, their mono sum within 0.6 dB.
- **Over the hole is boomy, as it is for real:** at 15 cm, +5 to 7 dB from 60 to 125 Hz. Behind the bridge that octave nearly goes, as the hole and the top cancel. At the 12th fret close by, the top octave is 12 dB down.
- **The level follows the place,** as a hand on the fader: 24 places from 15 cm to 3 m are within -0.5 and +1.1 LU of the sound before, on both guitars. Peaks rise close up (0.36 to 0.73).
- **Close together when close.** A 50 cm pair 15 cm away had one mic over the hole and one behind the bridge, so they are never further apart than 1.2 times their distance.
- **Level:** the steel phrase is at -18.4 LUFS, the nylon at -20.0, the horn at -11.5. Compress at 50 % gives -13.6 and -14.7, at 100 % -12.1 and -13.0, with peaks still under -4 dBFS.
- **Compress in a multi:** it comes after a zone's own level, so a zone turned down 12 dB drops only 8 at 35 %, and the kit's check refuses a preset that uses it. To solve in PR 11, or leave it out of presets.
- **After the owner played it:** the EQ now comes before the mics and the room (whole guitar on one channel, the hole's share on the other). Standing still it sounds the same either way, as the
  chain is linear; it matters when the EQ moves, and in a multi, whose shared room now hears it.
- **Sustain** (`Guitar::sustain`, 0.1 to 10 x) divides the strings' own losses; what the body takes stays. A medium-hard steel E3 is 9 dB down after 1 s at 1 x, 3 at 10 x, 24 at 0.3 x; the attack moves by under 2 dB
  (up to 3 at 0.1 x). Energy never rises, also when it is swept.
- **Nearly every knob is a mod destination** now, and there are 8 routes. Scrape, Evenness and Variation are read as a note starts, so velocity, key and random reach them; the EQ, Sustain, mics and
  room are shared by all notes, so only shared sources do (LFO, mod wheel, CCs, aftertouch). Not Pre-delay, nor choices.
- Mics cost little in the browser (12.4 to 11.8 x real time for a strummed chord), the room more (9.6 with both).

### 10. Blind tests
- `tools/evaluation/blind_test` in instrument-research makes them. Before presets, because fixes here move the tone; the horn did it late and had to revisit.
- Likely faults, from the research: soft steel notes 6 to 12 dB too bright at 1–6 kHz; loud nylon 5 to 6 dB short at 1–3 kHz; hard strums short of treble.

**Begun early, before the mics, as the owner asked** (`tools/blind.py`). Test 1, six pairs at medium strength on frets that weren't fitted to: 3 of 6 right, which is chance, and sure only once, on
steel G2, where "I could hear the pick scraping on the wound metal of the string".

- **How common that is:** on steel's three lowest strings the first 50 ms are richer at 6 to 10 kHz than the model was, by 1, 7 and 8 dB (D, A, E) at medium strength and 5, 11 and 15 dB when
  soft; plain strings aren't at medium strength, nor is nylon, which fingers pluck. That G2 also had a tone near 1.6 kHz, where the string rings lengthwise, some 8 dB above the same string's other notes.
- **Pick Scrape** (`Pluck::scrape`, `Guitar::drag`) sets the high partials and the lengthwise tones going at chance moments. At 50 % the difference on A and E is under 1 dB at medium strength; notes
  vary by 4.8 dB around the recordings', which vary by 4.4 themselves.
- **Seen and left, as nobody heard it:** between the partials the recordings are fuller by 15 to 20 dB in the first 90 ms, on every string (room, thump, other strings, or Ogg); hard steel notes are 3 to 7 dB short
  from 1.5 to 10 kHz on all strings; medium nylon basses are 13 to 21 dB too bright above 6 kHz, far below the note.

### 11 and 12. Page, presets, release
- Presets by playing style: fingerpicked, flat-picked, strummed, *tasto*, *ponticello*, muted.
- `links` order, parameter IDs and feature switches are permanent after v0.1.0.
- **Licence:** `nylon_mis` is fitted to Iowa's recordings, which have no formal licence. Before a commercial release, get
  written confirmation or refit the nylon to the Meta Nylon Guitar (CC0, 348 notes).

## Known before starting

Measured on 31 December 2026 with throwaway scripts on the Python model at
`ab69f12`, by numbers only, not by ear. Rerun them from `tools/` in PR 2.

- **The research's pluck takes 32 ms from key to sound.** The finger lands for 12 ms and pulls for 18. That doesn't matter offline, and does at a keyboard.
- **It can sound at once.** Instead of pulling, add the shape of the pulled string to the state and let go. On 8 notes (4 per guitar)
  the difference from the research's pluck was 34 to 42 dB below the note over the first 0.3 s, and 28 to 41 over the first 20 ms (after a shift of one sample).
  - String: `q_n = G_n P / (m W_n²)` in each direction. Lengthwise modes: `u_k = −R_k`.
  - Bridge: solve `(I + S·ΣT/L) w = S f`, with `S = Σ U Uᵀ/(M W²)` over the body modes and `f` the pull's share at the bridge plus the stretching's.
  - Body: `p_k = U_k·(f − w ΣT/L)/(M W²)`. Bridge and body are added to what is already there; the plucked string is overwritten.
- **Replaying a ringing string hardly clicks.** Changing its length at once left a click above 2 kHz 36 to 45 dB below the pluck's own start; 12 ms of
  damping first made it 37 to 55. So no second copy of each string is needed.
- **Speed.** A C++ sketch of the loops (not a port; no output filters, fingering or synthkit), steel, about 1,000 string modes, one cloud core, × real time:

  | | With stretching | Without |
  |---|---|---|
  | Native | 14 | 45 |
  | Browser, SIMD | 11 | 35 |
  | Browser, plain | 4 | 10 |

  So **SIMD from the start** (Safari 16.4 or later), and **stretching is about two thirds of the cost**. Dropping modes above 10 kHz hardly helps while it is on.
- **Peaks vary by 15 to 21 dB across the neck** at the same pull and strength, and mostly rise with the fret. On steel the loudest hard note (low E string, 15th fret) peaks 6 to 7 dB above a hard six-string strum.
  So the research's advice to set full scale from a strum isn't enough.
- **Stopping one string leaves the others ringing:** after a low E on steel, −46 dB after 1 s and −60 after 3 s, relative to the note.

## Learned in PR 1

- **Everything a guitar needs is about 100 numbers and 50 to 59 body resonances,** 10 KB for both. Coefficients depend on the sample
  rate and the pitch, so the engine works them out.
- **The sound hole's frequency is derived, not fitted:** it is where the bridge stands still between the air and top resonances.
  `tests/tables_test.cpp` finds it again from the body in the table. If a body changes, it has to change too.
- **The references use one pluck place per guitar,** the median the research fitted (12.3 cm from the bridge on nylon, 11.3 on steel). The
  recorded players moved about, so single notes in `targets.csv` differ from `notes.csv` by more than the model's error.
- `notes.csv` measures each partial at the string's own frequency, before the body shifts it. The C++ must measure the same way.

## Learned in PR 2

- **The C++ is the research model.** In double precision, with the research's slow finger, the bridge moves the same to −135 dB, which is as
  far as the saved numbers go. One thing differs on purpose: a string stopped while it stretches lets go of the bridge at once, not a sample later.
- **As it plays (single precision, plucked at once), all 720 reference notes are within 0.2 dB in level and 0.5 cents in pitch.** The research's
  demo piece and strums are within 0.2 dB in every band from 80 Hz to 16 kHz (`tools/listen.py`).
- **The pluck has no delay,** and differs from the slow finger's by −33 dB or less (−27 over the first 20 ms, worst on the low E, where
  the finger's own thump is missing).
- **Energy never rises** in any step, with seven strings on the bridge.
- **One pass, not two.** With each mode's state kept as a force on the bridge, finishing one sample and preparing the next is one loop.
- **The radiation curve is 24 resonators side by side,** fitted as the sample rate is set, instead of 1,024 taps: within about 0.3 dB nearly
  everywhere, up to 0.7 around the steel's sharp corner near 8 kHz and at the very top.
- **Speed,** × real time on one cloud core, every string plucked hard four times a second (`guitar_play --speed`; the browser is WebAssembly under Node, without synthkit):

  | Strings | Native | Browser, SIMD | Browser, plain |
  |---|---|---|---|
  | 6 | 22 | 19 | 6 |
  | 12 | 11 | 10 | 3 |
  | 16 | 8 | 7.5 | 2.4 |

  SIMD is on, so the page needs Chrome, Edge, Firefox, or Safari from 16.4. Plucking all the strings at once takes at most 9 % of a
  128-sample block with six, 20 % with sixteen.
- **Stretching is still over half the cost** at first. It drops its highest partials as they stop mattering and rests on quiet strings,
  which changes the sound by −85 dB or less while it is loud.
- **Dying notes did get slow,** as on the flute: undriven modes shrank to numbers that take processors many times as long. Modes are cleared below
  10⁻¹⁵ N, and a silent guitar sleeps and costs nothing. Undamped, it takes 38 s (nylon) or more to get there.
- **Left alone in the plan:** the research's frequency-domain check wasn't brought over, as matching the time-stepped model to −135 dB covers it.

## Learned in PR 3

- **Both ways to play agree exactly** where they should: eight open chords come out the same, sample for sample, as a guitar and as a keyboard.
- **Keyboard mode plays E1 to C7,** not any key. Below E2 it is the low E string, slacker; above B5, higher frets than a guitar has. All 69 keys
  sound; how good the added ones are is for the ear. It needed 16 spare strings, not 10, as the high strings can't reach a low cluster.
- **Pull equally hard, not equally far.** With the research's fixed pull, plucking 4 cm from the bridge peaked 7 dB (nylon) and 10 dB (steel) higher than
  at 12 cm. Now the force stays the same wherever the string is plucked, and that chord peaks 2 dB lower. At 12 cm nothing changes.
- **A hand has to land gently.** Damping that began in one sample clicked at −44 dBFS above 8 kHz, worst on a low nylon string. Spread over
  about 10 ms it is at −70.
- **Level.** A phrase is at −21.7 LUFS on nylon and −21.1 on steel, which is 4 dB up on the nylon at the same pull. A hard E chord peaks near −3 dBFS; ten hard notes
  in Keyboard mode can touch the limiter by about 1 dB. That is quieter than the horn (−11.5): guitars are all peak. For PRs 4 and 9.
- **Brightness isn't balanced for loudness yet:** +12 dB makes a hard steel chord peak 12 dB higher. For PR 4.
- **The pitch wheel acts only as a note starts.** Bending a sounding string is PR 7.
- **Speed in the browser,** the whole page: 23 × real time for a six-string phrase, 12.5 for sixteen notes across the keyboard.
- Random playing, 960 passages in both modes, on both guitars: no note left sounding.

## Learned in PR 4

- **Ring, Lift and Stop are three things a hand does.** The release time of PR 3 was none of them: a guitarist's finger coming off stops a fretted
  note and leaves an open one. With Ring, chords run into each other when they change strings: if that muddies playing, Lift is the cure. PR 5
  could also stop strings the new position leaves.
- **Letting strings ring needs a way to stop them:** the soft pedal rests the hand on them, and all notes off does too.
- **Neighbouring keys differed by up to 12 dB** at the same touch. Real guitars do this too (3 to 4 dB from note to note in the recordings, standard
  deviation), but it's the other way from what a keyboard player expects. At 100 % Evenness no step is above 0.9 dB; it starts at 75 %. It took a table for each
  strength, as hard steel notes lean on the pick and the stretching.
- **Evenness changes only the level.** Pulling further would also bring up the stretching, which goes with the square. So a note's gain now leaves its tone
  alone, to −90 dB; that is also what a crossfade in a multi needs.
- **Soft to hard is about 12 dB** now, from 22. The recorded players went from soft to hard in 7 to 11. Dynamics at 200 % widens it again, downwards.
- **Tilting the pluck changes its loudness** (±2 dB for 8°), as the bridge hears the up-and-down part. Variation now leaves that out.
  Its sizes are judgement, smaller than the players' spread: 12 % in place, 1 dB, 1.5 dB in tone, 8°, at 100 %.
- **The sound cut out at high Variation** (the owner, playing PR 4). At 200 % about 1 pluck in 75 was tilted level with the top or past it, and making up for the
  tilt's loudness then divided by nothing, or turned the level negative, which sent the stretching the wrong way: +612 dB, and silence until Stop all sound. The tilt now
  stays between 15° and 70°, a level can't be negative, and a guitar that runs away anyway stops itself and plays the next note.
  The tests had only tried Variation at 100 %: **test each control at both ends, over thousands of notes.**
- **The stretching feeds the bridge and takes nothing back,** so it isn't covered by the energy balance. It runs away above 50 mm of pull; a hard pluck is 3.
- **The −3 dBFS target wasn't met and was dropped.** The hardest strum peaks near −2, and six strings at the same instant at full velocity near 0, where the limiter takes up to 0.5 dB.
  Lower would leave ordinary playing too quiet. Sixteen hard low keys, or a hard steel chord with Brightness at +12, go 4 to 5 dB into it.

## Learned in PR 5

- **A chord played from the bottom up is the hard case.** Its first notes land on open strings that its last ones need. The lowest-fret rule of PR 3 lost
  35 of 333 notes of barre chords that way, and none played from the top down.
- **Plan the hand again instead of moving notes.** When a note finds no good string, the hand is planned anew for all the keys that are down. Notes that sound go
  on as they were plucked, and only the string they count as changes; the newcomer may sound on a further copy of a string. Nothing audible moves, and 82
  chord shapes in six orders lose no note and stay within five frets; 478 of 492 come out as the book has them.
- **In the owner's own playing** (499 notes, the PR 4 diagnostics) the held bass G had been cut off 12 times. Now it never is. The 11 notes still cut
  were all asked of two strings at once: no guitarist could hold them.
- **When a string must be given up, it's the nearest note's,** not the oldest: a melody steps on over a held bass.
- **Where a note is played depends on what came before,** as for a player: after high notes the hand stays up the neck until two seconds' rest. Position at 1st stops that.
- Placing and plucking a note took at most 30 µs.
- **For PR 11:** in a multi, the neck shows the voice being edited; dots of the voice before may stay on it after a switch.

### After PR 5

- **Notes stayed on the neck and in the voice count after they had died away** (the owner, after going to Keyboard and back). A note whose key or sustain pedal was
  still down never ended. Most likely the pedal stayed on from Keyboard mode. Now a note ends when its string is still, about 90 dB down.

## Risks

| Risk | Where | If it goes wrong |
|---|---|---|
| Changing a string's length while it sounds clicks or adds energy | PR 7 | Crossfade two copies of that string |
| The browser can't run several guitars in a multi, or Keyboard mode with many strings | PRs 2, 3, 12 | Less stretching, as a quality setting |
| Automatic fingering picks odd strings | PR 5 | Fixed positions and keyswitches |
| Soft notes stay too bright | PRs 4, 10 | Known and unexplained in the research: a fitted curve, as now |

## Listening log

| Round | The owner heard | What was measured | Change |
|---|---|---|---|
| Research, rounds 1 to 4 | Steel: "sounding a lot closer now", the rest can wait for the synth | See the research guide, §5.1 | |
| Research, the nylon after its refit | "Nylon sounds good" | | This plan goes ahead with both |
| PR 3 | Release is unclear: "on a guitar it would normally sustain unless the next note is on that string". Soft keys "a little bit too quiet". Keep the lower notes | 22 dB from the softest key to the hardest; the recorded players used 7 to 11 | PR 4: strings ring on; about 12 dB |
| PR 4 | The sound cut out at high Variation. Later: Ring is no problem, soft notes "sound better", Evenness at 75 % "is good" | +612 dB from a pluck tilted past level | Fixed in PR 4; the rest stays as it is |
| PR 5 | The neck "is great", the playing "sounds very natural", different from Keyboard "in a good way". Notes stay on the neck after they are done | Notes held by a key or the pedal never ended | They end when their string is still |
| PR 6, first version | "The defaults are good". Can't hear Accent. Strings in between should be filled as an option, "otherwise it should be up to the player" | Accent moved only the level, over 37 ms, and keys' velocities worked against it | One strength per stroke, Accent changes the tone too; Fill Strings |
| PR 6, second version | "Sounds good!" | | |
| PR 7, first version | Slides "really low, even when I turn slur up all the way"; hammer-ons "could be a little louder too" | A slide only carried on what was left of the note, and Slur Level didn't touch it | The finger feeds the string at each fret; hammer-ons and pull-offs about 3 dB stronger |
| PR 7, second version | "Hammer on almost works", but the first note comes back with "a hard attack like it's been picked" | The string was freed in one sample, and the pull had a nail's edge: its highs were as strong as a pluck's | A finger rolls off over 0.2 ms (`Slur::leave`); a test holds every slur's attack at least 8 dB under a pluck's |
| PR 7, third version | Merged | | |
| Blind test 1 (nylon and steel G2, C4, B4) | 3 of 6, guessing but for steel G2: a pick scraping on the wound string. "Most of them were close" | No scrape in the model; real low steel strings 1 to 15 dB richer at 6 to 10 kHz at the start | Pick Scrape, 50 % as recorded. Test 2: steel F2, C♯3, C3, F♯3, G3, D♯3, nylon A2, C3 |
| PR 8½, Pick Scrape (#10 on GitHub) | "Sounds great!" Blind test 2 is still open | | On to the mics |
| PR 9, first version | "The mic feature sounds great!" EQ should come before room and mics; wants a sustain control and more mod destinations | | EQ first, Sustain, 8 routes to nearly every knob |
