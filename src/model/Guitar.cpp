#include "Guitar.h"

#include <algorithm>
#include <cmath>

namespace guitar {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRunaway = 1e6;   // m/s^2 at the bridge
constexpr double kScrapeHz = 9000, kScrapeAlong = 6;   // where a scrape is strongest; its lengthwise part against one partial's
constexpr int kLags = kLengthwiseModes, kPad = 16;

double square(double x) { return x * x; }

// A resonance at hz losing amplitude at sigma (1/s), as the step's a and b: the trapezoidal rule with its pole put
// exactly where the resonance's is. rubbing is an extra, unmatched loss.
struct Resonance {
  double b4, s2, warp;   // (time step x W)^2 / 4, the time step x loss, and how much more of it the highs need for the same decay
  Resonance(double hz, double sigma, double h) {
    const double r = std::exp(-sigma * h), angle = 2 * kPi * hz * h, half = std::sin(angle / 2), den = 1 + 2 * r * std::cos(angle) + r * r;
    b4 = ((1 - r) * (1 - r) + 4 * r * half * half) / den;
    s2 = 2 * (1 - r * r) / den;
    warp = 4 / den;
  }
  double a(double rubbing = 0) const { return 1 / (1 + s2 + rubbing + b4); }
};

}  // namespace

template <class R>
struct alignas(16) Guitar<R>::Slot {
  int modes = 0, slopes = 0;     // modes in use; those the stretching uses
  int string = 0, fret = 0;
  bool stretching = false;
  double pitchHz = 0, length = 1, mass = 0, tension = 0, stiffness = 0;   // mass and tension / length of the sounding part
  double rubbing = 0, free = 0;  // free: the mass that belongs to no mode (mass / 3 less the modes' share)
  double force[2] = {};          // what the modes push the bridge with
  double slope = 0, core = 0;
  alignas(16) R q[2][kMaxModes] = {}, v[2][kMaxModes] = {}, h[2][kMaxModes] = {};
  alignas(16) R a[kMaxModes] = {}, b[kMaxModes] = {}, g[kMaxModes] = {}, e[kMaxModes] = {};   // e: from q to the slope's Fourier series
  double loss[kMaxModes] = {}, share[kMaxModes] = {}, own[kMaxModes] = {};   // 1 + s2 + b4; C^2 / m; s2
  double warp[kMaxModes] = {}, flesh[kMaxModes] = {};   // Resonance::warp; what palm and finger take, 1/s
  double palm = 0, touch = 0, touchAt = 0;
  double speed = 0, faster = 0, scrape = 0, wound = 0, hiss = 0;   // of a finger along it: m/s, its change per step, N per m/s, turns of the winding
  int told = 0;                                         // steps until it stops by itself
  double ring[3][2] = {};                               // the string's lengthwise resonances under it
  alignas(16) R along[2][kMaxModes + kPad] = {};
  alignas(16) R u[12] = {}, uv[12] = {}, ua[12] = {}, ub[12] = {};    // the wave along the string, modes 1 to 10 in [0..9]

  double c(int n) const { return mass * ((n & 1) ? 1 : -1) / (n * kPi); }   // the mass mode n (from 1) shares with the bridge
};

template <class R> Guitar<R>::Guitar() : slots_(new Slot[kMaxStrings]) {}
template <class R> Guitar<R>::~Guitar() = default;

template <class R>
void Guitar<R>::prepare(double sampleRate) {
  rate_ = sampleRate;
  h_ = 1 / sampleRate;
  radiation_.prepare(sampleRate);
  setSpec(*spec_);
}

template <class R>
void Guitar<R>::setSpec(const GuitarSpec& spec) {
  spec_ = &spec;
  stretch_ = spec.stretch;
  radiation_.setSpec(spec);
  for (int i = 0; i < kStrings; ++i) {                        // the core from its stiffness, and the winding from the weight that leaves, bronze
    const StringSpec& s = spec.strings[i];                    // (the steel set comes out as .011 .016 .026 .035 .045 .056 in)
    const bool steel = s.coreStiffness > 6000 || spec.strings[0].coreStiffness > 6000;
    const double area = s.coreStiffness / (steel ? 200e9 : 8e9), left = s.massPerLength - area * (steel ? 7850 : 1140), core = 2 * std::sqrt(area / kPi);
    winding_[i] = left < 0.5 * s.massPerLength ? 0 : (std::sqrt(core * core + 16 * left / (kPi * kPi * 8800)) - core) / 2;
  }
  bodyModes_ = 0;
  for (int i = 0; i < spec.bodyModeCount; ++i) {
    const BodyMode& m = spec.body[i];
    if (m.hz >= 0.45 * rate_) continue;
    const int k = bodyModes_++;
    const double w = 2 * kPi * m.hz;
    const Resonance r(m.hz, kPi * m.hz / m.q, h_);
    bw2_[k] = 4 * r.b4 / (h_ * h_);
    bm_[k] = m.kg * w * w / bw2_[k];   // the step stiffens high resonances: keep each one's give
    ba_[k] = r.a();
    bb_[k] = 2 * r.b4;
    up_[k] = m.up;
    across_[k] = m.across;
    gUp_[k] = ba_[k] * h_ / 2 / bm_[k] * m.up;
    gAcross_[k] = ba_[k] * h_ / 2 / bm_[k] * m.across;
  }
  while (bodyModes_ & 1) { const int k = bodyModes_++; bw2_[k] = bm_[k] = 1; ba_[k] = bb_[k] = up_[k] = across_[k] = gUp_[k] = gAcross_[k] = 0; }
  for (int i = 0; i < kMaxBodyModes; ++i) bq_[i] = bv_[i] = bh_[i] = 0;
  sumUp_ = sumAcross_ = pull_ = 0;
  for (int p = 0; p < 2; ++p) w_[p] = v_[p] = push_[p] = 0;
  count_ = scraping_ = 0;
  for (int i = 0; i < kMaxStrings; ++i) slots_[i].scrape = slots_[i].speed = slots_[i].palm = 0;
  asleep_ = false;
  for (int i = kStrings; i < kMaxStrings; ++i) slots_[i].modes = 0;
  places_ = kStrings;
  for (int i = 0; i < kStrings; ++i) fret(i, i, 0, spec.strings[i].midi);
}

