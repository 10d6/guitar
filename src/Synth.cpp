// Acoustic Guitar. The guitar itself is in src/model/; this connects it to synthkit.
//
// Six strings share one bridge, so they can't be one voice each. The kit's voices are silent: they say which notes are
// held (pedals, arpeggiator and all) and at what pitch, and the guitar sounds in processGlobal (synthkit/API.md §4a).
#include <synthkit/synth.h>

#include <algorithm>
#include <cmath>

#include "model/Hands.h"
#include "model/Strum.h"

using namespace sk;

struct AcousticGuitar;

constexpr double kSqueak = 0.02;   // N per m/s with Squeak half way

struct Key : Voice {
  explicit Key(AcousticGuitar& s) : synth(s) {}
  void start(const NoteOn& n, const StartInfo& s) override;
  void render(VoiceContext& ctx, Buffer& out) override;
  bool active() const override;

  AcousticGuitar& synth;
  std::uint32_t id = 0;        // 0: nothing started yet
  int note = 0, channel = 0, place = -1;
  bool waiting = false;        // started, not plucked yet
  bool up = false;             // the key, and any pedal holding it
  std::uint64_t seen = 0;      // the block it was last rendered in
  double pitch = 60;           // without the bend
  double phase = 0, swing = 0, age = 0;   // of the vibrato: turns; semitones from end to end; s since the note began
  double bend = 0;             // as the note began
  guitar::Pluck pluck;
};

struct AcousticGuitar : Synth {
  Param kind, playAs, place, bright, dynamics, even, vary, keyUp, release, ring, position, string, channels, halfPedal, autoStrum, chordKeys, strumTime, accent, strumWait, fill, arp, slurs, slideTime, slurLevel, vibrato, vibratoRate, vibratoDelay, wheelVibrato, bendRange, palm, harmonics, squeak, scrape;
  MessageId neck, hand, ask;     // the page's fretboard: (place, string, fret, state), (fret), and the page asking for all of it
  guitar::Hands hands;
  guitar::Strum strum;
  bool struck[128] = {};         // notes a stroke sent: those are never slurred
  double wheel = 0, blockTime = 0;
  int palmKey = -1, harmonicKey = -1;       // the keys that hold them down, -1: up
  static constexpr int kKeys = 64;
  Key* keys[kKeys] = {};
  int keyCount = 0;
  std::uint32_t ids = 0;
  std::uint64_t block = 1;
  struct Shown { int string = -1, fret = -1, state = -1; };
  Shown shown[guitar::Hands::places() + 1];       // what the page has been told; the last is the hand

  void defineParams(ParamBuilder& b) override {
    kind = b.add("guitar").name("Guitar").choices({"Nylon", "Steel"}).group("Guitar");
    playAs = b.add("play.as").name("Play As").choices({"Guitar", "Keyboard"}).group("Guitar");
    place = b.add("pluck.place").name("Position").range(2, 30).log().def(12).unit("cm").modulatable().group("Pluck");
    bright = b.add("pluck.bright").name("Brightness").range(-12, 12).def(0).unit("dB").modulatable().group("Pluck").cc(74);
    scrape = b.add("pluck.scrape").name("Pick Scrape").range(0, 100).def(50).unit("%").group("Pluck");
    dynamics = b.add("touch.dynamics").name("Dynamics").range(0, 200).def(100).unit("%").modulatable().group("Touch");
    even = b.add("touch.even").name("Evenness").range(0, 100).def(75).unit("%").group("Touch");
    vary = b.add("touch.vary").name("Variation").range(0, 200).def(60).unit("%").group("Touch");
    keyUp = b.add("hand.keyup").name("Key Up").choices({"Ring", "Lift", "Stop"}).group("Hands");
    release = b.add("hand.release").name("Stop Time").range(0.02, 1).log().def(0.1).unit("s").group("Hands").cc(72);
    position = b.add("left.position").name("Hand Position").choices({"Auto", "1st", "2nd", "3rd", "4th", "5th", "6th", "7th", "8th", "9th", "10th", "11th", "12th"}).group("Left Hand");
    string = b.add("left.string").name("String").choices({"Auto", "6 (low E)", "5 (A)", "4 (D)", "3 (G)", "2 (B)", "1 (high E)"}).group("Left Hand");
    channels = b.add("left.channels").name("String per Channel").toggle().group("Left Hand");
    slurs = b.add("left.slur").name("Slurs").choices({"Off", "Hammer", "Slide"}).group("Left Hand");
    slurLevel = b.add("left.slurlevel").name("Slur Level").range(-12, 12).def(0).unit("dB").group("Left Hand");
    slideTime = b.add("left.slide").name("Slide Time").range(20, 600).log().def(120).unit("ms").group("Left Hand");
    wheelVibrato = b.add("vibrato.wheel").name("Wheel Depth").range(0, 100).def(40).unit("ct").group("Vibrato");
    vibrato = b.add("vibrato.depth").name("Always").range(0, 100).def(0).unit("ct").modulatable().group("Vibrato");
    vibratoDelay = b.add("vibrato.delay").name("Delay").range(0, 2).def(0.3).unit("s").group("Vibrato");
    vibratoRate = b.add("vibrato.rate").name("Rate").range(2, 9).def(5).unit("Hz").modulatable().group("Vibrato");
    palm = b.add("right.palm").name("Palm Mute").range(0, 100).def(0).unit("%").modulatable().group("Muting");
    harmonics = b.add("right.harmonics").name("Harmonics").choices({"Off", "Octave", "Octave + 5th", "2 Octaves"}).group("Muting");
    squeak = b.add("left.squeak").name("Squeak").range(0, 100).def(50).unit("%").group("Left Hand");
    chordKeys = b.add("strum.keys").name("Chord Keys").choices({"Play", "Silent"}).group("Strum");
    autoStrum = b.add("strum.auto").name("Auto Strum").choices({"Off", "Down", "Up", "Alternate"}).group("Strum");
    fill = b.add("strum.fill").name("Fill Strings").toggle().group("Strum");
    strumTime = b.add("strum.time").name("Strum Time").range(1, 80).log().def(7.5).unit("ms").group("Strum");
    accent = b.add("strum.accent").name("Accent").range(-12, 12).def(0).unit("dB").group("Strum");
    strumWait = b.add("strum.wait").name("Chord Wait").range(5, 60).def(25).unit("ms").group("Strum");
    ring = b.add("hand.ring").name("Ring").range(0, 100).def(100).unit("%").group("Hands");
  }

