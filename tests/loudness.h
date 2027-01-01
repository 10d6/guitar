// The loudness of a mono sound at 48 kHz in dB, K-weighted as in ITU-R BS.1770: one number, no gating.
#pragma once

#include <cmath>
#include <vector>

inline double loudness(const std::vector<float>& x) {
  double a1 = 0, a2 = 0, b1 = 0, b2 = 0, c1 = 0, c2 = 0, e = 0;
  for (const float in : x) {
    const double v = static_cast<double>(in);
    const double b = 1.53512485958697 * v - 2.69169618940638 * a1 + 1.19839281085285 * a2 + 1.69065929318241 * b1 - 0.73248077421585 * b2;
    const double c = b - 2 * b1 + b2 + 1.99004745483398 * c1 - 0.99007225036621 * c2;
    a2 = a1; a1 = v; b2 = b1; b1 = b; c2 = c1; c1 = c;
    e += c * c;
  }
  return 10 * std::log10(e / static_cast<double>(x.size()) + 1e-20);
}