template <class R>
int Guitar<R>::slopesOf(const Slot& s) { return std::min(s.modes, static_cast<int>(kSlopeTopHz / s.pitchHz)); }

template <class R>
void Guitar<R>::tune(Slot& s, int fret, double pitch) {
  const StringSpec& spec = spec_->strings[s.string];
  s.fret = fret;
  s.pitchHz = 440 * std::exp2((pitch - 69) / 12);
  s.length = spec_->length / std::exp2(fret / 12.0);
  s.mass = spec.massPerLength * s.length;
  s.tension = spec.massPerLength * 4 * s.length * s.pitchHz * s.pitchHz;
  s.stiffness = spec.stiffness * std::exp2(fret / 6.0);
  const double top = std::min(kHighestPartialHz, 0.45 * rate_);
  int n = 0;
  while (n < kMaxModes) {
    const double k = n + 1, bend = s.stiffness * k * k, hz = k * s.pitchHz * std::sqrt(1 + bend), w = 2 * kPi * hz;
    if (hz >= top) break;
    const double eta = (spec.lossFriction + spec.lossAir / w + bend * spec.lossBending) / (1 + bend);
    const Resonance r(hz, w * eta / 2, h_);
    const double c = s.c(n + 1), m = s.mass / 2;
    s.b[n] = static_cast<R>(2 * r.b4);
    s.loss[n] = 1 + r.s2 + r.b4;
    s.own[n] = r.s2;
    s.warp[n] = r.warp;
    s.share[n] = c * c / m;
    s.e[n] = static_cast<R>(h_ * h_ / 2 / c * k * kPi / s.length);
    ++n;
  }
  s.modes = n;
  for (; n & 3; ++n) { s.b[n] = s.e[n] = 0; s.loss[n] = 1; s.own[n] = s.share[n] = 0; s.flesh[n] = 0; }
  s.touch = 0;
  rests(s);
  s.slopes = slopesOf(s);
  const double wave = std::sqrt(spec.coreStiffness / spec.massPerLength) / (2 * s.length);
  for (int k = 0; k < kLags; ++k) {
    const double hz = std::min(wave * (k + 1), 0.45 * rate_);
    const Resonance r(hz, kPi * hz / kLengthwiseQ, h_);
    s.ua[k] = static_cast<R>(r.a());
    s.ub[k] = static_cast<R>(2 * r.b4);
  }
}

template <class R>
void Guitar<R>::fret(int place, int string, int fret, double pitch) {
  Slot& s = slots_[place];
  s.string = string;
  s.core = spec_->strings[string].coreStiffness;
  s.rubbing = 0;
  tune(s, fret, pitch);
  for (int p = 0; p < 2; ++p) {
    for (int i = 0; i < kMaxModes; ++i) s.q[p][i] = s.v[p][i] = s.h[p][i] = 0;
    for (int i = 0; i < kMaxModes + kPad; ++i) s.along[p][i] = 0;
    s.force[p] = 0;
  }
  for (int k = 0; k < kLags; ++k) s.u[k] = s.uv[k] = 0;
  pull_ -= s.slope;
  s.slope = 0;
  s.stretching = false;
  if (place >= places_) places_ = place + 1;
  losses(s);
}

// The string keeps its length, so its modes keep their shapes, and their motion with them.
template <class R>
void Guitar<R>::bend(int place, double pitch) {
  Slot& s = slots_[place];
  const double hz = 440 * std::exp2((pitch - 69) / 12);
  if (s.modes == 0 || hz == s.pitchHz) return;
  const StringSpec& spec = spec_->strings[s.string];
  const double stiffness = spec.stiffness * std::exp2(s.fret / 6.0), top = 0.48 * rate_, tighter = hz / s.pitchHz;
  s.stiffness *= 1 / (tighter * tighter);                     // against the tension
  if (s.stiffness > 4 * stiffness) s.stiffness = 4 * stiffness;
  s.pitchHz = hz;
  s.tension = spec.massPerLength * 4 * s.length * hz * hz;
  for (int n = 0; n < s.modes; ++n) {
    const double k = n + 1, bend = s.stiffness * k * k, w = 2 * kPi * std::min(top, k * hz * std::sqrt(1 + bend));
    const double eta = (spec.lossFriction + spec.lossAir / w + bend * spec.lossBending) / (1 + bend);
    const Resonance r(w / (2 * kPi), w * eta / 2, h_);
    s.b[n] = static_cast<R>(2 * r.b4);
    s.loss[n] = 1 + r.s2 + r.b4;
    s.own[n] = r.s2;
    s.warp[n] = r.warp;
  }
  if (!asleep_) losses(s); else unsettled_ = true;
}

