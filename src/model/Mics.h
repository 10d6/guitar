// A pair of microphones in front of the guitar.
//
// Places are measured as players do: `along` the strings from the bridge towards the head, `up` towards the player's face, and
// `distance` straight out from the top, all in metres.
//
// Below about 300 Hz a guitar breathes: the top and the air in the sound hole push together, evenly in every direction. Further up
// the top moves in parts, and what leaves it differs from side to side (Perry 2014 measured single and double sources: the double
// ones take over above 300 Hz). So each microphone hears
//   - the top at the bridge and the hole beside it, each louder the nearer it is: close to the hole there is more of the hole;
//   - something that differs between the two ends of the top: the same sound above 250 Hz with its phases scattered, added at one
//     end and taken away at the other. The two microphones' sum has none of it;
//   - less of the highs the further it is off to the side.
// At `Place{}` the first is the guitar as the model has it, which the owner knows. How strong the other two are is judgement: there
// is no open measurement of a guitar's directions above 2 kHz.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace guitar {

class Mics {
 public:
  static constexpr double kNearest = 0.15, kFarthest = 6;                // m
  static constexpr double kHole = 0.16, kMiddle = 0.08, kApart = 1.2;    // m from the bridge: the hole's middle, and between the two
  struct Place {
    double along = kMiddle, up = 0, distance = 0.8, spacing = 0.5;       // m; the two are never further apart than kApart times the distance
  };

  void prepare(double sampleRate) {
    rate_ = sampleRate;
    follow_ = static_cast<float>(1 - std::exp(-1 / (0.02 * rate_)));
    const auto corner = [&](double hz) { const double g = std::tan(kPi * std::min(hz, 0.45 * rate_) / rate_); return static_cast<float>(g / (1 + g)); };
    for (std::size_t k = 0; k < kShelves; ++k) shelf_[k] = corner(kShelfHz[k]);
    below_ = corner(250);
    for (std::size_t k = 0; k < kScatter; ++k) {
      const double g = std::tan(kPi * std::min(350 * std::pow(1.9, static_cast<double>(k)), 0.45 * rate_) / rate_);
      turn_[k] = static_cast<float>((g - 1) / (g + 1));
    }
    reset();
  }
  void reset() {
    past_.fill(0);
    wide_.fill(0);
    in_.fill(0);
    low_ = 0;
    at_ = 0;
    for (Ear& e : ears_) e = {};
    fresh_ = true;
  }

  // Where they are now; they glide there. Returns about how much power they hear, against Place{}, for a hand on the fader.
  double place(const Place& p) {
    const Near usual = near({Place{}.along, Place{}.up, Place{}.distance});
    const double z = std::clamp(p.distance, kNearest, kFarthest);
    const double spacing = std::min(p.spacing, kApart * z);
    double lengths[2], power = 0;
    for (std::size_t e = 0; e < 2; ++e) {
      const std::array<double, 3> m{p.along + (e == 0 ? -0.5 : 0.5) * spacing, p.up, z};   // facing the guitar, its head is on the right
      const Near n = near(m);
      const double x = m[0] - kMiddle, away = std::sqrt(x * x + m[1] * m[1] + z * z), aside = 1 - z / away;
      auto& goal = ears_[e].goal;
      goal[kTop] = static_cast<float>(n.top / usual.top);
      goal[kAir] = static_cast<float>(n.hole / usual.hole - n.top / usual.top);               // on top of the hole's share in the whole
      goal[kSide] = static_cast<float>(kSides * x / away * n.top / usual.top);
      for (std::size_t k = 0; k < kShelves; ++k) goal[kFirstShelf + k] = static_cast<float>(std::pow(10, -kAsideDb[k] * aside / 20));
      lengths[e] = away;
      const double top = n.top / usual.top, air = n.hole / usual.hole, side = kSides * x / away * top;
      const double middle = static_cast<double>(goal[kFirstShelf]);
      power += 0.5 * (0.34 * air * air + 0.66 * (top * top + side * side) * middle * middle);   // fitted to both guitars' loudness in 15 places
    }
    const double nearer = std::min(lengths[0], lengths[1]);
    for (std::size_t e = 0; e < 2; ++e) ears_[e].goal[kLate] = static_cast<float>((lengths[e] - nearer) / 343.4 * rate_);
    if (fresh_) for (Ear& e : ears_) e.now = e.goal;
    fresh_ = false;
    return power;
  }

  // `whole` is the guitar as it always sounded; `hole` the part of it that is the hole's.
  void process(const float* whole, const float* hole, float* left, float* right, int frames) {
    for (int i = 0; i < frames; ++i) {
      at_ = (at_ + 1) & (kPast - 1);
      const float v = (whole[i] - low_) * below_, slow = v + low_;
      low_ = slow + v;
      float x = whole[i] - slow;
      for (std::size_t k = 0; k < kScatter; ++k) {             // all-passes: every frequency as strong, each turned differently
        const float y = turn_[k] * (x - wide_[k]) + in_[k];
        in_[k] = x;
        wide_[k] = y;
        x = y;
      }
      float* now = &past_[static_cast<std::size_t>(3 * at_)];
      now[0] = whole[i];
      now[1] = hole[i];
      now[2] = x;
      left[i] = hear(ears_[0]);
      right[i] = hear(ears_[1]);
    }
    for (Ear& e : ears_) {                                    // what dies away or arrives would otherwise end in very small, slow numbers
      for (float& v : e.memory) rest(v);
      for (std::size_t k = 0; k < kCount; ++k) if (std::abs(e.goal[k] - e.now[k]) < 1e-7f) e.now[k] = e.goal[k];
    }
    rest(low_);
    for (std::size_t k = 0; k < kScatter; ++k) { rest(wide_[k]); rest(in_[k]); }
  }

