// Acoustic Guitar. The guitar itself is in src/model/; this connects it to synthkit.
//
// Six strings share one bridge, so they can't be one voice each. The kit's voices are silent: they say which notes are
// held (pedals, arpeggiator and all) and at what pitch, and the guitar sounds in processGlobal (synthkit/API.md §4a).
#include <synthkit/synth.h>

#include <algorithm>
#include <cmath>

#include "model/Hands.h"

using namespace sk;

struct AcousticGuitar;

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
  double pitch = 60;
  guitar::Pluck pluck;
};

struct AcousticGuitar : Synth {
  Param kind, playAs, place, bright, dynamics, even, vary, keyUp, release, ring, halfPedal;
  guitar::Hands hands;
  static constexpr int kKeys = 64;
  Key* keys[kKeys] = {};
  int keyCount = 0;
  std::uint32_t ids = 0;
  std::uint64_t block = 1;

  void defineParams(ParamBuilder& b) override {
    kind = b.add("guitar").name("Guitar").choices({"Nylon", "Steel"}).group("Guitar");
    playAs = b.add("play.as").name("Play As").choices({"Guitar", "Keyboard"}).group("Guitar");
    place = b.add("pluck.place").name("Position").range(2, 30).log().def(12).unit("cm").modulatable().group("Pluck");
    bright = b.add("pluck.bright").name("Brightness").range(-12, 12).def(0).unit("dB").modulatable().group("Pluck").cc(74);
    dynamics = b.add("touch.dynamics").name("Dynamics").range(0, 200).def(100).unit("%").modulatable().group("Touch");
    even = b.add("touch.even").name("Evenness").range(0, 100).def(75).unit("%").group("Touch");
    vary = b.add("touch.vary").name("Variation").range(0, 200).def(60).unit("%").group("Touch");
    keyUp = b.add("hand.keyup").name("Key Up").choices({"Ring", "Lift", "Stop"}).group("Hands");
    release = b.add("hand.release").name("Stop Time").range(0.02, 1).log().def(0.1).unit("s").group("Hands").cc(72);
    ring = b.add("hand.ring").name("Ring").range(0, 100).def(100).unit("%").group("Hands");
  }

  std::unique_ptr<Voice> makeVoice() override {
    auto v = std::make_unique<Key>(*this);
    if (keyCount == kKeys) sk::fail("more voices than AcousticGuitar::kKeys");
    keys[keyCount++] = v.get();
    return v;
  }

  void prepare(const PrepareInfo& info) override {
    halfPedal = info.param("sk.halfPedal");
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
  if (!waiting) return;
  pitch = 69 + 12 * std::log2(ctx.pitchHz() / 440);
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
  hands.set(s);

  for (const auto& e : ctx.events()) {
    if (e.isCC(120)) hands.stop();
    if (e.isCC(123)) hands.hush();
    if (!e.isNoteOn()) continue;
    Key* first = nullptr;                                 // the voice this note-on started; none if the kit took it for a doubled press
    for (int i = 0; i < keyCount; ++i) {
      Key* k = keys[i];
      if (k->waiting && k->seen == block && k->note == e.note && k->channel == e.channel && (!first || k->id < first->id)) first = k;
    }
    if (!first) continue;
    first->waiting = false;
    first->pluck.gain = static_cast<double>(e.gain);
    first->place = hands.play(first->id, first->pitch, first->pluck);
  }
  for (int i = 0; i < keyCount; ++i) {
    Key* k = keys[i];
    if (k->seen == block && !k->up) continue;
    hands.letGo(k->place, k->id);                         // let go, or its voice was taken away
    if (k->seen != block) k->waiting = false;
  }
  ++block;

  float mono[kControlBlock] = {};
  hands.render(mono, io.frames);
  constexpr float kLevel[] = {0.0141f, 0.0224f};   // nylon, steel: a hard E chord peaks near -3 dBFS, and both are about as loud
  for (int i = 0; i < io.frames; ++i) io.add(i, kLevel[s.guitar] * mono[i]);
}

SK_SYNTH(AcousticGuitar)