// The new length's modes, from the old one's. Seen from the bridge, x = 0, the string is y(x) = w (1 - x / L) plus the sum of
// Q_k sin(k pi x / L), and the same for its speed.
//
// Shorter, L': the finger takes the string at L' to its resting line, within `hold`. First the line from the bridge to y(L') is
// taken off. What is left,
// Q_k (sin(k' pi s) - s sin(k' pi)) with s = x / L' and k' = k L' / L, is a sum of the new modes with
//     Q'_n = 2 (-1)^n sin(k' pi) / pi  k'^2 / (n (k'^2 - n^2)) Q_k.
// Then that line goes back on, as the sum that is the same everywhere but at the finger: 2 y(L') (-1)^(n+1) / (n pi). So the
// bridge feels nothing until the finger's wave gets there. How gentle the finger is takes the highs off this part only.
// Longer: the string beyond the old fret was at rest. With r = L / L' and n' = n r,
//     Q'_n = 2 r (-1)^k sin(n' pi) / pi  k / (n'^2 - k^2) Q_k,
// and the line from the bridge had a corner where the finger was: -2 w sin(n pi r) / (r n^2 pi^2). The string itself has one there
// too, from its slope to none. A finger that comes off within `leave` rounds it: the corner's highs are taken off in the same way.
template <class R>
void Guitar<R>::slur(int place, int fret, double pitch, const Slur& how) {
  Slot& s = slots_[place];
  if (s.modes == 0) return;
  const double before = s.length, mass = s.mass;
  const int had = s.modes;
  double old[4][kMaxModes];                                   // displacement up and across, speed up and across
  for (int k = 0; k < had; ++k) {
    const double unit = (k + 1) * kPi * h_ / (2 * mass);
    for (int p = 0; p < 2; ++p) { old[p][k] = static_cast<double>(s.q[p][k]) * unit * h_; old[2 + p][k] = static_cast<double>(s.v[p][k]) * unit; }
  }
  if (asleep_) for (auto& row : old) for (double& x : row) x = 0;
  asleep_ = false;
  tune(s, fret, pitch);
  const double bridge[4] = {w_[0], w_[1], v_[0], v_[1]};
  const bool same = std::abs(s.length - before) < 1e-9, shorter = s.length < before;
  const double r = shorter ? s.length / before : before / s.length;
  double end[4] = {};                                         // y(L'), and its speed
  double wave[kMaxModes], ratio[kMaxModes];                  // of the old modes if shorter, of the new ones if longer
  for (int i = 0; i < kMaxModes; ++i) { const double x = (i + 1) * r; wave[i] = std::sin(x * kPi); ratio[i] = x * x; }
  double steep[4] = {};                                       // the string's slope where the finger was, times the old length
  if (!shorter && !same) for (int i = 0; i < 4; ++i) { steep[i] = -bridge[i]; for (int k = 0; k < had; ++k) steep[i] += ((k & 1) ? 1 : -1) * (k + 1) * kPi * old[i][k]; }
  if (shorter) for (int i = 0; i < 4; ++i) { end[i] = bridge[i] * (1 - r); for (int k = 0; k < had; ++k) end[i] += wave[k] * old[i][k]; }
  for (int n = 0; n < kMaxModes; ++n) {
    double now[4] = {};
    if (n < s.modes) {
      const double N = n + 1, sign = (n & 1) ? 1 : -1;        // (-1)^N
      if (same) { if (n < had) for (int i = 0; i < 4; ++i) now[i] = old[i][n]; }
      else if (shorter) {
        for (int k = 0; k < had; ++k) {
          const double gap = ratio[k] - N * N;
          const double c = std::abs(gap) < 1e-7 ? 1 : 2 * sign * wave[k] / kPi * ratio[k] / (N * gap);
          for (int i = 0; i < 4; ++i) now[i] += c * old[i][k];
        }
        const double w = 2 * kPi * N * s.pitchHz * std::sqrt(1 + s.stiffness * N * N) * how.hold, line = -2 * sign / (N * kPi) * std::exp(-w * w / 2);
        for (int i = 0; i < 4; ++i) now[i] += line * end[i];
      } else {
        for (int k = 0; k < had; ++k) {
          const double K = k + 1, gap = ratio[n] - K * K;
          const double c = std::abs(gap) < 1e-7 ? r : 2 * r * ((k & 1) ? 1 : -1) * wave[n] / kPi * K / gap;
          for (int i = 0; i < 4; ++i) now[i] += c * old[i][k];
        }
        const double corner = 2 * wave[n] / (r * N * N * kPi * kPi), w = 2 * kPi * N * s.pitchHz * std::sqrt(1 + s.stiffness * N * N) * how.leave;
        for (int i = 0; i < 4; ++i) now[i] -= corner * (bridge[i] + steep[i] * (1 - std::exp(-w * w / 2)));
      }
    }
    const double unit = (n + 1) * kPi * h_ / (2 * s.mass);
    for (int p = 0; p < 2; ++p) {
      s.q[p][n] = static_cast<R>(now[p] / (unit * h_));
      s.v[p][n] = static_cast<R>(now[2 + p] / unit);
      if (n >= s.modes) s.h[p][n] = 0;
    }
  }
  if (how.height > 0) {                                       // the line it is tapped down from, as the same sum
    double touch = 0;
    const double level = how.gain * balance(s, touch), range = std::log(kTouchHighHz / kTouchLowHz);
    for (int n = 0; n < s.modes; ++n) {
      const double N = n + 1, hz = N * s.pitchHz * std::sqrt(1 + s.stiffness * N * N), w = 2 * kPi * hz * how.time;
      const double high = std::clamp(std::log(hz / kTouchLowHz) / range, 0.0, 1.0);
      const double y = how.height * level * 2 * ((n & 1) ? -1 : 1) / (N * kPi) * std::exp(-w * w / 2 + touch * high * std::log(10.0) / 20);
      s.q[0][n] += static_cast<R>(y * 2 * s.mass / (N * kPi * h_ * h_));
    }
    lean(s.tension * how.height * level, 0);                  // the bridge bore it while it was up there
  }
  losses(s);
  if (how.pull) {
    Pluck p = *how.pull;
    p.place = before;
    p.gain *= how.gain;
    pluck(s, p, true);
  } else {
    restretch(s);
  }
}

