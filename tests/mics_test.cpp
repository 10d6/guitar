// Checks src/model/Mics.h: the usual place keeps the guitar's tone, moving the microphones doesn't click, nothing is left running, and
// Compress brings up what is soft without making loud playing louder.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "../src/model/Mics.h"

using guitar::Mics;
using guitar::Press;

namespace {
int failures = 0;
void check(bool ok, const char* what, double value = 0) {
  std::printf("%s  %s (%.4g)\n", ok ? "ok  " : "FAIL", what, value);
  if (!ok) ++failures;
}
constexpr double kPi = 3.14159265358979323846;
struct Stereo { std::vector<float> l, r; };
Stereo run(Mics& m, const std::vector<float>& x, float hole = 0.3f) {
  Stereo out{std::vector<float>(x.size()), std::vector<float>(x.size())};
  for (std::size_t i = 0; i < x.size(); i += 32) {
    float air[32];
    const int n = static_cast<int>(std::min<std::size_t>(32, x.size() - i));
    for (int k = 0; k < n; ++k) air[k] = hole * x[i + static_cast<std::size_t>(k)];
    m.process(&x[i], air, &out.l[i], &out.r[i], n);
  }
  return out;
}
std::vector<float> sine(double hz, double rate, double seconds, double level = 0.5) {
  std::vector<float> x(static_cast<std::size_t>(seconds * rate));
  for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(level * std::sin(2 * kPi * hz * static_cast<double>(i) / rate));
  return x;
}
double power(const std::vector<float>& x, std::size_t from = 0) { double s = 0; for (std::size_t i = from; i < x.size(); ++i) s += static_cast<double>(x[i]) * static_cast<double>(x[i]); return s / static_cast<double>(x.size() - from); }
double db(double ratio) { return 10 * std::log10(ratio); }
}  // namespace

int main() {
  {
    double worst = 0, sum = 0;
    for (double hz : {90.0, 180.0, 400.0, 900.0, 2000.0, 4500.0, 9000.0}) {
      const auto x = sine(hz, 48000, 0.5);
      Mics m;
      m.prepare(48000);
      m.place({});
      const Stereo y = run(m, x);
      std::vector<float> mid(x.size());
      for (std::size_t i = 0; i < x.size(); ++i) mid[i] = 0.5f * (y.l[i] + y.r[i]);
      worst = std::max(worst, std::abs(db((power(y.l, 9600) + power(y.r, 9600)) / 2 / power(x, 9600))));
      sum = std::max(sum, std::abs(db(power(mid, 9600) / power(x, 9600))));
    }
    check(worst < 1.5, "the usual place: both ears together are as loud as the guitar at every pitch, dB", worst);
    check(sum < 1.5, "and so is their sum in mono, dB", sum);
  }
  {
    Mics m;
    m.prepare(48000);
    m.place({0.3, 0.1, 0.4, 0});
    const Stereo y = run(m, sine(700, 48000, 0.3));
    check(y.l == y.r, "no width is mono, sample for sample");
  }
  {
    double jump = 0, still = 0;
    for (const bool moving : {false, true}) {
      Mics m;
      m.prepare(48000);
      m.place({});
      std::vector<float> all;
      for (int k = 0; k < 40; ++k) {
        if (moving) m.place(k % 2 ? Mics::Place{-0.4, 0.5, 0.15, 1} : Mics::Place{0.8, -0.5, 6, 0});
        std::vector<float> x(1600);
        for (std::size_t i = 0; i < x.size(); ++i) x[i] = static_cast<float>(0.5 * std::sin(2 * kPi * 200 * static_cast<double>(i + 1600 * static_cast<std::size_t>(k)) / 48000));
        const Stereo y = run(m, x);
        all.insert(all.end(), y.l.begin(), y.l.end());
      }
      double& most = moving ? jump : still;
      for (std::size_t i = 3; i < all.size(); ++i) most = std::max(most, std::abs(static_cast<double>(all[i]) - 3 * static_cast<double>(all[i - 1]) + 3 * static_cast<double>(all[i - 2]) - static_cast<double>(all[i - 3])));
    }
    check(jump < 0.01, "thrown from end to end 30 times a second: no clicks", jump);
  }
  {
    bool fine = true;
    double least = 1e9, most = 0;
    for (double rate : {44100.0, 192000.0})
      for (double along : {-0.4, 0.08, 0.8})
        for (double up : {-0.6, 0.0, 0.6})
          for (double distance : {0.15, 0.8, 6.0})
            for (double width : {0.0, 1.0}) {
              Mics m;
              m.prepare(rate);
              const double p = m.place({along, up, distance, width});
              const Stereo y = run(m, sine(330, rate, 0.1));
              for (float v : y.l) fine = fine && std::isfinite(v) && std::abs(v) < 8;
              for (float v : y.r) fine = fine && std::isfinite(v) && std::abs(v) < 8;
              least = std::min(least, p);
              most = std::max(most, p);
            }
    check(fine, "every corner of the controls, at 44.1 and 192 kHz");
    check(least > 0, "and the power it expects there is above nothing", least);
  }
  {
    Mics m;
    m.prepare(48000);
    m.place({0.3, 0, 0.3, 0.3});
    run(m, sine(300, 48000, 0.2));
    m.place({0.08, 0, 2, 0});
    run(m, std::vector<float>(48000 * 4));
    const Stereo y = run(m, std::vector<float>(4800));
    int left = 0;
    for (std::size_t i = 0; i < y.l.size(); ++i) left += y.l[i] != 0 || y.r[i] != 0;
    check(!left, "silence in is exact silence out, soon after", left);
  }
  {
    auto x = sine(300, 48000, 1), y = x;
    Press p;
    p.prepare(48000);
    p.process(0, x.data(), y.data(), static_cast<int>(x.size()));
    check(x == sine(300, 48000, 1) && y == x, "Compress at 0 changes nothing");
    double before = -1e9, loudest = 0, rises = 1e9;
    for (double level : {0.01, 0.03, 0.1, 0.35}) {
      auto l = sine(300, 48000, 1, level), r = l;
      const double in = power(l, 24000);
      p.prepare(48000);
      p.process(1, l.data(), r.data(), static_cast<int>(l.size()));
      const double out = db(power(l, 24000));
      rises = std::min(rises, out - before);
      before = out;
      loudest = out - db(in);
    }
    check(rises > 0, "at 100 louder playing is still louder, dB", rises);
    check(std::abs(loudest) < 2, "and loud playing stays about as loud, dB", loudest);
  }
  if (failures) std::printf("%d failed\n", failures); else std::puts("OK");
  return failures != 0;
}
