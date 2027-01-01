// Checks src/model/Strum.h: what a stroke plays, in what order and when, and that every note it starts also ends.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <vector>

#include "../src/model/Strum.h"

using guitar::Strum;

namespace {
int failures = 0;
void check(bool ok, const char* what, double value = 0) {
  std::printf("%s  %s (%.4g)\n", ok ? "ok  " : "FAIL", what, value);
  if (!ok) ++failures;
}
struct Player {
  Strum strum;
  Strum::Settings s;
  std::vector<Strum::Event> out;
  double now = 0;
  void to(double t) { strum.set(s); strum.run(t, [&](const Strum::Event& e) { out.push_back(e); }); now = t; }
  void down(int note, double v = 0.7) { strum.set(s); if (strum.press(now, note, 0, v, 1, [&](const Strum::Event& e) { out.push_back(e); })) out.push_back({true, note, 0, v, 1, now}); }
  void up(int note) { if (strum.release(now, note, 0, [&](const Strum::Event& e) { out.push_back(e); })) out.push_back({false, note, 0, 0, 1, now}); }
  void key(bool upward, Strum::Part part = Strum::Part::All, double v = 0.9) { strum.stroke(now, upward, part, v); }
  std::vector<int> notes(double from = -1) const { std::vector<int> n; for (const auto& e : out) if (e.on && e.at >= from) n.push_back(e.note); return n; }
  double at(std::size_t i) const { for (const auto& e : out) if (e.on && i-- == 0) return e.at; return -1; }
  int unbalanced() const {                 // notes started twice without an end between, ended without a start, or left on
    std::map<int, int> on;
    int bad = 0;
    std::vector<Strum::Event> heard = out;   // as the kit has them: by sample, and the ends before the starts in each
    const auto when = [](const Strum::Event& e) { return 2 * std::llround(e.at * 48000) + (e.on ? 1 : 0); };
    std::stable_sort(heard.begin(), heard.end(), [&](const auto& a, const auto& b) { return when(a) < when(b); });
    for (const auto& e : heard) { on[e.note] += e.on ? 1 : -1; bad += on[e.note] < 0 || on[e.note] > 1; }
    for (const auto& [note, n] : on) bad += n != 0;
    return bad;
  }
};
using V = std::vector<int>;
int middle(const void*, const int* notes, int count, int* added) {   // stands in for the hands: a note above the lowest, if there is room
  if (notes[count - 1] - notes[0] < 4) return 0;
  for (int n = notes[0] + 1; n < notes[count - 1]; ++n) {
    if (std::find(notes, notes + count, n) != notes + count) continue;
    added[0] = n;
    return 1;
  }
  return 0;
}
}  // namespace