template <class R>
double Guitar<R>::shapeAt(int place, double x, bool across, bool speed) const {
  const Slot& s = slots_[place];
  double y = (speed ? v_ : w_)[across] * (1 - x / s.length);
  for (int k = 0; k < s.modes; ++k) {
    const double unit = (k + 1) * kPi * h_ / (2 * s.mass);
    y += std::sin((k + 1) * kPi * x / s.length) * unit * (speed ? static_cast<double>(s.v[across][k]) : static_cast<double>(s.q[across][k]) * h_);
  }
  return y;
}

template <class R>
bool Guitar<R>::has(int place) const { return slots_[place].modes > 0; }

template <class R>
void Guitar<R>::remove(int place) {
  Slot& s = slots_[place];
  pull_ -= s.slope;
  s.slope = 0;
  s.modes = 0;
  if (s.scrape > 0) { s.scrape = s.speed = 0; --scraping_; }
  s.stretching = false;
  while (places_ > kStrings && slots_[places_ - 1].modes == 0) --places_;
  unsettled_ = true;
}

template <class R>
void Guitar<R>::losses(Slot& s) {
  s.free = s.mass / 3;
  for (int n = 0; n < ((s.modes + 3) & ~3); ++n) {
    const double a = 1 / (s.loss[n] + s.own[n] * (wear_ - 1) + (s.rubbing + s.flesh[n]) * h_), g = a * s.share[n];
    s.a[n] = static_cast<R>(a);
    s.g[n] = static_cast<R>(g);
    s.free -= g;
  }
  predict(s);
  unsettled_ = true;
}

template <class R>
void Guitar<R>::rests(Slot& s) {
  // Twice the mean of sin^2 over the stretch, times the share of the string it covers: 1 for a high mode under flesh that covers all.
  const auto under = [&](int n, double from, double to) {
    const double k = (n + 1) * kPi / s.length, wide = to - from;
    return std::max(0.0, 1 - (std::sin(2 * k * to) - std::sin(2 * k * from)) / (2 * k * wide)) * wide / s.length;
  };
  const double heavy = std::pow(spec_->strings[s.string].massPerLength / 0.002, -kPalmMass);
  for (int n = 0; n < s.modes; ++n) {
    double f = 0;
    if (s.palm > 0) f += s.palm * heavy * under(n, kPalmFrom, kPalmTo);
    if (s.touch > 0) f += s.touch * under(n, s.touchAt - kTouchWide / 2, s.touchAt + kTouchWide / 2) * s.length / kTouchWide;
    s.flesh[n] = f * s.warp[n];
  }
}

template <class R>
void Guitar<R>::palm(int place, double strength) {
  Slot& s = slots_[place];
  if (s.palm == strength) return;
  s.palm = strength;
  if (s.modes == 0) return;
  rests(s);
  losses(s);
}

template <class R>
void Guitar<R>::touch(int place, double x, double strength) {
  Slot& s = slots_[place];
  if (x < 0) x = s.touchAt;
  if (s.modes == 0 || (s.touch == strength && (strength == 0 || s.touchAt == x))) return;
  s.touch = strength;
  s.touchAt = x;
  rests(s);
  losses(s);
}

template <class R>
void Guitar<R>::scrape(int place, double speed, double seconds, double level) {
  Slot& s = slots_[place];
  if (s.scrape == 0 && speed == 0) return;
  if (s.scrape == 0) { ++scraping_; s.speed = 0; for (auto& x : s.ring) x[0] = x[1] = 0; }
  if (level > 0) s.scrape = level;
  s.told = std::max(1, static_cast<int>(std::lround(seconds * rate_)));
  s.faster = (speed - s.speed) / s.told;
  asleep_ = false;
}

template <class R>
void Guitar<R>::sustain(double times) {
  const double wear = 1 / std::clamp(times, 0.05, 20.0);
  if (wear == wear_) return;
  wear_ = wear;
  if (!slots_) return;
  for (int i = 0; i < places_; ++i) if (slots_[i].modes) losses(slots_[i]);
}

template <class R>
void Guitar<R>::damp(int place, double perSecond) {
  Slot& s = slots_[place];
  if (s.modes == 0 || s.rubbing == perSecond) return;
  s.rubbing = perSecond;
  losses(s);
}

template <class R>
void Guitar<R>::predict(Slot& s) {
  using F = Four<R>;
  for (int p = 0; p < 2; ++p) {
    F sum = F::all(0);
    for (int n = 0; n < s.modes; n += 4) {
      const F v = F::load(s.v[p] + n), h = F::load(s.a + n) * (v - F::load(s.b + n) * F::load(s.q[p] + n));
      h.store(s.h[p] + n);
      sum = sum + (h - v);
    }
    s.force[p] = static_cast<double>(sum.sum());
  }
}

template <class R>
void Guitar<R>::predictBody() {
  sumUp_ = sumAcross_ = 0;
  for (int k = 0; k < bodyModes_; ++k) {
    bh_[k] = ba_[k] * (bv_[k] - bb_[k] * bq_[k]);
    sumUp_ += up_[k] * bh_[k];
    sumAcross_ += across_[k] * bh_[k];
  }
}

