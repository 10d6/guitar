// Checks src/model/Tables.h without the research repo: that it is complete and physically sensible, and that the
// reference numbers cover the same notes.
#include <cmath>
#include <complex>
#include <cstdio>
#include <fstream>
#include <string>

#include "../src/model/Tables.h"

namespace {
constexpr double kPi = 3.14159265358979323846;
int failures = 0;
void check(bool ok, const char* guitar, int i, const char* what) {
  if (!ok) { std::printf("FAIL  %s %d: %s\n", guitar, i, what); ++failures; }
}

// How easily the bridge moves up and down: velocity per newton, at the complex frequency s.
std::complex<double> mobility(const guitar::GuitarSpec& g, std::complex<double> s) {
  std::complex<double> y = 0;
  for (int i = 0; i < g.bodyModeCount; ++i) {
    const auto& m = g.body[i];
    const double w = 2 * kPi * m.hz;
    y += m.up * m.up * s / (m.kg * (s * s + s * w / m.q + w * w));
  }
  return y;
}

int rows(const std::string& path, const std::string& start = "") {
  std::ifstream f(path);
  std::string line;
  int n = 0;
  while (std::getline(f, line))
    if (!line.empty() && line[0] != '#' && line.compare(0, start.size(), start) == 0) ++n;
  return n;
}
}  // namespace

int main(int argc, char** argv) {
  const std::string ref = std::string(argc > 1 ? argv[1] : ".") + "/tests/reference/";
  const int open[6] = {64, 59, 55, 50, 45, 40};
  for (const auto& g : guitar::kGuitars) {
    const bool steel = std::string(g.name) == "steel";
    double pull = 0;
    for (int i = 0; i < 6; ++i) {
      const auto& s = g.strings[i];
      const double hz = 440 * std::exp2((s.midi - 69) / 12.0), speed = 2 * g.length * hz;
      const double tension = s.massPerLength * speed * speed, impedance = s.massPerLength * speed;
      pull += tension;
      check(s.midi == open[i], g.name, i + 1, "standard tuning, highest string first");
      check(tension > (steel ? 80 : 45) && tension < (steel ? 190 : 90), g.name, i + 1, "a real string's tension");
      check(impedance > 0.12 && impedance < 1.2, g.name, i + 1, "a real string's impedance");
      check(i == 0 || s.massPerLength > g.strings[i - 1].massPerLength, g.name, i + 1, "lower strings are heavier");
      check(s.stiffness > 1e-5 && s.stiffness < 1.5e-4, g.name, i + 1, "stiffness in the measured range");
      check(s.lossFriction > 0 && s.lossBending > 0 && s.lossAir > 0, g.name, i + 1, "every loss takes energy");
      // B = pi^2 EI / (T L^2), and a round core of stiffness EA = E pi d^2 / 4 has EI = E pi d^4 / 64.
      const double e = steel ? 2e11 : 5e9, d = std::sqrt(4 * s.coreStiffness / (kPi * e));
      const double b = kPi * kPi * e * kPi * std::pow(d, 4) / 64 / (tension * g.length * g.length);
      check(std::abs(b / s.stiffness - 1) < 1e-6, g.name, i + 1, "the core's two stiffnesses belong together");
    }
    check(pull > (steel ? 600 : 300) && pull < (steel ? 900 : 480), g.name, 0, "the whole set's pull");

    check(g.bodyModeCount > 40 && g.bodyModeCount <= guitar::kMaxBodyModes, g.name, 0, "a full body");
    for (int i = 0; i < g.bodyModeCount; ++i) {
      const auto& m = g.body[i];
      check(m.hz > 40 && m.hz < 20000 && m.q > 0.05 && m.q < 200 && m.kg > 0, g.name, i, "a resonance that loses energy, with a mass");
      check(std::abs(m.up * m.up + m.across * m.across - 1) < 1e-9 && m.up > 0.5, g.name, i, "it moves the bridge mostly up and down");
    }
    // The sound hole's frequency is where the top stands still: a zero of the mobility, between the air and the top.
    const std::complex<double> zero(-g.holeDamping / 2, std::sqrt(g.holeSquared - g.holeDamping * g.holeDamping / 4));
    const double hole = zero.imag() / (2 * kPi);
    check(hole > 95 && hole < 170, g.name, 0, "the hole resonates between the air and the top");
    check(std::abs(mobility(g, zero)) < 1e-6 * std::abs(mobility(g, {0, zero.imag() * 1.5})), g.name, 0, "the bridge stands still at the hole's frequency");

    for (int i = 1; i < guitar::kRadiationPoints; ++i) check(g.radiation[i].hz > g.radiation[i - 1].hz, g.name, i, "radiation points rise in frequency");
    for (int i = 1; i < 3; ++i) {
      check(g.strokes[i].pull > g.strokes[i - 1].pull, g.name, i, "harder pulls further");
      check(g.strokes[i].halfWidth <= g.strokes[i - 1].halfWidth, g.name, i, "harder touches are no wider");
      check(g.strokes[i].touchDb >= g.strokes[i - 1].touchDb, g.name, i, "harder is no duller");
    }
    check(rows(ref + "notes.csv", std::string(g.name) + ",") == 6 * (guitar::kFrets + 1) * 3, g.name, 0, "a reference for every string, fret and strength");
    check(rows(ref + "targets.csv", std::string(g.name) + ",") > 300, g.name, 0, "the recorded guitar's numbers");
  }
  check(rows(ref + "traces.csv") > 1000, "traces", 0, "the sample-by-sample scenes");
  if (!failures) std::printf("OK: two guitars, their references and targets\n");
  return failures != 0;
}
