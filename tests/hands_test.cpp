// Checks src/model/Hands.h: who gets which string, that both ways to play agree where they should, and that all ends.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>

#include "../src/model/Hands.h"
#include "loudness.h"

using namespace guitar;

namespace {
int failures = 0;
void check(bool ok, const char* what, double value = 0) {
  std::printf("%s  %s (%.4g)\n", ok ? "ok  " : "FAIL", what, value);
  if (!ok) ++failures;
}
double db(double x) { return 20 * std::log10(std::max(x, 1e-12)); }

struct Player {
  std::unique_ptr<Hands> hands = std::make_unique<Hands>();
  Hands::Settings s;
  std::uint32_t id = 0;
  std::vector<float> sound;
  Player(int guitar, bool keyboard) { s.guitar = guitar; s.keyboard = keyboard; hands->prepare(48000); hands->set(s); }
  struct Note { int place; std::uint32_t id; };
  Note on(double pitch, double velocity = 0.7) { ++id; const int place = hands->play(id, pitch, touch(kGuitars[s.guitar], velocity)); return {place, id}; }
  void off(Note n) { hands->letGo(n.place, n.id); }
  bool sounds(Note n) const { return hands->sounds(n.place, n.id); }
  void run(double seconds) {
    hands->set(s);
    for (int left = static_cast<int>(seconds * 48000); left > 0; left -= 32) {
      const std::size_t at = sound.size();
      const int n = std::min(32, left);
      sound.resize(at + static_cast<std::size_t>(n));
      hands->render(sound.data() + at, n);
    }
  }
  double level(double from, double to) const {
    double e = 0;
    const auto a = static_cast<std::size_t>(from * 48000), b = static_cast<std::size_t>(to * 48000);
    for (std::size_t i = a; i < b; ++i) e += static_cast<double>(sound[i]) * static_cast<double>(sound[i]);
    return db(std::sqrt(e / static_cast<double>(b - a)));
  }
};
}  // namespace