// What every string and the body weigh on the bridge together, and the inverse the step needs.
template <class R>
void Guitar<R>::settleBridge() {
  tension_ = inertia_ = 0;
  for (int i = 0; i < places_; ++i)
    if (slots_[i].modes) { tension_ += slots_[i].tension; inertia_ += 2 * slots_[i].free / h_; }
  load_ = tension_ * h_ / 2 + inertia_;
  double a = 1, b = 0, c = 0, d = 1;
  for (int k = 0; k < bodyModes_; ++k) {
    a += load_ * up_[k] * gUp_[k];
    b += load_ * up_[k] * gAcross_[k];
    c += load_ * across_[k] * gUp_[k];
    d += load_ * across_[k] * gAcross_[k];
  }
  const double det = a * d - b * c;
  inv_[0][0] = d / det; inv_[0][1] = -b / det; inv_[1][0] = -c / det; inv_[1][1] = a / det;
  unsettled_ = false;
}

// The string's own level, and its shelf added to `touchDb`.
template <class R>
double Guitar<R>::balance(const Slot& s, double& touchDb) const {
  const StringSpec& spec = spec_->strings[s.string];
  touchDb += spec.shelfDb + (s.fret ? 0 : spec_->openShelfDb);
  return std::pow(10.0, (spec.levelDb + (s.fret ? 0 : spec_->openLevelDb)) / 20);
}

// Starts the stretching afresh from the string's shape now: its slope's series, and the wave along it standing still.
template <class R>
void Guitar<R>::restretch(Slot& s) {
  pull_ -= s.slope;
  s.slope = 0;
  if (!(stretch_ > 0)) return;
  s.stretching = true;
  s.slopes = slopesOf(s);
  for (int p = 0; p < 2; ++p) for (int i = 0; i < kMaxModes + kPad; ++i) s.along[p][i] = 0;
  for (int k = 0; k < kLags; ++k) s.u[k] = s.uv[k] = 0;
  const double square = lengthwise(s, true);          // finds the slope's series; the wave itself stands still while pulled
  for (int k = 0; k < kLags; ++k) { s.u[k] = -s.along[0][kMaxModes + k]; s.uv[k] = 0; }
  s.slope = s.core * square / 4;
  pull_ += s.slope;
}

// The string's shape when pulled aside, as its modes' share of the pull, and the pull in newtons.
template <class R>
void Guitar<R>::shape(const Slot& s, const Pluck& p, double* g, double& force) const {
  const double beta = std::clamp(p.place / s.length, 0.01, 0.99), wide = kPi / s.length * p.halfWidth;
  double touch = p.touchDb;
  const double level = p.balance ? balance(s, touch) : 1;
  const double range = std::log(kTouchHighHz / kTouchLowHz);
  for (int n = 0; n < s.modes; ++n) {
    const double k = n + 1, hz = k * s.pitchHz * std::sqrt(1 + s.stiffness * k * k), high = std::clamp(std::log(hz / kTouchLowHz) / range, 0.0, 1.0);
    g[n] = std::sin(k * kPi * (1 - beta)) * std::exp(-(k * wide) * (k * wide) + touch * high * std::log(10.0) / 20 - square(2 * kPi * hz * p.time) / 2);
  }
  force = std::max(p.gain, 0.0) * p.pull * s.tension / (beta * (1 - beta)) * level;
}

// Pulling a string aside slowly and letting go leaves everything where it stood while pulled: so add that standing shape
// to the bridge and the body, put the string in it, and let go at once. Nothing is late, and nothing is approximated
// but the finger's own small thump before the release.
template <class R>
void Guitar<R>::pluck(int place, const Pluck& p) {
  Slot& s = slots_[place];
  if (s.modes) pluck(s, p, false);
}

// With `add`, on top of the motion it has.
template <class R>
void Guitar<R>::pluck(Slot& s, const Pluck& p, bool add) {
  double g[kMaxModes], force;
  if (!add) s.core = spec_->strings[s.string].coreStiffness / std::max(p.gain, 1e-3);   // the stretching goes with the square of the swing: keep its share
  shape(s, p, g, force);
  const double angle = p.angle * kPi / 180, part[2] = {force * std::sin(angle), force * std::cos(angle)};
  double spared = 0;                                         // of the pull, what the bridge doesn't bear as a touching finger does
  if (s.touch > 0)
    for (int n = 0; n < s.modes; ++n) {
      const double N = (n + 1) * kPi, k = N / s.length, moves = (1 - std::cos(2 * k * s.touchAt) * std::sin(k * kTouchWide) / (k * kTouchWide)) / 2;
      const double off = kTouchHolds * moves * g[n], aside = off * h_ * h_ / (s.mass * static_cast<double>(s.b[n]));   // m per newton
      g[n] -= off;
      spared += s.tension * N * aside * ((n & 1) ? -1 : 1);  // tension is over the length: this is the slope at the bridge times it
    }
  for (int i = 0; i < 2; ++i)
    for (int n = 0; n < s.modes; ++n) {
      const R pulled = static_cast<R>(s.c(n + 1) * 2 / (h_ * h_) * g[n] * part[i] / (s.mass / 2 * (2 * static_cast<double>(s.b[n]) / (h_ * h_))));
      s.q[i][n] = add ? s.q[i][n] + pulled : pulled;
      if (!add) s.v[i][n] = 0;
    }
  asleep_ = false;
  if (!add) s.rubbing = 0;
  losses(s);
  restretch(s);
  if (!add && p.scrape > 0 && winding_[s.string] > 0) drag(s, p.scrape * std::max(p.gain, 0.0));
  double f[2] = {add ? 0 : stretch_ * s.slope, 0};
  const double x = 1 - std::clamp(p.place / s.length, 0.01, 0.99);
  f[0] += part[0] * (x - spared);
  f[1] += part[1] * (x - spared);
  lean(f[0], f[1]);
}

