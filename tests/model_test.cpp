// Holds src/model/ to the research model's numbers in tests/reference/ (tools/tables.py), and to physics.
//   guitar_model_test REPO [--show]      --show prints every comparison, not only the worst
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/model/Guitar.h"

using namespace guitar;
using Sound = std::vector<double>;

namespace {
constexpr double kPi = 3.14159265358979323846, kRate = 48000;
int failures = 0;
bool show = false;

void check(bool ok, const char* what, double value, const char* unit, double limit) {
  std::printf("%s  %s: %.3g %s (limit %.3g)\n", ok ? "ok  " : "FAIL", what, value, unit, limit);
  if (!ok) ++failures;
}
void below(const char* what, double value, const char* unit, double limit) { check(value <= limit, what, value, unit, limit); }

double db(double x) { return 20 * std::log10(std::max(x, 1e-12)); }
double rms(const Sound& x, std::size_t from, std::size_t to) {
  double e = 0;
  for (std::size_t i = from; i < to; ++i) e += x[i] * x[i];
  return std::sqrt(e / static_cast<double>(to - from));
}
// How far apart two sounds are, in dB below the first
double apart(const Sound& a, const Sound& b, std::size_t from, std::size_t to) {
  Sound d(a.size());
  for (std::size_t i = from; i < to; ++i) d[i] = a[i] - b[i];
  return db(rms(d, from, to)) - db(rms(a, from, to));
}

const GuitarSpec& spec(const char* name) { return kGuitars[std::strcmp(name, "steel") ? 0 : 1]; }

Pluck stroke(const GuitarSpec& g, int strength) {
  Pluck p;
  p.pull = g.strokes[strength].pull;
  p.halfWidth = g.strokes[strength].halfWidth;
  p.touchDb = g.strokes[strength].touchDb;
  p.place = g.pluckPlace;
  return p;
}

struct Event { double t; int string, fret, strength; bool stop; };
struct Scene { const char* name; const char* guitar; bool stretch; std::vector<Event> events; };
const std::vector<Scene> kScenes = {   // as TRACES in tools/tables.py
    {"steel_alone", "steel", true, {{0, 5, 3, 2, false}}},
    {"steel_no_stretch", "steel", false, {{0, 5, 3, 2, false}}},
    {"steel_refret", "steel", true, {{0, 3, 2, 1, false}, {.12, 3, 4, 1, false}}},
    {"nylon_beside", "nylon", true, {{0, 6, 0, 1, false}, {.08, 4, 5, 2, false}}},
    {"nylon_stopped", "nylon", true, {{0, 2, 1, 1, false}, {.12, 2, 1, 1, true}}}};

// The research's way: the finger lands for 12 ms, pulls for 18, and lets go at each event's time.
template <class R>
Sound slowly(const Scene& c, double seconds, bool raw) {
  const GuitarSpec& g = spec(c.guitar);
  auto model = std::make_unique<Guitar<R>>();
  model->prepare(kRate);
  model->setSpec(g);
  model->setRest(0, 0);
  if (!c.stretch) model->setStretch(0);
  Radiation air;
  air.prepare(kRate);
  air.setSpec(g);
  const double contact = .012, pull = .018, off = contact + pull + .002;
  const int lead = static_cast<int>(off * kRate), total = static_cast<int>(seconds * kRate) + lead;
  Sound y;
  for (int t = 0; t < total; ++t) {
    for (const Event& e : c.events) {
      const int release = static_cast<int>(std::lround((e.t + off) * kRate)), load = release - static_cast<int>(pull * kRate), land = load - static_cast<int>(contact * kRate), place = e.string - 1;
      if (t == land) model->damp(place, kFingerDamping);
      if (t == load) { model->fret(place, place, e.fret, g.strings[place].midi + e.fret); model->damp(place, kFingerDamping); }
      if (t == release) model->damp(place, 0);
      if (t >= load && t < release && !e.stop) model->push(place, stroke(g, e.strength), .5 - .5 * std::cos(kPi * (t + .5 - load) / (release - load)));
    }
    const double a = model->step(), s = raw ? a : air.process(a);
    if (t >= lead) y.push_back(s);
  }
  return y;
}

// The synth's way: each event at once.
template <class R>
Sound atOnce(const Scene& c, double seconds, bool rests = false) {
  const GuitarSpec& g = spec(c.guitar);
  auto model = std::make_unique<Guitar<R>>();
  model->prepare(kRate);
  model->setSpec(g);
  if (!rests) model->setRest(0, 0);
  if (!c.stretch) model->setStretch(0);
  Sound y;
  const int total = static_cast<int>(seconds * kRate);
  for (int t = 0; t < total; ++t) {
    for (const Event& e : c.events)
      if (t == static_cast<int>(std::lround(e.t * kRate))) {
        model->fret(e.string - 1, e.string - 1, e.fret, g.strings[e.string - 1].midi + e.fret);
        if (!e.stop) model->pluck(e.string - 1, stroke(g, e.strength));
      }
    float s = 0;
    model->render(&s, 1);
    y.push_back(static_cast<double>(s));
  }
  return y;
}

struct Table {
  std::vector<std::string> names;
  std::vector<std::vector<std::string>> rows;
  explicit Table(const std::string& path) {
    std::ifstream f(path);
    std::string line, cell;
    while (std::getline(f, line)) {
      if (line.empty() || line[0] == '#') continue;
      std::vector<std::string> r;
      std::stringstream s(line);
      while (std::getline(s, cell, ',')) r.push_back(cell);
      if (names.empty()) names = r; else rows.push_back(r);
    }
  }
  std::size_t column(const std::string& name) const { return static_cast<std::size_t>(std::find(names.begin(), names.end(), name) - names.begin()); }
};

void traces(const std::string& repo) {
  const Table t(repo + "/tests/reference/traces.csv");
  for (bool raw : {true, false}) {
    // Where a string is stopped while it stretches, the research leaves its last pull on the bridge for one sample more;
    // here it goes with the string. With that sample put back those scenes too agree to -136 dB (tried, PR 2).
    double worst = -999, stopped = -999;
    for (const Scene& c : kScenes) {
      const Sound y = slowly<double>(c, .25, raw);
      const std::size_t k = t.column(std::string(c.name) + (raw ? "_raw" : "_out"));
      Sound want, got;
      for (const auto& r : t.rows) { want.push_back(std::stod(r[k])); got.push_back(y[std::stoul(r[0])]); }
      const double d = apart(want, got, 0, want.size());
      if (show) std::printf("      %s %s: %.1f dB\n", c.name, raw ? "raw" : "out", d);
      if (!std::strcmp(c.name, "steel_refret") || !std::strcmp(c.name, "nylon_stopped")) stopped = std::max(stopped, d); else worst = std::max(worst, d);
    }
    if (raw) below("    where a sounding string is stopped", stopped, "dB", -60);
    below(raw ? "double precision against the research, bridge" : "the same, after the radiation filter", worst, "dB", raw ? -130 : -35);
  }
}

void atOnceAgainstSlowly() {
  double worst = -999, start = -999;
  for (const char* g : {"nylon", "steel"})
    for (int string = 1; string <= 6; ++string) {
      const Scene c{"", g, true, {{0, string, string % 3 * 2, 1, false}}};
      const Sound a = slowly<double>(c, .5, false), b = atOnce<double>(c, .5);
      const double d = apart(a, b, 0, 14400), s = apart(a, b, 0, 960);
      if (show) std::printf("      %s string %d: %.1f dB, first 20 ms %.1f\n", g, string, d, s);
      worst = std::max(worst, d); start = std::max(start, s);
    }
  below("plucked at once against the slow finger, 0.3 s", worst, "dB", -30);
  below("the same, first 20 ms", start, "dB", -25);
}

void precision() {
  double worst = -999;
  for (const Scene& c : kScenes) {
    const Sound a = atOnce<double>(c, 1), b = atOnce<float>(c, 1);
    const double d = apart(a, b, 0, a.size());
    if (show) std::printf("      %s: %.1f dB\n", c.name, d);
    worst = std::max(worst, d);
  }
  below("single precision against double", worst, "dB", -60);
}

void radiation() {
  Radiation r;
  double worst = 0;
  for (double rate : {44100., 48000., 96000.}) {
    r.prepare(rate);
    for (const auto& g : kGuitars) {
      r.setSpec(g);
      for (double hz = 60; hz < 16000; hz *= 1.01) worst = std::max(worst, std::abs(r.responseDb(hz) - Radiation::curveDb(g, hz)));
    }
  }
  below("radiation filter against its curve, 60 Hz to 16 kHz, three sample rates", worst, "dB", 0.8);
}

// As line() in tools/tables.py
std::complex<double> line(const Sound& y, double hz, double t) {
  const int n = 14400, a = static_cast<int>(std::lround(t * kRate));
  std::complex<double> sum = 0;
  double total = 0;
  const std::complex<double> turn = std::polar(1.0, -2 * kPi * hz / kRate);
  std::complex<double> z = std::polar(1.0, -2 * kPi * hz * a / kRate);
  for (int i = 0; i < n; ++i) {
    const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / n);
    sum += y[static_cast<std::size_t>(a + i)] * w * z;
    total += w;
    z *= turn;
  }
  return 2.0 * sum / total;
}

