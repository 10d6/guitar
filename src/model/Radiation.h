// From the bridge's acceleration to a microphone some way in front of the guitar: the sound hole's share, a small
// sphere's low-pass, and a smooth curve fitted to the recordings (Tables.h).
#pragma once

#include "Simd.h"
#include "Tables.h"

namespace guitar {

class Radiation {
 public:
  void prepare(double sampleRate);           // works out the curve of every guitar
  void setSpec(const GuitarSpec& spec);      // one of kGuitars
  void reset();
  double process(double acceleration, float* hole = nullptr);   // `hole`: the part of it that is the sound hole's

  static double curveDb(const GuitarSpec& spec, double hz);   // the curve asked for
  double responseDb(double hz) const;                         // the curve the filter gives

 private:
  // Resonators side by side on fixed poles, and a direct path: y = d x + sum (b0 x + b1 x1) / (1 + a1 z^-1 + a2 z^-2)
  static constexpr int kPoles = 24;
  struct Curve { float b0[kPoles], b1[kPoles]; float direct; };
  void design(const GuitarSpec& spec, Curve& c) const;

  double rate_ = 48000;
  alignas(16) float a1_[kPoles] = {}, a2_[kPoles] = {}, y1_[kPoles] = {}, y2_[kPoles] = {}, z1_[kPoles] = {}, z2_[kPoles] = {};
  Curve curves_[sizeof(kGuitars) / sizeof(kGuitars[0])] = {};
  const Curve* curve_ = &curves_[0];
  double ha1_ = 0, ha2_ = 0, hb0_ = 1, hb1_ = 0, hb2_ = 0, hx1_ = 0, hx2_ = 0, hy1_ = 0, hy2_ = 0;
  double sphere_ = 0, ball_ = 0, holeBall_ = 0;
  float x1_ = 0, h1_ = 0;
  double through(float in, float& last, float* one, float* two);   // the curve
};

}  // namespace guitar