// A pick that lets go of a wound string drags over the windings: a short burst of noise along and across it, which leaves every high
// partial ringing a little, each at its own chance moment, and the string's lengthwise tones too. `force` is about what each partial near
// kScrapeHz then brings to the bridge.
template <class R>
void Guitar<R>::drag(Slot& s, double force) {
  const auto next = [&] { seed_ = seed_ * 1664525u + 1013904223u; return static_cast<double>(seed_ >> 8) / 16777216.0; };
  for (int p = 0; p < 2; ++p)
    for (int n = 0; n < s.modes; ++n) {
      const double w = std::sqrt(2 * static_cast<double>(s.b[n])) / h_, f = w / (2 * kPi * kScrapeHz), up = f * f / (1 + f * f * f * f);
      const double size = force * 2 * up * std::sqrt(-std::log(std::max(next(), 1e-6))), turn = 2 * kPi * next(), v = 2 * size / (w * h_);
      s.v[p][n] += static_cast<R>(v * std::cos(turn));
      s.q[p][n] += static_cast<R>(v / (w * h_) * std::sin(turn));
    }
  predict(s);
  if (!(stretch_ > 0)) return;
  for (int k = 0; k < 3; ++k) s.uv[k] += static_cast<R>(kScrapeAlong * force * std::sqrt(-std::log(std::max(next(), 1e-6))) / (k + 1) / (s.core * stretch_) * std::sqrt(2 * static_cast<double>(s.ub[k])) * (next() < 0.5 ? -1 : 1));
}

template <class R>
void Guitar<R>::lean(double up, double across) {
  const double f[2] = {up, across};
  double tension = 0, s00 = 0, s01 = 0, s11 = 0;
  for (int i = 0; i < places_; ++i) if (slots_[i].modes) tension += slots_[i].tension;
  for (int k = 0; k < bodyModes_; ++k) {
    const double give = 1 / (bm_[k] * bw2_[k]);
    s00 += give * up_[k] * up_[k]; s01 += give * up_[k] * across_[k]; s11 += give * across_[k] * across_[k];
  }
  const double a = 1 + s00 * tension, b = s01 * tension, d = 1 + s11 * tension, det = a * d - b * b;
  const double r0 = s00 * f[0] + s01 * f[1], r1 = s01 * f[0] + s11 * f[1], w0 = (r0 * d - r1 * b) / det, w1 = (r1 * a - r0 * b) / det;
  w_[0] += w0;
  w_[1] += w1;
  for (int k = 0; k < bodyModes_; ++k) bq_[k] += (up_[k] * (f[0] - tension * w0) + across_[k] * (f[1] - tension * w1)) / (bm_[k] * bw2_[k] * h_);
  predictBody();
}

template <class R>
void Guitar<R>::push(int place, const Pluck& p, double amount) {
  Slot& s = slots_[place];
  double g[kMaxModes], force;
  shape(s, p, g, force);
  force *= amount;
  asleep_ = false;
  if (stretch_ > 0) s.stretching = true;
  const double angle = p.angle * kPi / 180, part[2] = {force * std::sin(angle), force * std::cos(angle)};
  for (int i = 0; i < 2; ++i) {
    for (int n = 0; n < s.modes; ++n) {
      const double add = static_cast<double>(s.a[n]) * s.c(n + 1) * g[n] * part[i] / (s.mass / 2);
      s.h[i][n] += static_cast<R>(add);
      s.force[i] += add;
    }
    push_[i] += part[i] * (1 - p.place / s.length);
  }
}

// The string's stretching: half its slope squared, as a cosine series along the string, drives the wave along it.
// Returns the pull on the bridge above the resting tension. With `standing`, leaves the series' terms after along[0]
// and returns the sum of the squares instead.
template <class R>
double Guitar<R>::lengthwise(Slot& s, bool standing) {
  using F = Four<R>;
  const int count = s.slopes;
  F r1 = F::all(0), r2 = r1, r3 = r1, r4 = r1, r5 = r1, r6 = r1, r7 = r1, r8 = r1, r9 = r1, r10 = r1, square = r1;
  R term[12] = {};
  for (int p = 0; p < 2; ++p) {
    R* x = s.along[p];
    for (int n = 0; n < count; n += 4) (F::load(s.q[p] + n) * F::load(s.e + n)).store(x + n);
    for (int n = count; n < ((count + 3) & ~3); ++n) x[n] = 0;
    for (int n = 0; n < count; n += 4) {
      const F y = F::load(x + n);
      square = square + y * y;
      r1 = r1 + y * F::load(x + n + 1);
      r2 = r2 + y * F::load(x + n + 2);
      r3 = r3 + y * F::load(x + n + 3);
      r4 = r4 + y * F::load(x + n + 4);
      r5 = r5 + y * F::load(x + n + 5);
      r6 = r6 + y * F::load(x + n + 6);
      r7 = r7 + y * F::load(x + n + 7);
      r8 = r8 + y * F::load(x + n + 8);
      r9 = r9 + y * F::load(x + n + 9);
      r10 = r10 + y * F::load(x + n + 10);
    }
    for (int k = 2; k <= kLags; ++k) {                       // the sums n + m = k
      R t = 0;
      for (int i = 0; i < (k - 1) / 2; ++i) t += x[i] * x[k - 2 - i];
      t += t;
      if (!(k & 1)) t += x[k / 2 - 1] * x[k / 2 - 1];
      term[k - 1] += t;
    }
  }
  const F lag[kLags] = {r1, r2, r3, r4, r5, r6, r7, r8, r9, r10};
  for (int k = 0; k < kLags; ++k) term[k] = static_cast<R>(0.25) * (2 * lag[k].sum() + term[k]);
  double pull = 0.25 * static_cast<double>(square.sum());
  R even = 0, odd = 0;
  R* keep = s.along[0] + kMaxModes;
  for (int k = 0; k < kLags; ++k) {
    const R v = s.ua[k] * (s.uv[k] - s.ub[k] * (s.u[k] + term[k]));
    s.u[k] += v;
    s.uv[k] = 2 * v - s.uv[k];
    ((k & 1) ? even : odd) += term[k] + s.u[k];
    keep[k] = term[k];
  }
  if (standing) return 4 * pull;
  return s.core * (pull + static_cast<double>(even) - static_cast<double>(odd));
}

