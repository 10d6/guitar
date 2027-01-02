// Checks src/model/Hands.h: who gets which string, that both ways to play agree where they should, and that all ends.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    Player q(0, false);
    const auto bass = q.on(43), b = q.on(47), c = q.on(48);   // three notes, and only two strings that have them
    check(q.sounds(bass) && !q.sounds(b) && q.sounds(c), "C3 over B2 and a held G2 takes the B's string, not the bass's");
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
  {  // chords as a guitarist fingers them: every note stays, within reach, whatever order the keys come in
    struct Shape { const char* name; int fret[6]; bool moves; };   // from string 6 to 1; -1: not played
    const std::vector<Shape> shapes = {
        {"E", {0, 2, 2, 1, 0, 0}, true}, {"Em", {0, 2, 2, 0, 0, 0}, true}, {"E7", {0, 2, 0, 1, 0, 0}, true}, {"A", {-1, 0, 2, 2, 2, 0}, true}, {"Am", {-1, 0, 2, 2, 1, 0}, true},
        {"A7", {-1, 0, 2, 0, 2, 0}, true}, {"D", {-1, -1, 0, 2, 3, 2}, true}, {"Am7", {-1, 0, 2, 0, 1, 0}, false}, {"Dm", {-1, -1, 0, 2, 3, 1}, false}, {"D7", {-1, -1, 0, 2, 1, 2}, false},
        {"C", {-1, 3, 2, 0, 1, 0}, false}, {"C7", {-1, 3, 2, 3, 1, 0}, false}, {"Cmaj7", {-1, 3, 2, 0, 0, 0}, false}, {"Cadd9", {-1, 3, 2, 0, 3, 0}, false}, {"G", {3, 2, 0, 0, 0, 3}, false},
        {"G7", {3, 2, 0, 0, 0, 1}, false}, {"Fmaj7", {-1, -1, 3, 2, 1, 0}, false}, {"B7", {-1, 2, 1, 2, 0, 2}, false}, {"Dsus4", {-1, -1, 0, 2, 3, 3}, false}};
    int lost = 0, wide = 0, same = 0, all = 0, differ = 0;
    std::uint32_t dice = 1;
    for (const auto& shape : shapes)
      for (int up = 0; up <= (shape.moves ? 9 : 0); ++up)
        for (int way = 0; way < 6; ++way) {                        // low to high, high to low, three shuffles, together
          std::vector<int> keys;
          for (int i = 0; i < 6; ++i) if (shape.fret[i] >= 0) keys.push_back(kGuitars[0].strings[5 - i].midi + shape.fret[i] + up);
          if (way == 1) std::reverse(keys.begin(), keys.end());
          if (way >= 2 && way < 5) for (std::size_t i = keys.size() - 1; i > 0; --i) { dice = dice * 1664525 + 1013904223; std::swap(keys[i], keys[(dice >> 16) % (i + 1)]); }
          Player p(0, false), k(0, true);
          Hands::Note n[6], m[6];
          for (std::size_t i = 0; i < keys.size(); ++i) n[i] = m[i] = {static_cast<std::uint32_t>(i + 1), static_cast<double>(keys[i]), touch(kGuitars[0], 0.5)};
          if (way == 5) { p.hands->play(n, static_cast<int>(keys.size())); k.hands->play(m, static_cast<int>(keys.size())); }
          else for (std::size_t i = 0; i < keys.size(); ++i) { p.hands->play(&n[i], 1); k.hands->play(&m[i], 1); }
          int low = 99, high = 0, as = 0;
          for (std::size_t i = 0; i < keys.size(); ++i) {
            if (!p.hands->sounds(n[i].place, n[i].id)) { ++lost; continue; }
            const int f = p.hands->fretOf(n[i].place), s = p.hands->stringOf(n[i].place);
            if (f) { low = std::min(low, f); high = std::max(high, f); }
            as += shape.fret[5 - s] >= 0 && shape.fret[5 - s] + up == f;
          }
          ++all;
          wide += high - low > 4;
          same += as == static_cast<int>(keys.size());
          p.run(0.02);
          k.run(0.02);
          differ += p.sound != k.sound;
        }
    check(!lost, "chord shapes up the neck, in six orders: notes lost", lost);
    check(!wide, "    chords stretched past five frets", wide);
    check(same > all * 9 / 10, "    exactly the book's fingering, of 492", same);
    check(!differ, "    chords that differ played as a keyboard", differ);
  }
  {  // asked-for strings and places on the neck
    Player p(0, false);
    p.s.string = 3;
    p.run(0.001);
    const auto n = p.on(57), low = p.on(43);
    check(p.hands->stringOf(n.place) == 3 && p.hands->fretOf(n.place) == 7, "String 4 (D): A3 is at its 7th fret", p.hands->fretOf(n.place));
    check(p.hands->stringOf(low.place) == 5, "    and a note it hasn't got goes where it can");
    Player q(0, false);
    q.s.position = 7;
    q.run(0.001);
    int inside = 0, far = 0;                // D#3, G#3, C#4 and A#4 are a fret outside it on any string
    for (int m = 47; m <= 74; ++m) { const auto k = q.on(m); const int f = q.hands->fretOf(k.place); inside += f >= 7 && f <= 10; far += f < 6 || f > 11; q.off(k); q.run(0.01); }
    check(inside == 24 && !far, "7th position: 24 of the notes from B2 to D5 are within its four frets, the others one outside", inside);
    Hands::Note c{9999, 64, touch(kGuitars[0], 0.5), 2};
    Player r(0, false);
    r.hands->play(&c, 1);
    check(r.hands->stringOf(c.place) == 2 && r.hands->fretOf(c.place) == 9, "a note sent to string 3: E4 at its 9th fret", r.hands->fretOf(c.place));
  }
  {  // the hand goes up the neck with the notes, and comes back after a rest
    Player p(0, false);
    for (int m : {72, 74, 76}) { const auto n = p.on(m); p.run(0.1); p.off(n); }
    const int up = p.hands->hand();
    p.run(2.5);
    check(up >= 7 && p.hands->hand() == 1, "after E5 the hand is at fret", up);
  }
  for (int way = 0; way < 4; ++way) {  // a note ends once its string is still, even with its key or the pedal down
    Player p(way & 1, way >= 2);
    p.s.keyUp = KeyUp::Ring;
    p.s.pedal = 1;
    std::vector<Player::Note> notes;
    for (int m : {40, 47, 52, 56, 59, 64}) notes.push_back(p.on(m));
    p.off(notes[0]);
    p.run(2);
    int early = 0, late = 0;
    for (const auto& n : notes) early += p.sounds(n);
    p.run(18);
    for (const auto& n : notes) late += p.sounds(n);
    for (int i = 0; i < Hands::places(); ++i) late += p.hands->stateOf(i) != 0;
    check(early == 6 && !late, way >= 2 ? "held for 20 s as a keyboard: notes still counted" : "held for 20 s as a guitar: notes still counted", late);
    check(p.level(19, 20) < -40, "    and nothing audible was cut: level at the end", p.level(19, 20));
  }
  {  // filling in the strings between a chord's notes
    const auto filled = [](int g, std::vector<int> v) {
      Player p(g, false);
      int more[8];
      const int n = p.hands->fill(v.data(), static_cast<int>(v.size()), more);
      v.insert(v.end(), more, more + n);
      std::sort(v.begin(), v.end());
      return v;
    };
    using V = std::vector<int>;
    check(filled(1, {48, 55, 60, 64}) == V{48, 52, 55, 60, 64}, "C3 G3 C4 E4 becomes the open C chord");
    check(filled(1, {45, 60, 64}) == V{45, 52, 57, 60, 64} && filled(1, {40, 56, 59, 64}) == V{40, 47, 52, 56, 59, 64}, "open A minor and E");
    check(filled(1, {41, 57, 60, 65}) == V{41, 48, 53, 57, 60, 65} && filled(1, {43, 59, 62, 67}) == V{43, 50, 55, 59, 62, 67}, "F and G with a barre");
    check(filled(1, {48, 60, 64}) == V{48, 52, 60, 64}, "C and E alone: no G is made up");
    check(filled(1, {48, 52, 55}) == V{48, 52, 55}, "C3 E3 G3: no strings between, nothing added");
    check(filled(1, {64}) == V{64}, "a single note stays one");
    int wrong = 0, lost = 0, chords = 0, added = 0, more[8];
    for (int g = 0; g < 2; ++g)
      for (int root = 40; root < 60; ++root)
        for (const V& shape : {V{0, 7}, V{0, 12}, V{0, 16}, V{0, 15}, V{0, 7, 16}, V{0, 7, 15}, V{0, 12, 16, 19}, V{0, 12, 15, 19}, V{0, 16, 19, 24}, V{0, 10, 16}, V{0, 7, 24}, V{0, 19, 24, 28}}) {
          V v;
          for (int s : shape) v.push_back(root + s);
          for (const bool up : {false, true}) {
            Player p(g, false);
            const int n = p.hands->fill(v.data(), static_cast<int>(v.size()), more);
            V all = v;
            for (int i = 0; i < n; ++i) {
              bool tone = false;
              for (int c : v) tone = tone || (more[i] - c) % 12 == 0;
              wrong += !tone || more[i] <= v.front() || more[i] >= v.back() || std::count(all.begin(), all.end(), more[i]);
              all.push_back(more[i]);
            }
            std::sort(all.begin(), all.end());
            if (up) std::reverse(all.begin(), all.end());
            ++chords;
            added += n;
            std::vector<Player::Note> on;                     // strummed: one after the other
            for (int m : all) { on.push_back(p.on(m)); p.run(0.0075); }
            int still = 0;
            for (const auto& o : on) still += p.sounds(o);
            int keep = 0;                                     // against the chord as it was: filling must not cost a note of it
            { Player q(g, false); V w = v; if (up) std::reverse(w.begin(), w.end()); std::vector<Player::Note> o2; for (int m : w) { o2.push_back(q.on(m)); q.run(0.0075); } for (const auto& o : o2) keep += q.sounds(o); }
            lost += std::max(0, keep + n - still);
          }
        }
    check(!wrong, "filled chords: notes that aren't the chord's, outside it, or there already", wrong);
    check(!lost, "    notes lost when strummed, down and up", lost);
    check(2 * added > chords, "    notes added to each, on average", static_cast<double>(added) / chords);
  }
  {  // slurs: a key that goes down while the last one is held
    const auto with = [](int g, Slurs how, bool keyboard = false) { Player p(g, keyboard); p.s.slurs = how; p.s.keyUp = KeyUp::Stop; p.hands->set(p.s); return p; };
    const auto slurred = [](Player& p, double pitch, double v = 0.7) {
      ++p.id;
      Hands::Note n{p.id, pitch, touch(kGuitars[p.s.guitar], v)};
      n.slur = true;
      p.hands->play(&n, 1);
      return Player::Note{n.place, p.id};
    };
    for (const bool keyboard : {false, true}) {
      Player p = with(1, Slurs::Hammer, keyboard);
      const auto a = slurred(p, 57); p.run(0.3);
      const auto b = slurred(p, 59); p.run(0.3);
      check(a.place == b.place && p.sounds(a) && p.sounds(b) && p.hands->fretOf(b.place) == 4, keyboard ? "a hammer-on, as a keyboard" : "a hammer-on: the same string, two frets up, and the first note waits");
      p.off(b); p.run(0.1);
      check(p.hands->fretOf(a.place) == 2 && p.sounds(a) && !p.sounds(b), "    let go: the first comes back");
      const auto c = slurred(p, 60); p.run(0.1); p.off(a); p.run(0.1); p.off(c); p.run(0.5);
      check(p.hands->stateOf(c.place) != 2 && p.level(1.35, 1.4) < p.level(0, 0.3) - 55, "    both let go: it ends as a plucked note does, dB", p.level(1.35, 1.4) - p.level(0, 0.3));
    }
    {
      Player p = with(1, Slurs::Hammer);
      const auto a = slurred(p, 57); p.run(0.3);
      const auto b = slurred(p, 59); p.run(0.3);
      p.off(b); p.run(0.01); p.off(a); p.run(0.05);
      check(p.hands->fretOf(b.place) == 4, "two keys let go together: the first doesn't come back");
      Player q = with(1, Slurs::Hammer);
      const auto c = slurred(q, 48); q.run(0.01); const auto d = slurred(q, 52); q.run(0.01); const auto e = slurred(q, 55);
      check(c.place != d.place && d.place != e.place && q.sounds(c), "a rolled chord is plucked");
      q.run(0.5);
      const auto f = slurred(q, 57);
      check(q.sounds(f) && f.place == e.place, "a melody over two held notes is slurred");
      Player r = with(1, Slurs::Hammer);
      const auto g = slurred(r, 52); r.run(0.3);
      check(slurred(r, 64).place != g.place, "an octave away is plucked");
      Player o = with(1, Slurs::Hammer);
      const auto h = o.on(57); o.run(0.3);
      check(o.on(59).place != h.place, "and so is what may not be slurred, as in a strum");
    }
    {
      Player p = with(1, Slurs::Slide);
      p.s.slide = 0.2;
      const auto a = slurred(p, 57); p.run(0.3);
      const auto b = slurred(p, 64); p.run(0.5);
      check(a.place == b.place && p.hands->fretOf(b.place) == 9, "a slide of seven frets stays on its string");
      double most = 0, before = 0;
      const auto jump = [&](double from, double to) { double m = 0; for (auto i = static_cast<std::size_t>(from * 48000); i < static_cast<std::size_t>(to * 48000); ++i) m = std::max(m, std::abs(static_cast<double>(p.sound[i] - 2 * p.sound[i - 1] + p.sound[i - 2]))); return m; };
      before = jump(0, 0.1); most = jump(0.3, 0.5);
      check(most < 0.7 * before, "    and has no edge like a pluck's: its sharpest moment against that, dB", db(most / before));
    }
    for (int g = 0; g < 2; ++g) {                               // no finger may sound like a pick
      const auto edge = [](const Player& p, double from) {      // the highs in the 30 ms from there
        double e = 0;
        for (auto i = static_cast<std::size_t>(from * 48000); i < static_cast<std::size_t>((from + 0.03) * 48000); ++i) { const double d = static_cast<double>(p.sound[i] - 2 * p.sound[i - 1] + p.sound[i - 2]); e += d * d; }
        return db(std::sqrt(e));
      };
      double on = 0, back = 0, down = 0;
      for (const int m : {45, 51, 56, 60, 65}) {
        Player p = with(g, Slurs::Hammer);
        p.run(0.1);
        slurred(p, m); p.run(0.4);
        const auto second = slurred(p, m + 2); p.run(0.3);
        p.off(second); p.run(0.3);
        const double pluck = edge(p, 0.1);
        on += (edge(p, 0.5) - pluck) / 5;
        back += (edge(p, 0.815) - pluck) / 5;
        Player q = with(g, Slurs::Slide);
        q.run(0.1);
        slurred(q, m + 3); q.run(0.4); slurred(q, m + 1); q.run(0.3);
        double most = -200;
        for (double t = 0.5; t < 0.62; t += 0.01) most = std::max(most, edge(q, t));
        down += (most - edge(q, 0.1)) / 5;
      }
      check(on < -8, g ? "steel: a hammer-on's attack against a pluck's, dB" : "nylon: a hammer-on's attack against a pluck's, dB", on);
      check(back < -8, "    the first note coming back, dB", back);
      check(down < -8, "    a slide down, dB", down);
    }
    for (int g = 0; g < 2; ++g) {                               // a slide from a note that has nearly gone
      const auto slide = [&](int m, double db) { Player p = with(g, Slurs::Slide); p.s.slurDb = db; slurred(p, m); p.run(1.5); slurred(p, m + 5); p.run(0.4); return p.level(1.64, 1.9); };
      double less = 0, more = 0;
      for (const int m : {47, 52, 57, 61}) {
        Player plucked = with(g, Slurs::Off); plucked.on(m + 5); plucked.run(0.3);
        less += (slide(m, 0) - plucked.level(0.02, 0.28)) / 4;
        more += (slide(m, 12) - slide(m, 0)) / 4;
      }
      check(less > -9 && less < 1, g ? "steel: a slide after 1.5 s, against a pluck, dB" : "nylon: a slide after 1.5 s, against a pluck, dB", less);
      check(more > 6, "    and with Slur Level up by 12 dB, more by", more);
    }
    for (int g = 0; g < 2; ++g) {                               // how strong a finger is, against a pluck as hard, on a silent string
      double on = 0, off = 0;
      int count = 0;
      for (const int m : {45, 52, 57, 62, 66, 71}) {
        Player plucked = with(g, Slurs::Off); plucked.on(m + 2); plucked.run(0.3);
        Player up = with(g, Slurs::Hammer); slurred(up, m, 0.7); up.run(1.5); slurred(up, m + 2); up.run(0.3);
        Player down = with(g, Slurs::Hammer); slurred(down, m + 4, 0.7); down.run(1.5); slurred(down, m + 2); down.run(0.3);
        on += up.level(1.5, 1.8) - plucked.level(0, 0.3); off += down.level(1.5, 1.8) - plucked.level(0, 0.3); ++count;
      }
      check(on / count < -1 && on / count > -12, g ? "steel: a hammer-on after 1.5 s, against a pluck, dB" : "nylon: a hammer-on after 1.5 s, against a pluck, dB", on / count);
      check(off / count < -1 && off / count > -12, "    a pull-off, dB", off / count);
    }
    {  // anything at all
      std::uint32_t r = 5;
      const auto dice = [&](int n) { r = r * 1664525u + 1013904223u; return static_cast<int>((r >> 10) % static_cast<std::uint32_t>(n)); };
      int stuck = 0;
      double loudest = -200, left = -200;
      for (int run = 0; run < 60; ++run) {
        Player p = with(run & 1, static_cast<Slurs>(1 + (run >> 1) % 2), (run >> 2) & 1);
        p.s.slurDb = 12; p.s.slide = 0.02 + 0.01 * dice(20); p.s.vary = 2; p.s.even = 1;
        std::vector<Player::Note> down;
        for (int i = 0; i < 120; ++i) {
          const int what = dice(8);
          if (what < 4 || down.empty()) down.push_back(slurred(p, 45 + dice(30), 0.01 * dice(101)));
          else if (what < 7) { const auto at = static_cast<std::size_t>(dice(static_cast<int>(down.size()))); p.off(down[at]); down.erase(down.begin() + static_cast<std::ptrdiff_t>(at)); }
          for (const auto& n : down) p.hands->bend(n.place, n.id, 0.01 * dice(2401) - 12);
          p.s.wheel = dice(3) - 1;
          p.run(0.001 * dice(120));
        }
        const double end = static_cast<double>(p.sound.size()) / 48000;
        for (const auto& n : down) p.off(n);
        p.run(1.5);
        loudest = std::max(loudest, p.level(0, end));
        left = std::max(left, p.level(end + 1, end + 1.5));
        for (const auto& n : down) stuck += p.sounds(n) && p.hands->stateOf(n.place) == 2;
      }
      check(!stuck && left < loudest - 50, "60 random players with wild bends: left a second after, dB", left - loudest);
      check(loudest < 45, "    and never too loud, dB", loudest);
    }
  }
  {  // palm mutes, harmonics and squeaks, held to AG-PT-set's recordings where it has them
    const auto tone = [](const Player& p, double from, double to, double hz) {
      double re = 0, im = 0;
      const auto a = static_cast<std::size_t>(from * 48000), b = static_cast<std::size_t>(to * 48000);
      for (std::size_t i = a; i < b; ++i) {
        const double x = static_cast<double>(i - a) / static_cast<double>(b - a), w = static_cast<double>(p.sound[i]) * (1 - std::cos(6.283185307 * x));
        re += w * std::cos(6.283185307 * hz * static_cast<double>(i) / 48000);
        im += w * std::sin(6.283185307 * hz * static_cast<double>(i) / 48000);
      }
      return db(2 * std::hypot(re, im) / static_cast<double>(b - a));
    };
    const auto hz = [](double pitch) { return 440 * std::exp2((pitch - 69) / 12); };
    double low = 0, high = 0, level = 0;
    for (const int m : {47, 52, 57, 61}) {
      Player open(1, false), mute(1, false);
      mute.s.palm = 200;
      mute.run(0.2);
      const auto n = mute.on(m); open.run(0.2); open.on(m);
      mute.run(0.5); open.run(0.5);
      (void)n;
      low += (tone(mute, 0.21, 0.27, hz(m)) - tone(mute, 0.31, 0.37, hz(m))) * 10 / 4;
      high += (tone(mute, 0.21, 0.24, 4 * hz(m)) - tone(mute, 0.24, 0.27, 4 * hz(m))) / 0.03 / 4;
      level += (mute.level(0.2, 0.45) - open.level(0.2, 0.45)) / 4;
    }
    check(low > 19 && low < 130, "a palm mute: the fundamental fades by, dB/s (recordings, from 80 to 320 Hz: 19 to 130)", low);
    check(high > 135 && high < 400, "    the fourth partial (135 to 400)", high);
    check(level > -7.7 && level < -0.3, "    its level against a plain note, dB (-7.7 to -0.3)", level);
    {
      Player p(1, false);
      p.on(45); p.run(0.5);
      p.s.palm = 200;
      double before = 0, after = 0;
      const auto jump = [&](double from, double to) { double m = 0; for (auto i = static_cast<std::size_t>(from * 48000); i < static_cast<std::size_t>(to * 48000); ++i) m = std::max(m, std::abs(static_cast<double>(p.sound[i] - 2 * p.sound[i - 1] + p.sound[i - 2]))); return m; };
      p.run(0.3);
      before = jump(0.4, 0.5); after = jump(0.5, 0.6);
      check(after < 1.2 * before, "a palm that lands on a ringing string doesn't click: against before", after / before);
      check(p.level(0.75, 0.8) < p.level(0.4, 0.5) - 8, "    and mutes it, dB in 0.3 s", p.level(0.75, 0.8) - p.level(0.4, 0.5));
    }
    for (int g = 0; g < 2; ++g)
      for (const int k : {2, 3, 4}) {
        Player p(g, false);
        p.s.harmonic = k;
        p.hands->set(p.s);
        p.on(57); p.run(0.8);
        if (std::getenv("SHOW")) for (int n = 1; n < 2 * k; ++n) std::printf("   g%d k%d n%d early %.0f late %.0f\n", g, k, n, tone(p, 0.05, 0.3, n * hz(57)), tone(p, 0.4, 0.7, n * hz(57)));
        double others = -200;
        for (int n = 1; n < 2 * k; ++n) if (n % k) others = std::max(others, tone(p, 0.4, 0.7, n * hz(57)));
        check(tone(p, 0.4, 0.7, k * hz(57)) > others + 8, g ? "steel: a harmonic over whatever else is left, dB" : "nylon: a harmonic over whatever else is left, dB", tone(p, 0.4, 0.7, k * hz(57)) - others);
      }
    {  // squeak: the difference it makes
      const auto slide = [](int from, int to, double seconds, double loud) {
        Player p(1, false);
        p.s.slurs = Slurs::Slide; p.s.slide = seconds; p.s.squeak = loud;
        p.hands->set(p.s);
        Hands::Note a{1, static_cast<double>(from), touch(kGuitars[1], 0.7)}, b{2, static_cast<double>(to), touch(kGuitars[1], 0.7)};
        b.slur = true;
        p.hands->play(&a, 1); p.run(0.3);
        p.hands->play(&b, 1); p.run(0.6);
        return p;
      };
      const auto squeak = [&](int from, int to, double seconds) { Player with = slide(from, to, seconds, 0.02), without = slide(from, to, seconds, 0); for (std::size_t i = 0; i < with.sound.size(); ++i) with.sound[i] -= without.sound[i]; return with; };
      const auto crossings = [](const Player& p, double from, double to) { int n = 0; for (auto i = static_cast<std::size_t>(from * 48000); i < static_cast<std::size_t>(to * 48000); ++i) n += (p.sound[i] > 0) != (p.sound[i - 1] > 0); return n / (2 * (to - from)); };
      const Player fast = squeak(42, 47, 0.1), slow = squeak(42, 47, 0.4), plain = squeak(66, 71, 0.1);
      check(fast.level(0.33, 0.37) > slow.level(0.45, 0.55) + 5, "squeak: faster is louder, dB", fast.level(0.33, 0.37) - slow.level(0.45, 0.55));
      check(crossings(fast, 0.33, 0.37) > 1.5 * crossings(slow, 0.45, 0.55), "    and higher, times", crossings(fast, 0.33, 0.37) / crossings(slow, 0.45, 0.55));
      check(fast.level(0.5, 0.6) < fast.level(0.33, 0.37) - 25, "    gone once the finger stops, dB", fast.level(0.5, 0.6) - fast.level(0.33, 0.37));
      double left[2];
      for (const int loud : {0, 1}) {                          // its note is struck again while the slide is still gathering speed
        Player p(1, false);
        p.s.slurs = Slurs::Slide; p.s.slide = 0.3; p.s.squeak = 0.08 * loud; p.s.keyUp = KeyUp::Stop;
        p.hands->set(p.s);
        Hands::Note a{101, 42, touch(kGuitars[1], 0.7)}, b{102, 49, touch(kGuitars[1], 0.7)};
        b.slur = true;
        p.hands->play(&a, 1); p.run(0.3);
        p.hands->play(&b, 1); p.run(0.1);
        const auto n = p.on(49);
        p.run(0.3); p.off(n); p.run(2);
        left[loud] = p.level(2.2, 2.7);
      }
      check(left[1] < left[0] + 3, "    none left when the note is struck again in mid-slide, dB more", left[1] - left[0]);
      check(plain.level(0.3, 0.5) < -150, "    none on a plain string, dB", plain.level(0.3, 0.5));
    }
  }
  {  // a pick's scrape: on steel's wound strings, and nowhere else
    const auto difference = [](int g, double pitch, double velocity) {
      Player with(g, false), without(g, false);
      with.s.scrape = 1;
      with.hands->set(with.s);
      with.on(pitch, velocity); without.on(pitch, velocity);
      with.run(0.5); without.run(0.5);
      for (std::size_t i = 0; i < with.sound.size(); ++i) with.sound[i] -= without.sound[i];
      const double note = without.level(0.02, 0.2);
      return std::array<double, 3>{with.level(0, 0.05) - note, with.level(0.3, 0.5) - note, with.level(0, 0.5)};
    };
    const auto low = difference(1, 43, 0.5), soft = difference(1, 43, 0.1);
    check(low[0] > -45 && low[0] < -15, "a pick's scrape on a low steel string, against the note, dB", low[0]);
    check(low[1] < low[0] - 6, "    and it dies away, dB", low[1] - low[0]);
    check(soft[2] < low[2] - 5, "    softer when the pluck is, dB", soft[2] - low[2]);
    check(difference(1, 66, 0.5)[2] < -150 && difference(0, 43, 0.5)[2] < -150, "    none on plain strings, nor on nylon");
  }
  if (failures) std::printf("%d FAILED\n", failures); else std::printf("OK\n");
  return failures != 0;
}
