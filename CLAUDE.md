# Acoustic Guitar — notes for Claude

Acoustic Guitar is a synth built on synthkit (the `synthkit/` submodule, pinned).
The owner plays it and gives feedback; Claude writes the code and opens PRs.
The owner tests via the PR's GitHub Pages preview, and installs the plugin zips
from CI at milestones.

**Read [`docs/PLAN.md`](docs/PLAN.md) first:** the PRs in order, what each has
to achieve, and what is already known. Update it in every PR.

## The model

- `src/model/` is the guitar: plain C++20, no synthkit, no allocation while
  playing. `Guitar.h` has the strings, bridge and body; `Radiation.h` what a microphone hears of them; `Simd.h` four
  numbers at a time; `Hands.h` which string a note gets, how hard it is plucked and what stops it; `Mics.h` the pair of mics and Compress.
- `src/Synth.cpp` connects it to the kit. The kit's voices are silent: each tells the guitar when its note starts, at what pitch
  and with what settings, and when its key (and any pedal) is up. The sound is made in `processGlobal`, so per-note matrix routes
  work only for what a voice reads as its note starts (Position, Brightness, Pick Scrape, Evenness, Variation) and vibrato.
- A scenario's matrix routes go inside an inline `patch` object; a `mod` beside `params` is ignored without a word.
- Order of the sound: strings and body, EQ, mics and room, Compress.
- `src/model/Strum.h` turns held keys into strokes, from `processEvents`. A note it sends must not end in the sample it starts in (the kit puts
  note-offs first, and the end is lost).
- `Guitar::bend` and `Guitar::slur` change a string while it sounds; `Hands::slur` decides when a key slurs. `String::behind` are the keys still down
  that were slurred from.
- `Guitar::palm` and `Guitar::touch` are flesh on a stretch of the string: a loss per mode, by how much it moves there.
- `Hands::cost` is what makes a place on the neck good or bad; `tests/hands_test.cpp` holds it to 82 chord shapes in six orders. In `Hands`, a
  string's `string` and `fret` are how it was plucked, and `on` is the string of the neck it counts as: they differ once the hand was planned again.
- The neck on the page (`ui/custom.js`) hears of changes by message. Look at a screenshot after changing it: the page test doesn't see a squashed one.
- `src/model/Even.h` is generated: run `build/guitar_even > /tmp/Even.h && cp /tmp/Even.h src/model/Even.h` after anything that
  changes how loud single notes are (tables, touch, radiation). `tests/hands_test.cpp` fails if it no longer fits.
- `Pluck::gain` changes only the level; `Pluck::pull` also changes the tone, as more swing stretches the string more.
- The default mic place keeps the tone the owner approved (`tests/mics_test.cpp`). The mics' level match (`Mics::place`) and `kRoomPower` are fitted to renders: measure again after changing either.
- To hear or measure the guitar alone, set `mic.on` and `room.on` to 0. Runs that check an ending need `room.on=0`; Compress brings up fading tails, which isn't a stuck note.
- By default strings ring on after a key is let go, as the owner asked. Scenarios and stress runs that check an ending set
  `hand.keyup` to 2 (Stop) in Guitar mode.
- `tests/hands_test.cpp`: a chord a guitar can play must be the same, sample for sample, in both ways to play.
- Scenarios name presets by file (`"steel"`), not by name. After adding a preset, run `cmake -S . -B build` again.
- `Guitar<float>` plays; `Guitar<double>` is only for holding it to the research.
- `tests/model_test.cpp` does that. Where a later PR improves on the research, change the limit or the reference on
  purpose and say so, rather than loosening it.
- `build/guitar_play` plays the model alone, and `--speed steel 12` times it. `python3 tools/listen.py
  ../instrument-research OUT` plays one piece on both models.
- **Very small numbers are slow,** and the browser can't flush them. Anything that can die away without being driven has
  to be cleared (`Guitar::clear`). Check by timing a long fade, natively without flushing.