int main() {
  {
    Player p;
    p.s.silent = true;
    for (int n : {55, 40, 64, 47, 59, 52}) p.down(n);
    p.to(1);
    check(p.out.empty(), "silent keys make no sound");
    p.key(false); p.to(2);
    check(p.notes() == V{40, 47, 52, 55, 59, 64}, "down: from low to high");
    check(std::abs(p.at(0) - 1) < 1e-9 && std::abs(p.at(5) - 1 - 5 * Strum::kUsual) < 1e-9, "at once, then evenly with no Variation", p.at(5) - 1);
    p.key(true); p.to(3);
    check(p.notes(2) == V{64, 59, 55, 52, 47, 40}, "up: from high to low");
    p.key(false, Strum::Part::Low); p.to(4);
    check(p.notes(3) == V{40, 47, 52}, "the low strings only");
    p.key(true, Strum::Part::High); p.to(5);
    check(p.notes(4) == V{64, 59, 55}, "the high strings only");
    for (int n : {55, 40, 64, 47, 59, 52}) p.up(n);
    p.key(false); p.to(6);
    check(p.notes(5).empty(), "no keys: nothing to strum");
    check(!p.unbalanced(), "every note ended once", p.unbalanced());
  }
  {
    Player p;
    p.s.silent = true;
    p.key(false); p.down(48); p.down(52);                 // the strum key came first in the list
    p.to(0.02); p.down(55); p.to(0.1); p.down(60); p.to(1);
    check(p.notes() == V{48, 52, 55}, "keys with the strum key, or just after it, are in the stroke; later ones aren't", static_cast<double>(p.notes().size()));
  }
  {
    Player p;
    p.down(48); p.down(52); p.to(1); p.key(false); p.to(2); p.up(48); p.up(52); p.to(3);
    check(p.notes() == V{48, 52, 48, 52} && !p.unbalanced(), "keys that play are played again by a strum key");
  }
  {
    Player p;
    p.s.automatic = Strum::Auto::Alternate;
    const auto chord = [&](double t) { p.to(t); p.down(52); p.to(t + 0.01); p.down(48); p.to(t + 0.02); p.down(55); p.to(t + 0.2); for (int n : {48, 52, 55}) p.up(n); };
    chord(0); chord(0.5); chord(1); chord(3);
    p.to(4);
    check(p.notes() == V{48, 52, 55, 55, 52, 48, 48, 52, 55, 48, 52, 55}, "alternating: down, up, down, and down after a rest");
    check(std::abs(p.at(0) - p.s.wait) < 1e-9 && !p.unbalanced(), "after Chord Wait", p.at(0));
    Player q;
    q.s.automatic = Strum::Auto::Down;
    q.down(48); q.down(52); q.to(0.005); q.up(48); q.up(52); q.to(1);
    check(q.notes() == V{48, 52} && !q.unbalanced(), "a chord let go at once still sounds, and ends");
  }
  {
    Player p;
    p.s.silent = true;
    p.s.accent = 6; p.s.uneven = 1;
    for (int n : {40, 47, 52, 55, 59, 64}) p.down(n);
    double sum = 0, square = 0, most = 0;
    int count = 0;
    for (int i = 0; i < 2000; ++i) {
      p.to(i + 1); p.out.clear(); p.key(i & 1); p.to(i + 1.9);
      for (std::size_t k = 1; k < 6; ++k) { const double g = p.at(k) - p.at(k - 1); sum += g; square += g * g; most = std::max(most, g); ++count; }
    }
    const double mean = sum / count, spread = std::sqrt(square / count - mean * mean) / mean;
    check(std::abs(spread - 0.46) < 0.05, "Variation at 100 %: gaps as uneven as the players'", spread);
    check(most < 4 * Strum::kUsual, "and none too long", most);
    double first = 0, last = 0;
    for (const auto& e : p.out) if (e.on) { if (first == 0) first = e.gain; last = e.gain; }
    check(std::abs(20 * std::log10(last / first) - 6) < 1e-6, "Accent: the last string against the first, dB", 20 * std::log10(last / first));
  }
  {
    Player p;
    p.s.fill = middle;
    p.down(48); p.down(60); p.to(1); p.key(false); p.to(2); p.up(48); p.to(3);
    check(p.notes(1) == V{48, 49, 60} && p.notes(0).size() == 5, "filled: a strum adds a note, the keys alone don't");
    check(std::none_of(p.out.begin(), p.out.end(), [](const auto& e) { return !e.on && e.note == 49; }), "it stays while a key is down");
    p.up(60); p.to(4);
    check(!p.unbalanced(), "and ends with the last one");
    Player q;
    q.s.fill = middle; q.s.silent = true;
    q.down(48); q.down(60); q.key(false); q.to(1); q.up(48); q.up(60); q.down(50); q.down(62); q.key(false); q.to(2);
    check(q.notes(1) == V{50, 51, 62}, "another chord: another note");
    q.up(50); q.up(62); q.to(3);
    check(!q.unbalanced(), "and the first one's ended");
    Player a;
    a.s.fill = middle; a.s.automatic = Strum::Auto::Down;
    a.down(48, 0.2); a.down(60, 0.8); a.to(0.01); a.up(48); a.up(60); a.to(1);
    check(a.notes() == V{48, 49, 60} && !a.unbalanced(), "Auto Strum fills too, even a chord let go at once");
    bool even = true;
    for (const auto& e : a.out) even = even && (!e.on || std::abs(e.velocity - 0.5) < 1e-9);
    check(even, "Auto Strum: one strength for the stroke, the keys' average");
  }
  {
    Player p;
    p.down(48); p.down(52); p.key(false); p.to(1); p.up(48); p.up(52); p.to(2);
    check(!p.unbalanced() && p.notes().size() == 4, "a chord and a strum key in the same sample");
    Player q;
    q.s.automatic = Strum::Auto::Down;
    q.down(48); q.to(q.s.wait); q.up(48); q.to(1);
    check(!q.unbalanced() && q.notes().size() == 1, "a key let go in the sample its note starts in");
  }
  {  // anything at all: every setting changed while keys go down and up
    int bad = 0;
    std::uint32_t r = 7;
    const auto dice = [&](int n) { r = r * 1664525u + 1013904223u; return static_cast<int>((r >> 10) % static_cast<std::uint32_t>(n)); };
    for (int run = 0; run < 500; ++run) {
      Player p;
      bool down[128] = {};
      double since[128] = {};
      for (int i = 0; i < 300; ++i) {
        p.to(p.now + dice(40) * 0.001);
        const int n = 40 + dice(20);
        switch (dice(12)) {
          case 0: p.s.automatic = static_cast<Strum::Auto>(dice(4)); break;
          case 1: p.s.silent = dice(2); break;
          case 2: p.s.gap = 0.001 * (1 + dice(80)); break;
          case 3: case 4: p.key(dice(2), static_cast<Strum::Part>(dice(3))); break;
          case 5: p.s.fill = dice(2) ? &middle : nullptr; break;
          default:
            if (down[n] && p.now == since[n]) break;   // the kit itself keeps a key's own down and up in order
            if (down[n]) p.up(n); else { p.down(n); since[n] = p.now; }
            down[n] = !down[n];
        }
      }
      p.to(p.now + 0.01);
      for (int n = 0; n < 128; ++n) if (down[n]) p.up(n);
      p.to(p.now + 5);
      bad += p.unbalanced() != 0;
    }
    check(!bad, "500 random players: every note starts once and ends once", bad);
  }
  if (failures) std::printf("%d failed\n", failures); else std::puts("OK");
  return failures != 0;
}