struct Worst { double value = 0; std::string where; void see(double v, const std::string& w) { if (std::abs(v) > std::abs(value)) { value = v; where = w; } } };
double percentile(std::vector<double> v, double p) {
  std::sort(v.begin(), v.end());
  return v[static_cast<std::size_t>(p * static_cast<double>(v.size() - 1))];
}

// Every reference note, played as the synth plays it: single precision, at once, resting the stretching when it is quiet.
void notes(const std::string& repo) {
  const Table t(repo + "/tests/reference/notes.csv");
  const std::size_t partial = t.column("p1_db"), fall = t.column("fall1_db");
  Worst level, start, peak, pitch;
  std::vector<double> partials, falls;
  for (const auto& r : t.rows) {
    const GuitarSpec& g = spec(r[0].c_str());
    const int strength = r[1] == "soft" ? 0 : r[1] == "medium" ? 1 : 2, string = std::stoi(r[2]), fret = std::stoi(r[3]);
    const Sound y = atOnce<float>({"", r[0].c_str(), true, {{0, string, fret, strength, false}}}, 0.9, true);
    const std::string name = r[0] + " " + r[1] + " string " + r[2] + " fret " + r[3];
    double top = 0;
    for (double v : y) top = std::max(top, std::abs(v));
    peak.see(db(top) - std::stod(r[4]), name);
    level.see(db(rms(y, 0, 24000)) - std::stod(r[5]), name);
    start.see(db(rms(y, 0, 960)) - std::stod(r[6]), name);
    const StringSpec& s = g.strings[string - 1];
    const double f0 = 440 * std::exp2((s.midi + fret - 69) / 12.0), b = s.stiffness * std::exp2(fret / 6.0);
    double levels[16], best = -999;
    for (int n = 1; n <= 16; ++n) {
      const double hz = n * f0 * std::sqrt(1 + b * n * n);
      const bool there = hz < kHighestPartialHz;
      levels[n - 1] = there ? db(std::abs(line(y, hz, 0.05))) : -999;
      best = std::max(best, levels[n - 1]);
    }
    for (int n = 1; n <= 16; ++n) {
      const double want = std::stod(r[partial + static_cast<std::size_t>(n - 1)]), hz = n * f0 * std::sqrt(1 + b * n * n);
      if (want < -45) continue;                                  // a partial the pluck nearly misses is all rounding and leakage
      partials.push_back(std::abs(levels[n - 1] - best - want));
      if (n <= 8) falls.push_back(std::abs(levels[n - 1] - db(std::abs(line(y, hz, 0.55))) - std::stod(r[fall + static_cast<std::size_t>(n - 1)])));
      if (n == 1) {
        const double f = f0 * std::sqrt(1 + b), turn = std::arg(line(y, f, 0.07) / line(y, f, 0.05)) / (2 * kPi * 0.02);
        pitch.see(1200 * std::log2((f + turn) / std::stod(r[7])), name);
      }
    }
  }
  const auto say = [](const char* what, const Worst& w, const char* unit, double limit) { below((std::string(what) + ", worst note (" + w.where + ")").c_str(), std::abs(w.value), unit, limit); };
  say("720 notes: level", level, "dB", 0.5);
  say("           first 20 ms", start, "dB", 0.5);
  say("           peak", peak, "dB", 0.5);
  say("           lowest partial's pitch", pitch, "cents", 1);
  below("           partials 1-16, median", percentile(partials, 0.5), "dB", 0.15);
  below("           partials 1-16, 95 %", percentile(partials, 0.95), "dB", 0.5);
  below("           fall of partials 1-8 in 0.5 s, 95 %", percentile(falls, 0.95), "dB", 0.5);
}