- `src/model/Tables.h` and `tests/reference/` are generated. Never edit them:
  change `tools/tables.py` and run it. It needs a checkout of
  10d6/instrument-research (private, so CI can't run it):
  `pip install numba scipy`, then `python3 tools/tables.py ../instrument-research`
  (about 2 minutes); `--check` compares instead of writing.
- The physics, the listening log and what was tried and dropped are in that
  repo: start with `docs/plucked_strings/guitar_model.md`.
- Strings are numbered from the top: 1 is the high E, 6 the low E.
- `tools/blind.py` makes a blind test, real guitar against this one. Its pages hold recordings: send them, never commit them.
- This repo is public. Don't add recordings. Measured numbers are fine, with their source.

## Ground rules

1. **`synthkit/API.md` is the contract.** Work in this repo needs only that
   page plus this repo (`synthkit/PAGE.md` says what the kit's page already
   gives a player). Don't read synthkit's source to build the synth; if the
   page is missing something, note it and fix the doc in a synthkit PR.
2. **Don't edit `synthkit/` here.** Kit changes go to the synthkit repo; this
   repo then moves the submodule to the new commit in its own PR.
3. **Real-time safety** (API.md §4a): no allocation, locks, I/O or exceptions
   in `start`, `release`, `render`, `processGlobal`, `processEvents`, `tune`,
   `allocateVoice`. Allocate in `prepare`. No `throw`/`catch` anywhere.
4. **Stable identifiers.** Parameter IDs, `synth.json` `id`, `pluginCode`,
   `vendorCode` and `bundleId`, and the order of `links`, never change once
   released. Patches store real
   units.
5. **Verify by rendering** before every PR: `--check` passes, and listen to
   (or look at) the renders when the change is audible.
6. Escape hatches and custom state (API.md §4, §5a) are the way to do unusual
   things. A feature moves into the kit when a second synth needs it. The
   kit's key settings are features in `synth.json` (API.md §2): this synth
   starts with transpose, scale and interval on and counter and echo off.
   Decide before the first release; turning one off afterwards breaks saved
   projects.
7. **Porting a browser sketch?** Use the Web Audio blocks (`sk::wa`, API.md
   §8a), which match the browser's nodes sample for sample, and compare the
   port's renders with the sketch's. Input from the page that isn't a
   parameter is a message (§9b); a look of the synth's own is `ui/page.js`
   (§9a), with `ui/style.css` for styling either page.

## Fresh workspace

A new session starts without the toolchains. Install them first (Ubuntu; the
same script CI uses):

```
git submodule update --init
synthkit/tools/ci/deps.sh native && synthkit/tools/ci/deps.sh web && synthkit/tools/ci/deps.sh plugin
```

Playwright/Chromium for the browser test: usually preinstalled (try
`NODE_PATH=$(npm root -g)`), else `npm install --no-save playwright@1.48.2 &&
npx playwright install --with-deps chromium`. synthkit's CLAUDE.md has more
(pluginval, a local JUCE checkout).

## Commands

```
cmake -S . -B build -G Ninja && cmake --build build
./build/guitar_render --check . --out build/renders
ctest --test-dir build -R '^guitar_' -E '_check$' --output-on-failure   # the model's own tests
./build/guitar_render tests/chord.json --out x.wav
./build/guitar_render --params
python3 synthkit/tools/stress.py build/guitar_render 300 hand.keyup=2 room.on=0   # random playing: every note must stop (API.md §10; effects' mix at 0)

# browser page (API.md §11)
cmake -S . -B build-web -G Ninja -DCMAKE_TOOLCHAIN_FILE=synthkit/cmake/wasm32-wasi.cmake && cmake --build build-web
node synthkit/web/test/browser-test.cjs build-web/web/guitar.html build-web/test tests/chord.json
node synthkit/web/test/bench-web.cjs build-web/web/guitar.html tests/chord.json   # browser speed

# plugins (API.md §12)
cmake -S . -B build-plugin -G Ninja -DSYNTHKIT_PLUGIN=ON -DSYNTHKIT_WEB_UI_DIR=$PWD/build-web/web && cmake --build build-plugin
```

## CI

Every PR: native checks, the browser page (Chromium test + browser-vs-native
comparison), a Pages preview linked on the PR, and plugin builds for Windows,
macOS and Linux (plugin check, pluginval, auval) with a zip per OS. A `v*` tag
publishes a release. The steps live in `synthkit/tools/ci/`.