// Now and then: leaves out of the stretching the highest modes that no longer matter to it, and all of it once the
// string is quiet. Both come back at the next pluck.
template <class R>
void Guitar<R>::rest(Slot& s) {
  double size[kMaxModes + 3], all = 0;
  for (int n = 0; n < s.slopes; ++n) {
    const double e = static_cast<double>(s.e[n]), w = 2 * static_cast<double>(s.b[n]);
    double a = 0;
    for (int p = 0; p < 2; ++p) { const double q = static_cast<double>(s.q[p][n]), v = static_cast<double>(s.v[p][n]); a += q * q + v * v / w; }
    all += size[n] = e * e * a;
  }
  if (all < restBelow_) { s.stretching = false; s.slope = 0; return; }
  double left = 0;
  int n = s.slopes;
  while (n > 0 && left + size[n - 1] < trim_ * all) left += size[--n];
  n = (n + 3) & ~3;
  for (; s.slopes > n; --s.slopes) s.along[0][s.slopes - 1] = s.along[1][s.slopes - 1] = 0;
}

// A mode that has died away is set to exactly nothing: left alone it would shrink to numbers so small that processors
// take many times as long over them, and the browser can't turn that off. Once everything has, the guitar sleeps.
template <class R>
void Guitar<R>::clear(double bridge) {
  constexpr R kNothing = static_cast<R>(1e-15);   // N; a loud note's strongest modes are about 10
  bool silent = bridge < 1e-9;
  for (int i = 0; i < places_; ++i) {
    Slot& s = slots_[i];
    for (int p = 0; p < 2; ++p)
      for (int n = 0; n < s.modes; ++n) {
        if (std::abs(s.q[p][n]) < kNothing && std::abs(s.v[p][n]) < kNothing) s.q[p][n] = s.v[p][n] = s.h[p][n] = 0;
        else if (std::abs(s.v[p][n]) > static_cast<R>(1e-11)) silent = false;
      }
    for (int k = 0; k < kLags; ++k)
      if (std::abs(s.u[k]) < static_cast<R>(1e-20) && std::abs(s.uv[k]) < static_cast<R>(1e-20)) s.u[k] = s.uv[k] = 0;
  }
  if (silent && !scraping_) silence();
}

// Everything still, at once.
template <class R>
void Guitar<R>::silence() {
  asleep_ = true;
  scraping_ = 0;
  for (int i = 0; i < places_; ++i) {
    Slot& s = slots_[i];
    s.scrape = s.speed = 0;
    for (int p = 0; p < 2; ++p) {
      for (int n = 0; n < s.modes; ++n) s.q[p][n] = s.v[p][n] = s.h[p][n] = 0;
      s.force[p] = 0;
    }
    for (int k = 0; k < kLags; ++k) s.u[k] = s.uv[k] = 0;
    s.slope = 0;
    s.stretching = false;
  }
  for (int k = 0; k < bodyModes_; ++k) bq_[k] = bv_[k] = bh_[k] = 0;
  sumUp_ = sumAcross_ = pull_ = 0;
  w_[0] = w_[1] = v_[0] = v_[1] = 0;
}

// A finger along the winding: harmonics of the windings crossed in a second, uneven as skin is, as strong as it is fast, and the
// string's own lengthwise resonances under it, which stay where they are (Pakarinen, Penttinen & Bank 2007).
template <class R>
double Guitar<R>::squeak(Slot& s) {
  const StringSpec& spec = spec_->strings[s.string];
  if (s.told-- == 0) s.faster = -std::max(s.speed, 1e-6) / (0.003 * rate_);
  s.speed += s.faster;
  const double winding = winding_[s.string];
  if ((s.faster <= 0 && s.speed <= 0) || winding <= 0) { s.scrape = s.speed = s.faster = 0; --scraping_; return 0; }
  seed_ = seed_ * 1664525u + 1013904223u;
  const double noise = static_cast<double>(seed_ >> 8) / 8388608.0 - 1, hz = s.speed / winding;
  s.hiss += (noise - s.hiss) * 0.02;                          // the skin's grip wanders
  s.wound += hz * h_ * (1 + 1.5 * s.hiss);
  s.wound -= std::floor(s.wound);
  double x = 0;
  for (int k = 1; k <= 4; ++k) if (k * hz < 0.4 * rate_) x += std::sin(2 * kPi * k * s.wound) / k;
  x = s.speed * (x * (1 + 3 * s.hiss) + 0.12 * noise);
  double y = 0.5 * x;
  const double wave = std::sqrt(spec.coreStiffness / spec.massPerLength) / (2 * s.length);
  for (int k = 0; k < 3; ++k) {
    const double f = wave * (k + 1);
    if (f > 0.4 * rate_) break;
    const double w = 2 * std::sin(kPi * f * h_);              // a resonator with Q 40
    s.ring[k][0] += w * (x - s.ring[k][1] - s.ring[k][0] / 40);
    s.ring[k][1] += w * s.ring[k][0];
    y += 0.1 * s.ring[k][0];
  }
  return s.scrape * y;
}