  void defineMessages(MessageBuilder& b) override {
    neck = b.add("neck");
    hand = b.add("neck.hand");
    ask = b.add("neck.ask");
  }

  // The keyswitches (synth.json): C0 any string, then C#0 to F#0 the strings from low to high, as String's choices; G0 to A0
  // are Slurs' choices; A#0 and B0
  // mute and make harmonics while they are held; C1 to D#1 strum. As a Guitar so do C2 to D#2, just below its lowest note and nearer to hand, and A#1 and B1 beside them; a Keyboard plays those as notes.
  void processEvents(EventContext& ctx) override {
    for (const auto& m : ctx.messages())
      if (m.is(ask)) for (auto& s : shown) s = {};
    const bool arpeggio = ctx.choice(arp) != 0;             // it plays the keys then, one by one
    const auto beats = [&](double seconds) { return static_cast<double>(ctx.seconds(seconds)); };
    guitar::Strum::Settings s;
    s.automatic = arpeggio ? guitar::Strum::Auto::Off : static_cast<guitar::Strum::Auto>(ctx.choice(autoStrum));
    s.silent = !arpeggio && ctx.choice(chordKeys) == 1;
    s.gap = beats(static_cast<double>(ctx.get(strumTime)) / 1000);
    s.uneven = static_cast<double>(ctx.get(vary)) / 100;
    s.accent = static_cast<double>(ctx.get(accent));
    s.wait = beats(static_cast<double>(ctx.get(strumWait)) / 1000);
    s.join = beats(s.join);
    s.tail = beats(s.tail);
    s.restart = beats(s.restart);
    if (ctx.on(fill) && !ctx.on(channels)) {
      s.with = &hands;
      s.fill = [](const void* h, const int* notes, int count, int* added) { return static_cast<const guitar::Hands*>(h)->fill(notes, count, added); };
    }
    strum.set(s);
    const auto send = [&](const guitar::Strum::Event& n) {
      if (n.on) struck[n.note & 127] = true;
      if (!n.on) { ctx.schedule(n.at, NoteOff{n.note, n.channel}); return; }
      MidiEvent e = NoteOn{n.note, static_cast<float>(n.velocity), n.channel};
      e.gain = static_cast<float>(n.gain);
      ctx.schedule(n.at, e);
    };
    const int first = ctx.choice(playAs) == 0 ? 36 : 24;
    for (const auto& e : ctx.in()) {
      strum.run(e.beat, send);
      bool hold = false;
      for (const int k : {0, 1}) {
        int& held = k ? harmonicKey : palmKey;
        if (e.isNoteOff() && e.note == held) held = -1;
        if (e.isNoteOn() && ((e.keyswitch && e.note == 22 + k) || (!e.keyswitch && first == 36 && e.note == 34 + k))) { held = e.note; hold = true; }
      }
      if (hold) continue;                                    // no note of a chord
      const int key = e.note - (e.keyswitch ? 24 : first);
      if ((e.isNoteOn() || e.isNoteOff()) && key >= 0 && key < 4 && (e.keyswitch || first == 36)) {
        if (e.isNoteOn() && !arpeggio)
          strum.stroke(e.beat, key >= 2, key == 1 ? guitar::Strum::Part::Low : key == 3 ? guitar::Strum::Part::High : guitar::Strum::Part::All, static_cast<double>(e.vel));
        if (e.isNoteOff() && !e.keyswitch) ctx.out(e);       // it may have gone down as a Keyboard's note
      } else if (e.keyswitch) {
        if (e.isNoteOn() && e.note <= 18) ctx.setParam(string, static_cast<float>(e.note - 12));
        if (e.isNoteOn() && e.note >= 19 && e.note <= 21) ctx.setParam(slurs, static_cast<float>(e.note - 19));
      } else if (e.isNoteOn()) {
        if (strum.press(e.beat, e.note, e.channel, static_cast<double>(e.vel), static_cast<double>(e.gain), send)) ctx.out(e);
      } else if (e.isNoteOff()) {
        if (strum.release(e.beat, e.note, e.channel, send)) ctx.out(e);
      } else {
        if (e.isCC(120) || e.isCC(123)) { strum.clear(); palmKey = harmonicKey = -1; }
        if (e.type == MidiEvent::Type::PitchBend) wheel = static_cast<double>(e.value);
        ctx.out(e);
      }
    }
    strum.run(ctx.blockEnd(), send);
  }

