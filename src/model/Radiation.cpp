#include "Radiation.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <iterator>
#ifndef __wasm__
#include <mutex>
#endif
#include <vector>

namespace guitar {
namespace {

constexpr double kPi = 3.14159265358979323846;
using Complex = std::complex<double>;

void fft(std::vector<Complex>& x, int sign) {   // a power of two; not scaled
  const std::size_t n = x.size();
  for (std::size_t i = 1, j = 0; i < n; ++i) {
    std::size_t bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(x[i], x[j]);
  }
  for (std::size_t len = 2; len <= n; len <<= 1) {
    std::vector<Complex> turn(len / 2);
    for (std::size_t k = 0; k < len / 2; ++k) turn[k] = std::polar(1.0, sign * 2 * kPi * static_cast<double>(k) / static_cast<double>(len));
    for (std::size_t i = 0; i < n; i += len)
      for (std::size_t k = 0; k < len / 2; ++k) {
        const Complex a = x[i + k], t = x[i + k + len / 2], b(t.real() * turn[k].real() - t.imag() * turn[k].imag(), t.real() * turn[k].imag() + t.imag() * turn[k].real());
        x[i + k] = a + b;
        x[i + k + len / 2] = a - b;
      }
  }
}

}  // namespace

double Radiation::curveDb(const GuitarSpec& spec, double hz) {
  const Point* p = spec.radiation;
  if (hz <= p[0].hz) return p[0].db;
  for (int i = 1; i < kRadiationPoints; ++i)
    if (hz <= p[i].hz) return p[i - 1].db + (p[i].db - p[i - 1].db) * std::log(hz / p[i - 1].hz) / std::log(p[i].hz / p[i - 1].hz);
  return p[kRadiationPoints - 1].db;
}

void Radiation::prepare(double sampleRate) {
  rate_ = sampleRate;
  sphere_ = 1 - std::exp(-2 * kPi * kSphereHz / rate_);
  const double lo = 55, hi = std::min(17000.0, 0.42 * rate_), ratio = std::pow(hi / lo, 1.0 / (kPoles - 1));
  for (int i = 0; i < kPoles; ++i) {
    const double w = 2 * kPi * lo * std::pow(ratio, i) / rate_, r = std::exp(-w * (ratio - 1 / ratio) / 2);
    a1_[i] = static_cast<float>(-2 * r * std::cos(w));
    a2_[i] = static_cast<float>(r * r);
  }
  // Every part of a multi asks for the same curves, and they take a few milliseconds: keep the last ones made.
#ifndef __wasm__   // the browser has one thread, and no mutex
  static std::mutex lock;
  const std::lock_guard<std::mutex> hold(lock);
#endif
  static double madeFor = 0;
  static Curve made[std::size(kGuitars)];
  if (madeFor != rate_)
    for (std::size_t i = 0; i < std::size(kGuitars); ++i) design(kGuitars[i], made[i]);
  madeFor = rate_;
  std::copy(std::begin(made), std::end(made), curves_);
  setSpec(kGuitars[0]);
}

// The curve as a minimum-phase response, then the resonators' weights by least squares (Householder), each frequency
// weighted so that errors count in dB.
void Radiation::design(const GuitarSpec& spec, Curve& c) const {
  const std::size_t n = 16384;
  std::vector<Complex> x(n);
  for (std::size_t i = 0; i < n; ++i) x[i] = curveDb(spec, std::max(1.0, static_cast<double>(std::min(i, n - i)) * rate_ / static_cast<double>(n))) * std::log(10.0) / 20;
  fft(x, 1);
  for (std::size_t i = 0; i < n; ++i) x[i] *= (i == 0 || i == n / 2 ? 1.0 : i < n / 2 ? 2.0 : 0.0) / static_cast<double>(n);
  fft(x, -1);

  constexpr int kPoints = 240, kColumns = 2 * kPoles + 1, kRows = 2 * kPoints;
  std::vector<double> m(static_cast<std::size_t>(kRows * (kColumns + 1)));
  const auto at = [&](int row, int column) -> double& { return m[static_cast<std::size_t>(column * kRows + row)]; };
  for (int i = 0; i < kPoints; ++i) {
    const double hz = 30 * std::pow(0.495 * rate_ / 30, i / (kPoints - 1.0)), bin = hz / rate_ * static_cast<double>(n);
    const auto k = static_cast<std::size_t>(bin);
    const Complex target = std::exp(x[k] + (x[k + 1] - x[k]) * (bin - static_cast<double>(k)));
    const double weight = 1 / std::abs(target);
    const Complex z = std::polar(1.0, -2 * kPi * hz / rate_);
    const auto put = [&](int column, Complex v) { at(2 * i, column) = v.real() * weight; at(2 * i + 1, column) = v.imag() * weight; };
    for (int p = 0; p < kPoles; ++p) {
      const Complex r = 1.0 / (1.0 + static_cast<double>(a1_[p]) * z + static_cast<double>(a2_[p]) * z * z);
      put(2 * p, r);
      put(2 * p + 1, r * z);
    }
    put(2 * kPoles, 1.0);
    put(kColumns, target);
  }
  for (int k = 0; k < kColumns; ++k) {
    double norm = 0;
    for (int i = k; i < kRows; ++i) norm += at(i, k) * at(i, k);
    norm = std::sqrt(norm) * (at(k, k) > 0 ? -1 : 1);
    const double head = at(k, k) - norm;
    for (int j = k + 1; j <= kColumns; ++j) {
      double dot = head * at(k, j);
      for (int i = k + 1; i < kRows; ++i) dot += at(i, k) * at(i, j);
      dot /= norm * head;
      at(k, j) += dot * head;
      for (int i = k + 1; i < kRows; ++i) at(i, j) += dot * at(i, k);
    }
    at(k, k) = norm;
  }
  double w[kColumns];
  for (int k = kColumns - 1; k >= 0; --k) {
    w[k] = at(k, kColumns);
    for (int j = k + 1; j < kColumns; ++j) w[k] -= at(k, j) * w[j];
    w[k] /= at(k, k);
  }
  for (int p = 0; p < kPoles; ++p) { c.b0[p] = static_cast<float>(w[2 * p]); c.b1[p] = static_cast<float>(w[2 * p + 1]); }
  c.direct = static_cast<float>(w[2 * kPoles]);
}

double Radiation::responseDb(double hz) const {
  const Complex z = std::polar(1.0, -2 * kPi * hz / rate_);
  Complex y = curve_->direct;
  for (int p = 0; p < kPoles; ++p)
    y += (static_cast<double>(curve_->b0[p]) + static_cast<double>(curve_->b1[p]) * z) / (1.0 + static_cast<double>(a1_[p]) * z + static_cast<double>(a2_[p]) * z * z);
  return 20 * std::log10(std::abs(y));
}

// The hole's own opening: s^2 / (s^2 + c s + w^2), by the trapezoidal rule.
void Radiation::setSpec(const GuitarSpec& spec) {
  curve_ = &curves_[&spec - kGuitars];
  const double k = 2 * rate_, a0 = k * k + spec.holeDamping * k + spec.holeSquared;
  hb0_ = k * k / a0;
  hb1_ = -2 * hb0_;
  hb2_ = hb0_;
  ha1_ = 2 * (spec.holeSquared - k * k) / a0;
  ha2_ = (k * k - spec.holeDamping * k + spec.holeSquared) / a0;
  reset();
}

void Radiation::reset() {
  for (int i = 0; i < kPoles; ++i) y1_[i] = y2_[i] = z1_[i] = z2_[i] = 0;
  hx1_ = hx2_ = hy1_ = hy2_ = ball_ = holeBall_ = 0;
  x1_ = h1_ = 0;
}

double Radiation::process(double x, float* hole) {
  const double y = hb0_ * x + hb1_ * hx1_ + hb2_ * hx2_ - ha1_ * hy1_ - ha2_ * hy2_;
  hx2_ = hx1_; hx1_ = x; hy2_ = hy1_; hy1_ = y;
  ball_ += sphere_ * (y - ball_);
  const auto in = static_cast<float>(ball_);
  if (hole) {
    holeBall_ += sphere_ * (y - x - holeBall_);
    *hole = static_cast<float>(through(static_cast<float>(holeBall_), h1_, z1_, z2_));
  }
  return through(in, x1_, y1_, y2_);
}

double Radiation::through(float in, float& x1, float* one, float* two) {
  using F = Four<float>;
  const F now = F::all(in), before = F::all(x1);
  F sum = F::all(0);
  for (int i = 0; i < kPoles; i += 4) {
    const F last = F::load(one + i), out = F::load(curve_->b0 + i) * now + F::load(curve_->b1 + i) * before - F::load(a1_ + i) * last - F::load(a2_ + i) * F::load(two + i);
    last.store(two + i);
    out.store(one + i);
    sum = sum + out;
  }
  x1 = in;
  return static_cast<double>(curve_->direct * in + sum.sum());
}

}  // namespace guitar