template <class R>
double Guitar<R>::step() {
  using F = Four<R>;
  if (asleep_) return 0;
  if (unsettled_) settleBridge();
  if (scraping_) for (int i = 0; i < places_; ++i) if (slots_[i].scrape > 0) push_[0] += squeak(slots_[i]);
  double f0 = stretch_ * pull_ + push_[0] - tension_ * w_[0] + inertia_ * v_[0], f1 = push_[1] - tension_ * w_[1] + inertia_ * v_[1];
  push_[0] = push_[1] = 0;
  for (int i = 0; i < places_; ++i)
    if (slots_[i].modes) { f0 -= slots_[i].force[0]; f1 -= slots_[i].force[1]; }

  // the bridge's velocity half way through the step
  double b0 = sumUp_, b1 = sumAcross_;
  for (int k = 0; k < bodyModes_; ++k) { const double g = gUp_[k] * f0 + gAcross_[k] * f1; b0 += up_[k] * g; b1 += across_[k] * g; }
  const double m0 = inv_[0][0] * b0 + inv_[0][1] * b1, m1 = inv_[1][0] * b0 + inv_[1][1] * b1;
  const double a0 = 2 * (m0 - v_[0]) / h_, a1 = 2 * (m1 - v_[1]) / h_;
  // The stretching feeds the bridge but takes nothing back, so a swing no player could make (some fifteen times a hard pluck) would
  // grow without end. Ordinary playing stays under a tenth of this. Better one gap than silence from then on.
  if (!(std::abs(a0) < kRunaway && std::abs(a1) < kRunaway)) {
    silence();
    radiation_.reset();
    return 0;
  }
  f0 -= load_ * m0;
  f1 -= load_ * m1;
  for (int p = 0; p < 2; ++p) { const double m = p ? m1 : m0; w_[p] += h_ * m; v_[p] = 2 * m - v_[p]; }

  sumUp_ = sumAcross_ = 0;
  for (int k = 0; k < bodyModes_; ++k) {
    const double v = bh_[k] + gUp_[k] * f0 + gAcross_[k] * f1;
    bq_[k] += v;
    bv_[k] = 2 * v - bv_[k];
    bh_[k] = ba_[k] * (bv_[k] - bb_[k] * bq_[k]);
    sumUp_ += up_[k] * bh_[k];
    sumAcross_ += across_[k] * bh_[k];
  }

  for (int i = 0; i < places_; ++i) {
    Slot& s = slots_[i];
    for (int p = 0; p < 2; ++p) {
      const F push = F::all(static_cast<R>(p ? a1 : a0));
      F sum = F::all(0);
      for (int n = 0; n < s.modes; n += 4) {
        const F v = F::load(s.h[p] + n) - F::load(s.g + n) * push, q = F::load(s.q[p] + n) + v, next = v + v - F::load(s.v[p] + n);
        const F h = F::load(s.a + n) * (next - F::load(s.b + n) * q);
        q.store(s.q[p] + n);
        next.store(s.v[p] + n);
        h.store(s.h[p] + n);
        sum = sum + (h - next);
      }
      s.force[p] = static_cast<double>(sum.sum());
    }
  }

  const bool look = (++count_ & 1023) == 0;
  if (stretch_ > 0) {
    pull_ = 0;
    for (int i = 0; i < places_; ++i) {
      Slot& s = slots_[i];
      if (!s.modes || (!s.stretching && restBelow_ > 0)) continue;
      s.slope = lengthwise(s);
      if (look && restBelow_ > 0) rest(s);
      pull_ += s.slope;
    }
  }
  if (look) clear(std::abs(a0) + std::abs(a1));
  return a0;
}

template <class R>
void Guitar<R>::render(float* out, int frames, float* hole) {
  for (int i = 0; i < frames; ++i) {
    const double a = step();
    float h = 0;
    out[i] += static_cast<float>(radiation_.process(a, hole ? &h : nullptr));
    if (hole) hole[i] += h;
  }
}

template <class R>
double Guitar<R>::motion(int place) const {
  const Slot& s = slots_[place];
  double e = 0;
  for (int p = 0; p < 2; ++p)
    for (int n = 0; n < s.modes; ++n) {
      const double c = s.c(n + 1) * 2 / h_, v = static_cast<double>(s.v[p][n]) / c, q = static_cast<double>(s.q[p][n]) * h_ / c;
      e += v * v + 2 * static_cast<double>(s.b[n]) / (h_ * h_) * q * q;
    }
  return std::sqrt(e / 2);
}

template <class R>
double Guitar<R>::energy() const {
  double e = 0;
  for (int k = 0; k < bodyModes_; ++k) e += 0.5 * bm_[k] * (bv_[k] * bv_[k] + bw2_[k] * bq_[k] * h_ * bq_[k] * h_);
  for (int i = 0; i < places_; ++i) {
    const Slot& s = slots_[i];
    if (!s.modes) continue;
    const double m = s.mass / 2;
    for (int p = 0; p < 2; ++p) {
      double left = s.mass / 3;
      for (int n = 0; n < s.modes; ++n) {
        const double c = s.c(n + 1), v = static_cast<double>(s.v[p][n]) * h_ / 2 / c, q = static_cast<double>(s.q[p][n]) * h_ * h_ / 2 / c, w2 = 2 * static_cast<double>(s.b[n]) / (h_ * h_), all = v + c / m * v_[p];
        e += 0.5 * m * (w2 * q * q + all * all);
        left -= c * c / m;
      }
      e += 0.5 * left * v_[p] * v_[p] + 0.5 * s.tension * w_[p] * w_[p];
    }
  }
  return e;
}

template class Guitar<float>;
template class Guitar<double>;

}  // namespace guitar