  void onTransportJump(EventContext& ctx) override {
    strum.jump(ctx.now());
    Synth::onTransportJump(ctx);
  }

  std::unique_ptr<Voice> makeVoice() override {
    auto v = std::make_unique<Key>(*this);
    if (keyCount == kKeys) sk::fail("more voices than AcousticGuitar::kKeys");
    keys[keyCount++] = v.get();
    return v;
  }

  void prepare(const PrepareInfo& info) override {
    halfPedal = info.param("sk.halfPedal");
    arp = info.param("arp.on");
    bendRange = info.param("bendRange");
    blockTime = kControlBlock / info.sampleRate;
    hands.prepare(info.sampleRate);
  }

  void processGlobal(GlobalContext& ctx, Buffer& io) override;
};

void Key::start(const NoteOn& n, const StartInfo&) {
  synth.hands.letGo(place, id);           // a stolen voice
  id = ++synth.ids;
  if (id == 0) id = ++synth.ids;
  note = n.note;
  channel = n.channel;
  place = -1;
  waiting = true;
  up = false;
  seen = synth.block;
}

void Key::render(VoiceContext& ctx, Buffer&) {
  seen = synth.block;
  up = ctx.released();
  const double bent = 69 + 12 * std::log2(ctx.pitchHz() / 440);
  if (!waiting) {
    // A finger on nylon rocks along the string and moves the pitch both ways; on steel it pushes the string aside, and that only
    // raises it. The depth is the whole swing, and comes and goes over a moment.
    age += synth.blockTime;
    const double always = age > static_cast<double>(ctx.get(synth.vibratoDelay)) ? static_cast<double>(ctx.get(synth.vibrato)) : 0;
    const double deep = up ? 0 : (always + static_cast<double>(ctx.modwheel()) * static_cast<double>(ctx.get(synth.wheelVibrato))) / 100;
    swing += (deep - swing) * std::min(1.0, synth.blockTime / 0.08);
    if (deep == 0 && swing < 1e-4) swing = phase = 0;
    else phase = std::fmod(phase + static_cast<double>(ctx.get(synth.vibratoRate)) * synth.blockTime, 1.0);
    const double turn = 2 * 3.14159265358979 * phase;
    synth.hands.bend(place, id, bent - pitch + swing / 2 * (ctx.choice(synth.kind) == 0 ? std::sin(turn) : 1 - std::cos(turn)));
    return;
  }
  bend = static_cast<double>(ctx.bend()) * static_cast<double>(ctx.get(synth.bendRange));
  pitch = bent - bend;
  age = phase = swing = 0;
  const int kind = ctx.choice(synth.kind);
  pluck = guitar::touch(guitar::kGuitars[kind], static_cast<double>(ctx.velocity()), static_cast<double>(ctx.get(synth.dynamics)) / 100);
  pluck.place = static_cast<double>(ctx.get(synth.place)) / 100;
  guitar::brighten(pluck, kind, static_cast<double>(ctx.get(synth.bright)));
}

bool Key::active() const { return waiting || synth.hands.sounds(place, id); }

