#include "Hands.h"

#include <algorithm>
#include <cmath>

#include "Even.h"

namespace guitar {
namespace {
constexpr double kDecay = 6.907755;       // 60 dB, in nepers
constexpr double kRestingHand = 30;       // 1/s: strings nobody plays, with Ring at 0
constexpr double kStill = 1e-3;           // m/s; a medium pluck starts near 1
constexpr double kFade = 0.012;           // s
constexpr double kLanding = 0.005;        // s
constexpr double kUsualPlace = 0.12;      // m from the bridge, where a touch's pull is meant for
constexpr double kFurthest = 0.56;        // of the string's length from the bridge: no further than past the middle
// The fret a pitch would be at: below the open string it is that string, slacker, and counts below 0.
int fretFor(const GuitarSpec& g, int string, double pitch) { return static_cast<int>(std::floor(pitch + 0.5)) - g.strings[string].midi; }
constexpr double kSoftPull = 0.0008, kMediumPull = 0.0016, kHardPull = 0.003;   // m, the research's
constexpr double kBrightLoudness[2][2] = {{0.2, 0.32}, {0.27, 0.45}};   // dB louder per dB of Brightness: nylon, steel; down, up
constexpr double kRadian = 0.017453292519943295;
constexpr double kFlattest = 15, kSteepest = 70;             // degrees: a pluck along the top itself would hardly be heard
constexpr double kVaryPlace = 0.12, kVaryLevel = 1, kVaryTone = 1.5, kVaryAngle = 8;     // standard deviations with Variation at 1: share, dB, dB, degrees

// A number near 0, standard deviation 1, never past 2.5: the same for the same pluck.
double chance(std::uint64_t pluck, int which) {
  std::uint64_t x = pluck * 0x9E3779B97F4A7C15ull + static_cast<std::uint64_t>(which + 1) * 0xD1B54A32D192ED03ull;
  double sum = 0;
  for (int i = 0; i < 6; ++i) {
    x ^= x >> 30; x *= 0xBF58476D1CE4E5B9ull; x ^= x >> 27; x *= 0x94D049BB133111EBull; x ^= x >> 31;
    sum += static_cast<double>(x >> 11) / 9007199254740992.0 - 0.5;
  }
  return std::clamp(sum * 1.41421356, -2.5, 2.5);
}
}  // namespace

Pluck touch(const GuitarSpec& spec, double velocity, double dynamics) {
  const double v = std::clamp(velocity, 0.0, 1.0);
  const double hard = dynamics <= 1 ? 0.5 + (v - 0.5) * dynamics : 1 - (1 - v) * dynamics;      // below 0: softer than the softest
  const double tone = std::clamp(hard, 0.0, 1.0);
  const int k = tone < 0.5 ? 0 : 1;
  const double t = 2 * tone - k;
  const Stroke &a = spec.strokes[k], &b = spec.strokes[k + 1];
  Pluck p;
  p.pull = kMediumPull * std::pow(hard < 0.5 ? kMediumPull / kSoftPull : kHardPull / kMediumPull, 2 * hard - 1);
  p.halfWidth = a.halfWidth + (b.halfWidth - a.halfWidth) * t;
  p.touchDb = a.touchDb + (b.touchDb - a.touchDb) * t;
  p.place = spec.pluckPlace;
  p.hardness = tone;
  return p;
}

void brighten(Pluck& p, int guitar, double db) {
  p.touchDb += db;
  p.gain *= std::pow(10.0, -kBrightLoudness[guitar][db > 0] * db / 20);
}

double evenShelf(const GuitarSpec& spec, int string) {
  const auto shelf = [&](int i) { return spec.strings[std::clamp(i, 0, 5)].shelfDb; };
  return (shelf(string - 1) + shelf(string + 1) - 2 * shelf(string)) / 4;
}

void Hands::prepare(double sampleRate) {
  rate_ = sampleRate;
  for (auto& g : guitars_) { g.prepare(sampleRate); g.setSpec(kGuitars[now_.guitar]); }
  for (int i = 0; i < kPlaces; ++i) strings_[i] = {};
  for (int i = 0; i < kOwn; ++i) strings_[i].string = i;
  fade_ = 0;
  count_ = look_ = 0;
}

void Hands::swap() {
  if (!guitars_[playing_].asleep()) {
    playing_ ^= 1;
    fade_ = 1;
  }
  guitars_[playing_].setSpec(kGuitars[now_.guitar]);
  for (int i = 0; i < kPlaces; ++i) strings_[i] = {};
  for (int i = 0; i < kOwn; ++i) strings_[i].string = i;
}

void Hands::stop() { swap(); }

void Hands::hush() {
  for (String& s : strings_) s.hushed = true;
}

void Hands::set(const Settings& s) {
  const bool other = s.guitar != now_.guitar || s.keyboard != now_.keyboard;
  now_ = s;
  if (other) swap();
}

// A place for the note, with its string and fret filled in, or -1.
int Hands::choose(double pitch) {
  const GuitarSpec& spec = kGuitars[now_.guitar];
  const double lowest = now_.keyboard ? kLowestKey : kLowest, highest = now_.keyboard ? kHighestKey : kHighest;
  if (pitch < lowest - 0.5 || pitch >= highest + 0.5) return -1;
  // The same note again is the same string again.
  for (int i = 0; i < kPlaces; ++i)
    if (strings_[i].id && std::abs(strings_[i].pitch - pitch) < 0.01) return i;
  const auto fretOn = [&](int string) { return static_cast<int>(std::floor(pitch + 0.5)) - spec.strings[string].midi; };
  const auto take = [&](int place, int string) {
    strings_[place].string = string;
    strings_[place].fret = std::max(0, fretOn(string));       // below the lowest string, as a keyboard: that string, slacker
    return place;
  };
  for (int i = 0; i < kOwn; ++i)                              // the highest string it's on has the lowest fret
    if (!strings_[i].held && fretOn(i) >= 0 && fretOn(i) <= kFrets) return take(i, i);
  int best = 0;                                                // the same, whoever has it
  while (best < kOwn - 1 && fretOn(best) < 0) ++best;
  if (now_.keyboard) {
    int oldest = -1;
    for (int i = kOwn; i < kPlaces; ++i) {
      if (!strings_[i].id) return take(i, best);
      if (oldest < 0 || strings_[i].held < strings_[oldest].held || (strings_[i].held == strings_[oldest].held && strings_[i].since < strings_[oldest].since)) oldest = i;
    }
    return take(oldest, best);
  }
  int oldest = -1;
  for (int i = 0; i < kOwn; ++i)
    if (fretOn(i) >= 0 && fretOn(i) <= kFrets && (oldest < 0 || strings_[i].since < strings_[oldest].since)) oldest = i;
  return oldest < 0 ? -1 : take(oldest, oldest);
}

int Hands::play(std::uint32_t id, double pitch, const Pluck& p) {
  const int place = choose(pitch);
  if (place < 0) return -1;
  String& s = strings_[place];
  s.id = id;
  s.held = true;
  s.hushed = false;
  for (String& other : strings_) if (!other.id) other.hushed = false;       // idle strings may ring along again
  s.since = ++order_;
  s.pitch = pitch;
  s.soon = s.loss = 0;
  Guitar<float>& g = guitars_[playing_];
  g.fret(place, s.string, s.fret, pitch);
  // The fingers pull about as hard wherever they are, and near the bridge that moves the string less far.
  const double length = kGuitars[now_.guitar].length / std::exp2(s.fret / 12.0), most = kFurthest * length;
  const double wander = now_.vary > 0 ? std::exp(now_.vary * kVaryPlace * chance(order_, 0)) : 1;
  const double here = std::min(p.place * wander, most), usual = std::min(kUsualPlace, most);
  Pluck q = p;
  q.pull *= here * (length - here) / (usual * (length - usual));
  q.place = here;
  if (now_.even > 0) {
    const int at = std::clamp(fretFor(kGuitars[now_.guitar], s.string, pitch), kEvenLowest, kEvenHighest) - kEvenLowest, k = p.hardness < 0.5 ? 0 : 1;
    const double soft = kEven[now_.guitar][k][s.string][at], hard = kEven[now_.guitar][k + 1][s.string][at];
    q.gain *= std::pow(10.0, now_.even * (soft + (hard - soft) * (2 * p.hardness - k)) / 20);
    q.touchDb += now_.even * evenShelf(kGuitars[now_.guitar], s.string);
  }
  if (now_.vary > 0) {
    q.gain *= std::pow(10.0, now_.vary * kVaryLevel * chance(order_, 1) / 20);
    q.touchDb += now_.vary * kVaryTone * chance(order_, 2);
    q.angle = std::clamp(q.angle + now_.vary * kVaryAngle * chance(order_, 3), kFlattest, kSteepest);
    q.gain *= std::sin(p.angle * kRadian) / std::sin(q.angle * kRadian);      // the bridge hears the up-and-down part: how it dies away changes, not how loud it is
  }
  g.pluck(place, q);
  return place;
}

void Hands::letGo(int place, std::uint32_t id) {
  if (sounds(place, id)) strings_[place].held = false;
}

// A string that was let go and is still again: open once more, or off the bridge.
void Hands::rest(int place) {
  String& s = strings_[place];
  Guitar<float>& g = guitars_[playing_];
  if (place < kOwn) {
    if (s.fret || s.pitch != kGuitars[now_.guitar].strings[place].midi) g.fret(place, place, 0, kGuitars[now_.guitar].strings[place].midi);
    const double soon = s.soon, loss = s.loss;
    const bool hushed = s.hushed;
    s = {};
    s.string = place;
    s.hushed = hushed;
    s.soon = soon;
    s.loss = loss;
  } else {
    g.remove(place);
    s = {};
  }
}

void Hands::render(float* out, int frames) {
  Guitar<float>& g = guitars_[playing_];
  bool held = false;
  for (const String& s : strings_) held = held || s.held;
  const double up = 1 - std::clamp(now_.pedal, 0.0, 1.0), stop = kDecay / now_.release, lift = stop * up * up;
  const KeyUp keyUp = now_.keyboard ? KeyUp::Stop : now_.keyUp;
  const double beside = kRestingHand * (1 - now_.ring) * (1 - now_.ring);
  const double along = held || now_.pedal >= 1 || keyUp != KeyUp::Stop ? beside : lift;
  const double near = 1 - std::exp(-frames / (kLanding * rate_));     // a finger lands over a few milliseconds: at once, it clicks
  for (int i = 0; i < kPlaces; ++i) {
    if (!g.has(i)) continue;
    const String& s = strings_[i];
    const bool rings = keyUp == KeyUp::Ring || (keyUp == KeyUp::Lift && s.fret == 0);
    const double want = s.held ? 0 : now_.rest || s.hushed ? stop : !s.id ? along : rings ? 0 : lift;
    double &soon = strings_[i].soon, &loss = strings_[i].loss;        // twice over, so that it begins gently too
    soon += (want - soon) * near;
    loss += (soon - loss) * near;
    if (std::abs(want - soon) + std::abs(want - loss) < 0.01 * (want + 1)) soon = loss = want;
    g.damp(i, loss);
  }

  count_ += frames;
  if (count_ >= 256) {
    count_ -= 256;
    look_ = (look_ + 1) % kPlaces;
    if (strings_[look_].id && !strings_[look_].held && g.motion(look_) < kStill) rest(look_);
  }

  g.render(out, frames);
  if (fade_ > 0) {
    float last[32];
    for (int done = 0; done < frames; done += 32) {
      const int n = std::min(32, frames - done);
      std::fill(last, last + n, 0.0f);
      guitars_[playing_ ^ 1].render(last, n);
      for (int i = 0; i < n; ++i) {
        out[done + i] += last[i] * static_cast<float>(fade_ * fade_ * (3 - 2 * fade_));
        fade_ = std::max(0.0, fade_ - 1 / (kFade * rate_));
      }
    }
  }
}

}  // namespace guitar