int main() {
  {  // every note of a guitar sounds, on a string that has it
    int silent = 0, wrong = 0;
    for (int g = 0; g < 2; ++g)
      for (int m = 40; m <= 83; ++m) {
        Player p(g, false);
        const auto n = p.on(m);
        p.run(0.2);
        silent += p.level(0, 0.2) < -20;
        wrong += n.place < 0 || kGuitars[g].strings[p.hands->stringOf(n.place)].midi + p.hands->fretOf(n.place) != m || p.hands->fretOf(n.place) > 5;
      }
    check(!silent, "every note from E2 to B5 sounds, on both", silent);
    check(wrong <= 2 * 14, "and lies within five frets where it can", wrong);   // above A4 only the first string goes higher
  }
  {
    Player p(0, false);
    check(p.on(39).place == -1 && p.on(84).place == -1, "a guitar hasn't got D#2 or C6");
    const auto e = p.on(40);
    p.run(0.1);
    const auto f = p.on(41);
    check(e.place == f.place && !p.sounds(e) && p.sounds(f), "F2 takes E2's string: nothing else can play it");
    const auto a = p.on(45), b = p.on(47);
    check(p.sounds(a) && p.sounds(b) == true && a.place != b.place, "B2 over a held A2 goes elsewhere, or takes the oldest string that has it");
  }
  {  // common chords: every note its own string
    const std::vector<std::vector<int>> chords = {{40, 47, 52, 56, 59, 64}, {45, 52, 57, 60, 64}, {48, 52, 55, 60, 64}, {50, 57, 62, 66}, {43, 47, 50, 55, 59, 67}, {41, 48, 53, 57, 60, 65}, {45, 52, 57, 61, 64}, {47, 54, 59, 62, 66}};
    int lost = 0;
    double apart = -999;
    for (int g = 0; g < 2; ++g)
      for (const auto& c : chords) {
        Player a(g, false), b(g, true);
        std::vector<Player::Note> notes;
        for (int m : c) { notes.push_back(a.on(m)); b.on(m); }
        for (const auto& n : notes) lost += !a.sounds(n);
        a.run(0.5);
        b.run(0.5);
        double d = 0, e = 0;
        for (std::size_t i = 0; i < a.sound.size(); ++i) { d += std::pow(a.sound[i] - b.sound[i], 2); e += std::pow(a.sound[i], 2); }
        if (!lost) apart = std::max(apart, db(std::sqrt(d / e)));
      }
    check(!lost, "open chords E, Am, C, D, G, F, A, Bm: every note keeps its string", lost);
    check(apart < -200, "and they are the same, sample for sample, played as a keyboard", apart);
  }
  for (int g = 0; g < 2; ++g) {  // a keyboard: anything together
    Player p(g, true);
    std::vector<Player::Note> notes;
    for (int i = 0; i < 16; ++i) notes.push_back(p.on(40 + i));
    std::set<int> places;
    for (const auto& n : notes) if (p.sounds(n)) places.insert(n.place);
    check(places.size() == 16, "sixteen neighbouring keys all sound", static_cast<double>(places.size()));
    p.run(1);
    for (const auto& n : notes) p.off(n);
    p.run(3);
    int left = 0;
    for (const auto& n : notes) left += p.sounds(n);
    check(!left, "and all end", left);
    int silent = 0;
    for (int m = 28; m <= 96; ++m) { Player q(g, true); q.on(m); q.run(0.2); const double l = q.level(0, 0.2); silent += l < -20 || l > 45; }
    check(!silent, "every key from E1 to C7 sounds", silent);
  }
  for (int g = 0; g < 2; ++g) {  // letting go, the pedal, the hand
    Player p(g, false);
    const auto n = p.on(50);
    p.run(0.5);
    p.off(n);
    p.run(3);
    const double before = p.level(0.4, 0.5);
    check(p.level(0.65, 0.75) - before < -25, "0.15 s after the key: dB down", p.level(0.65, 0.75) - before);
    check(p.level(3.4, 3.5) - before < -60, "3 s after: dB down", p.level(3.4, 3.5) - before);
    Player q(g, false);
    q.s.pedal = 1;
    const auto m = q.on(50);
    q.run(0.5);
    q.off(m);
    q.run(1);
    check(q.level(1.4, 1.5) - q.level(0.4, 0.5) > -25, "with the pedal it rings on: dB down after 1 s", q.level(1.4, 1.5) - q.level(0.4, 0.5));
    q.s.pedal = 0;
    q.run(3);
    check(q.level(4.4, 4.5) - q.level(0.4, 0.5) < -60 && !q.sounds(m), "until it comes up", q.level(4.4, 4.5) - q.level(0.4, 0.5));
  }
  {  // changing guitar, or how to play, or stopping, fades at once
    for (int what = 0; what < 3; ++what) {
      Player p(0, false);
      const auto n = p.on(45, 1);
      p.run(0.3);
      if (what == 0) p.s.guitar = 1;
      if (what == 1) p.s.keyboard = true;
      if (what == 2) p.hands->stop();
      p.run(0.2);
      double jump = 0, usual = 0;
      for (std::size_t i = 2; i < p.sound.size(); ++i) {
        const double d = std::abs(static_cast<double>(p.sound[i]) - 2 * static_cast<double>(p.sound[i - 1]) + static_cast<double>(p.sound[i - 2]));
        if (i > 9600 && i < 14390) usual = std::max(usual, d);
        if (i >= 14390) jump = std::max(jump, d);
      }
      check(!p.sounds(n) && p.level(0.32, 0.5) < -100, what == 0 ? "another guitar: the old note is gone" : what == 1 ? "another way to play: the same" : "all sound off: the same", p.level(0.32, 0.5));
      check(jump < 2 * usual, "    without a click: sharpest bend against before", jump / usual);
    }
  }
  {  // harder keys are louder, all the way
    double last = -999;
    bool rises = true;
    for (int v = 1; v <= 127; v += 6) { Player p(0, false); p.on(52, v / 127.0); p.run(0.3); const double l = p.level(0, 0.3); rises = rises && l > last; last = l; }
    check(rises, "louder with every step of velocity");
  }
  for (int g = 0; g < 2; ++g) {  // what a key let go does
    const auto after = [&](KeyUp k, int key, bool rest, bool hush) {
      Player p(g, false);
      p.s.keyUp = k;
      const auto n = p.on(key);
      p.run(0.3);
      p.off(n);
      p.s.rest = rest;
      if (hush) p.hands->hush();
      p.run(1);
      return p.level(1.1, 1.3) - p.level(0.2, 0.3);
    };
    check(after(KeyUp::Ring, 47, false, false) > -25, "Ring: a fretted note rings on", after(KeyUp::Ring, 47, false, false));
    check(after(KeyUp::Lift, 47, false, false) < after(KeyUp::Ring, 47, false, false) - 12, "Lift: it stops, but for what the other strings picked up", after(KeyUp::Lift, 47, false, false));
    check(after(KeyUp::Lift, 45, false, false) > -25, "    and an open one rings on", after(KeyUp::Lift, 45, false, false));
    check(after(KeyUp::Ring, 47, true, false) < -40, "the hand rests: all stops", after(KeyUp::Ring, 47, true, false));
    check(after(KeyUp::Ring, 47, false, true) < -40, "all notes off: the same", after(KeyUp::Ring, 47, false, true));
  }
  for (int g = 0; g < 2; ++g) {  // even along the neck
    for (double v : {0.2, 0.5, 1.0}) {
      std::vector<double> l[2];
      for (int e = 0; e < 2; ++e)
        for (int m = 40; m <= 83; ++m) { Player p(g, false); p.s.even = e; p.run(0.001); p.sound.clear(); p.on(m, v); p.run(0.4); l[e].push_back(loudness(p.sound)); }
      double step[2] = {};
      for (int e = 0; e < 2; ++e) for (std::size_t i = 1; i < l[e].size(); ++i) step[e] = std::max(step[e], std::abs(l[e][i] - l[e][i - 1]));
      std::printf("      %s, velocity %.1f: largest step between neighbours %.1f dB, evened out %.1f\n", kGuitars[g].name, v, step[0], step[1]);
      check(step[1] < 1.5, "Evenness: neighbouring notes are as loud", step[1]);
    }
    double last = -999, rise = 0;  // and from soft to hard without a jump
    for (int v = 0; v <= 127; ++v) { Player p(g, false); p.on(52, v / 127.0); p.run(0.4); const double l = loudness(p.sound); if (v) rise = std::max(rise, l - last); last = l; }
    check(rise < 0.5, "one step of velocity: at most this many dB louder", rise);
  }
  {  // a quieter zone is only quieter
    std::vector<float> s[2];
    for (int i = 0; i < 2; ++i) { Player p(1, false); Pluck q = touch(kGuitars[1], 1); q.gain = i ? 0.1 : 1; p.hands->play(1, 45, q); p.run(0.5); s[i] = p.sound; }
    double d = 0, e = 0;
    for (std::size_t i = 0; i < s[0].size(); ++i) { d += std::pow(static_cast<double>(s[1][i]) * 10 - static_cast<double>(s[0][i]), 2); e += std::pow(static_cast<double>(s[0][i]), 2); }
    check(db(std::sqrt(d / e)) < -60, "a note at a tenth of the level is the same note: difference, dB", db(std::sqrt(d / e)));
  }
  {  // plucks differ with Variation, and the same way each time
    double levels[2][12];
    for (int run = 0; run < 2; ++run) {
      Player p(0, false);
      p.s.vary = 1;
      p.run(0.001);
      for (double& l : levels[run]) { p.sound.clear(); p.on(52); p.run(0.4); l = loudness(p.sound); }
    }
    const auto [lo, hi] = std::minmax_element(levels[0], levels[0] + 12);
    check(*hi - *lo > 1 && *hi - *lo < 6, "Variation: twelve plucks spread over this many dB", *hi - *lo);
    check(std::equal(levels[0], levels[0] + 12, levels[1]), "    and a second time the same");
  }
  for (int g = 0; g < 2; ++g) {  // Variation all the way up: no pluck in thousands is out of the ordinary
    Player p(g, false);
    p.s.vary = 2;
    p.run(0.001);
    std::vector<double> peaks;
    for (int i = 0; i < 4000; ++i) {
      p.sound.clear();
      p.on(40 + (i * 7) % 44, 0.7);
      p.run(0.008);
      double most = 0;
      for (float v : p.sound) most = std::max(most, std::isfinite(v) ? std::abs(static_cast<double>(v)) : 1e30);
      peaks.push_back(db(most));
    }
    std::sort(peaks.begin(), peaks.end());
    check(peaks.back() < 40 && peaks.front() > 0, "4000 plucks at full Variation: the loudest, dB", peaks.back());
    std::printf("      the quietest %.1f, the middle one %.1f\n", peaks.front(), peaks[2000]);
  }
  for (double gain : {-1.0, 1e9}) {  // whatever goes wrong, the next note plays
    Player p(1, false), fresh(1, false);
    Pluck q = touch(kGuitars[1], 1);
    q.gain = gain;
    if (gain > 1) q.pull = 1;
    p.hands->play(1000, 45, q);
    p.run(1);
    p.sound.clear();
    p.on(64);
    fresh.on(64);
    p.run(0.5);
    fresh.run(0.5);
    check(std::abs(p.level(0, 0.5) - fresh.level(0, 0.5)) < 3, "after an impossible pluck the next note is as loud as ever: dB apart", p.level(0, 0.5) - fresh.level(0, 0.5));
  }
  if (failures) std::printf("%d FAILED\n", failures); else std::printf("OK\n");
  return failures != 0;
}