void AcousticGuitar::processGlobal(GlobalContext& ctx, Buffer& io) {
  guitar::Hands::Settings s;
  s.guitar = ctx.choice(kind);
  s.keyboard = ctx.choice(playAs) == 1;
  s.keyUp = static_cast<guitar::KeyUp>(ctx.choice(keyUp));
  s.even = static_cast<double>(ctx.get(even)) / 100;
  s.vary = static_cast<double>(ctx.get(vary)) / 100;
  s.rest = ctx.cc(67) >= 0.5f;                            // the soft pedal
  s.release = static_cast<double>(ctx.get(release));
  s.ring = static_cast<double>(ctx.get(ring)) / 100;
  const double down = static_cast<double>(ctx.cc(64));   // read as the kit reads it (API.md §4)
  s.pedal = ctx.on(halfPedal) ? std::clamp((down - 0.1) / 0.75, 0.0, 1.0) : down >= 0.5 ? 1.0 : 0.0;
  s.position = ctx.choice(position);
  s.string = ctx.choice(string) ? 6 - ctx.choice(string) : -1;
  s.slurs = static_cast<guitar::Slurs>(ctx.choice(slurs));
  s.slide = static_cast<double>(ctx.get(slideTime)) / 1000;
  s.slurDb = static_cast<double>(ctx.get(slurLevel));
  const double mute = std::max(static_cast<double>(ctx.get(palm)) / 100, palmKey >= 0 ? 0.5 : 0.0), noisy = static_cast<double>(ctx.get(squeak)) / 100;
  s.palm = 800 * mute * mute;                             // half way is the players' usual, 200 per second; they ranged from about 60 to 230
  s.harmonic = ctx.choice(harmonics) ? ctx.choice(harmonics) + 1 : harmonicKey >= 0 ? 2 : 0;
  const double rough = static_cast<double>(ctx.get(scrape)) / 50;
  s.scrape = rough * rough;
  s.squeak = kSqueak * 4 * noisy * noisy;
  s.wheel = wheel * static_cast<double>(ctx.get(bendRange));
  hands.set(s);
  const bool byChannel = ctx.on(channels);

  // Keys that go down at the same moment are placed on the strings together.
  guitar::Hands::Note notes[16];
  Key* whose[16];
  int count = 0, sample = -1;
  const auto pluck = [&] {
    hands.play(notes, count);
    for (int i = 0; i < count; ++i) whose[i]->place = notes[i].place;
    count = 0;
  };
  for (const auto& e : ctx.events()) {
    if (e.isCC(120) || e.isCC(123)) pluck();
    if (e.isCC(120)) hands.stop();
    if (e.isCC(123)) hands.hush();
    if (!e.isNoteOn()) continue;
    Key* first = nullptr;                                 // the voice this note-on started; none if the kit took it for a doubled press
    for (int i = 0; i < keyCount; ++i) {
      Key* k = keys[i];
      if (k->waiting && k->seen == block && k->note == e.note && k->channel == e.channel && (!first || k->id < first->id)) first = k;
    }
    if (!first) continue;
    if (e.sample != sample || count == 16) pluck();
    sample = e.sample;
    first->waiting = false;
    first->pluck.gain = static_cast<double>(e.gain);
    whose[count] = first;
    notes[count++] = {first->id, first->pitch, first->pluck, byChannel && e.channel < 6 ? e.channel : -1, -1, first->bend, !struck[e.note & 127]};
    struck[e.note & 127] = false;
  }
  pluck();
  for (const bool behind : {true, false})                 // those behind a slurred one first, so that none comes back for nothing
    for (int i = 0; i < keyCount; ++i) {
      Key* k = keys[i];
      if ((k->seen == block && !k->up) || (behind && !(k->place >= 0 && hands.waits(k->place, k->id)))) continue;
      hands.letGo(k->place, k->id);                       // let go, or its voice was taken away
      if (k->seen != block) k->waiting = false;
    }
  ++block;

  float mono[kControlBlock] = {};
  hands.render(mono, io.frames);

  for (int i = 0; i <= guitar::Hands::places(); ++i) {    // tell the page what changed
    const bool last = i == guitar::Hands::places();
    const Shown is = last ? Shown{0, hands.hand(), 0} : Shown{hands.stringOf(i), hands.fretOf(i), hands.stateOf(i)};
    Shown& was = shown[i];
    if (is.state == was.state && (is.state == 0 ? !last || is.fret == was.fret : is.string == was.string && is.fret == was.fret)) continue;
    if (last ? ctx.post(hand, {static_cast<float>(is.fret)})
             : ctx.post(neck, {static_cast<float>(i), static_cast<float>(is.string), static_cast<float>(is.fret), static_cast<float>(is.state)})) was = is;
  }
  constexpr float kLevel[] = {0.0141f, 0.0224f};   // nylon, steel: a hard E chord peaks near -3 dBFS, and both are about as loud
  for (int i = 0; i < io.frames; ++i) io.add(i, kLevel[s.guitar] * mono[i]);
}

SK_SYNTH(AcousticGuitar)