// Left alone, the guitar never gains energy: whatever was plucked, with any number of strings.
void energy() {
  for (const auto& g : kGuitars) {
    auto m = std::make_unique<Guitar<double>>();
    m->prepare(kRate);
    m->setSpec(g);
    m->setStretch(0);
    for (int i = 0; i < 6; ++i) { m->fret(i, i, i, g.strings[i].midi + i); m->pluck(i, stroke(g, 2)); }
    m->fret(6, 5, 1, g.strings[5].midi + 1);
    m->pluck(6, stroke(g, 2));
    double last = m->energy(), first = last, rise = 0;
    for (int i = 0; i < 96000; ++i) { m->step(); const double e = m->energy(); rise = std::max(rise, e - last); last = e; }
    below((std::string("energy, ") + g.name + ": largest rise in a step, of the start").c_str(), rise / first, "", 1e-12);
    check(last < 0.2 * first, "    and it dies away: left after 2 s", last / first, "of the start", 0.2);
  }
}

// A further string joins the bridge and leaves it while others ring.
void joining() {
  const auto& g = kGuitars[1];
  const auto play = [&](int what) {
    auto m = std::make_unique<Guitar<float>>();
    m->prepare(kRate);
    m->setSpec(g);
    for (int i = 2; i < 6; ++i) { m->fret(i, i, 2, g.strings[i].midi + 2); m->pluck(i, stroke(g, 1)); }
    Sound y(48000);
    for (int t = 0; t < 48000; ++t) {
      if (what && t == 14400) m->fret(6, 5, 5, g.strings[5].midi + 5);
      if (what == 2 && t == 26400) m->damp(6, kFingerDamping);   // 50 ms
      if (what == 2 && t == 28800) m->remove(6);
      float s = 0;
      m->render(&s, 1);
      y[static_cast<std::size_t>(t)] = static_cast<double>(s);
    }
    return y;
  };
  const Sound plain = play(0), joined = play(1), left = play(2);
  const auto jump = [&](const Sound& a, const Sound& b, std::size_t at) {     // the highs of the difference: a click is broadband
    double top = 0;
    for (std::size_t i = at; i < at + 480; ++i) top = std::max(top, std::abs((a[i] - b[i]) - 2 * (a[i - 1] - b[i - 1]) + (a[i - 2] - b[i - 2])) / 4);
    return db(top) - db(rms(plain, at - 4800, at));
  };
  below("a silent string joins four ringing ones: click", jump(joined, plain, 14400), "dB re the sound", -50);
  below("and leaves them", jump(left, joined, 28800), "dB re the sound", -50);
}