 private:
  static void rest(float& v) { if (std::abs(v) < 1e-15f) v = 0; }
  static constexpr double kPi = 3.14159265358979323846;
  static constexpr int kPast = 1024;                          // samples: over 5 ms at 192 kHz, and the widest pair needs 3
  static constexpr std::size_t kShelves = 3, kScatter = 6;
  static constexpr double kShelfHz[kShelves] = {600, 1800, 5000}, kAsideDb[kShelves] = {3, 4, 5};   // fully to the side each takes this off above it
  static constexpr double kSides = 1.5;
  enum : std::size_t { kTop, kAir, kSide, kFirstShelf, kLate = kFirstShelf + kShelves, kCount };

  struct Near { double top, hole; };
  static Near near(const std::array<double, 3>& m) {          // neither is a point: close by, the level stops rising
    const double flat = m[1] * m[1] + m[2] * m[2], h = m[0] - kHole;
    return {1 / std::sqrt(m[0] * m[0] + flat + 0.18 * 0.18), 1 / std::sqrt(h * h + flat + 0.1 * 0.1)};
  }

  struct Ear { std::array<float, kCount> goal{}, now{}; std::array<float, kShelves> memory{}; };
  float hear(Ear& e) {
    for (std::size_t k = 0; k < kCount; ++k) e.now[k] += (e.goal[k] - e.now[k]) * follow_;
    const float d = std::min(e.now[kLate], static_cast<float>(kPast - 4));
    const int n = static_cast<int>(d);
    const float t = d - static_cast<float>(n);
    const auto ago = [&](int k) {
      const float* p = &past_[static_cast<std::size_t>(3 * ((at_ - k) & (kPast - 1)))];
      return e.now[kTop] * p[0] + e.now[kAir] * p[1] + e.now[kSide] * p[2];
    };
    float x;
    if (n == 0) x = ago(0) + t * (ago(1) - ago(0));           // the nearer one isn't late
    else {                                                    // between samples: a cubic through four of them
      const float a = ago(n - 1), b = ago(n), c = ago(n + 1), f = ago(n + 2);
      x = b + 0.5f * t * (c - a + t * (2 * a - 5 * b + 4 * c - f + t * (3 * (b - c) + f - a)));
    }
    for (std::size_t k = 0; k < kShelves; ++k) {
      const float v = (x - e.memory[k]) * shelf_[k], slow = v + e.memory[k];
      e.memory[k] = slow + v;
      x = slow + e.now[kFirstShelf + k] * (x - slow);
    }
    return x;
  }

  double rate_ = 48000;
  float follow_ = 0, below_ = 0, low_ = 0;
  std::array<float, kShelves> shelf_{};
  std::array<float, kScatter> turn_{}, wide_{}, in_{};
  std::array<float, 3 * static_cast<std::size_t>(kPast)> past_{};
  int at_ = 0;
  std::array<Ear, 2> ears_{};
  bool fresh_ = true;
};

// Brings soft and loud closer together. Loud playing stays about as loud, and everything below it comes up.
class Press {
 public:
  void prepare(double sampleRate) { rate_ = sampleRate; level_ = 0; gain_ = 1; }
  void process(double amount, float* left, float* right, int frames) {   // 0 to 1; at 0 it does nothing at all
    if (amount <= 0 && std::abs(gain_ - 1) < 1e-5) { gain_ = 1; level_ = 0; return; }
    const double over = -12 - 16 * amount, give = 1 - 1 / (1 + 3 * amount), up = (kLoud - over) * give;
    const double rise = 1 - std::exp(-1 / (0.004 * rate_)), fall = 1 - std::exp(-1 / (0.16 * rate_));
    for (int i = 0; i < frames; ++i) {
      const double l = static_cast<double>(left[i]), r = static_cast<double>(right[i]), now = std::max(l * l, r * r);
      level_ += (now - level_) * (now > level_ ? rise : fall);
      if (level_ < 1e-20) level_ = 0;
      const double past = 10 * std::log10(level_ + 1e-12) - over, bent = past < -3 ? 0 : past > 3 ? past : (past + 3) * (past + 3) / 12;
      const double want = std::pow(10.0, (up - bent * give) / 20);
      gain_ += (want - gain_) * 0.02;
      left[i] = static_cast<float>(l * gain_);
      right[i] = static_cast<float>(r * gain_);
    }
  }
 private:
  static constexpr double kLoud = -9;                         // dBFS: a hard chord on this level
  double rate_ = 48000, level_ = 0, gain_ = 1;
};

}  // namespace guitar