// A guitar nobody touches falls silent and then costs nothing, and wakes up sounding the same.
void sleeping() {
  const auto& g = kGuitars[1];
  auto m = std::make_unique<Guitar<float>>();
  m->prepare(kRate);
  m->setSpec(g);
  const auto play = [&] { Sound y; m->fret(2, 2, 3, g.strings[2].midi + 3); m->pluck(2, stroke(g, 1)); std::vector<float> b(24000); m->render(b.data(), 24000); return Sound(b.begin(), b.end()); };
  const Sound first = play();
  for (int i = 0; i < 6; ++i) m->damp(i, kFingerDamping);
  double seconds = 0.5;
  std::vector<float> b(4800);
  while (!m->asleep() && seconds < 60) { m->render(b.data(), 4800); seconds += 0.1; }
  below("all strings damped: asleep after", seconds, "s", 20);
  for (int i = 0; i < 6; ++i) m->damp(i, 0);
  below("the same note after waking, against the first", apart(first, play(), 0, 24000), "dB", -90);
}

// The hardest playing at every sample rate stays finite.
void everyRate() {
  for (double rate : {44100., 48000., 96000.})
    for (const auto& g : kGuitars) {
      auto m = std::make_unique<Guitar<float>>();
      m->prepare(rate);
      m->setSpec(g);
      for (int i = 0; i < 6; ++i) { m->fret(i, i, 19, g.strings[i].midi + 19); Pluck p = stroke(g, 2); p.pull = 0.005; m->pluck(i, p); }
      bool fine = true;
      double top = 0;
      std::vector<float> y(static_cast<std::size_t>(rate) * 2);
      m->render(y.data(), static_cast<int>(y.size()));
      for (float v : y) { fine = fine && std::isfinite(v); top = std::max(top, std::abs(static_cast<double>(v))); }
      if (!fine || top > 1000) { std::printf("FAIL  hardest playing at %g Hz, %s: peak %g\n", rate, g.name, top); ++failures; }
    }
}
}  // namespace

int main(int argc, char** argv) {
  const std::string repo = argc > 1 ? argv[1] : ".";
  show = argc > 2 && !std::strcmp(argv[2], "--show");
  traces(repo);
  atOnceAgainstSlowly();
  precision();
  radiation();
  notes(repo);
  energy();
  joining();
  sleeping();
  everyRate();
  if (failures) std::printf("%d FAILED\n", failures); else std::printf("OK\n");
  return failures != 0;
}
