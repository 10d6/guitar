// Four numbers at a time, the same on every compiler (after 10d6/horn's Simd.h): SSE2 on x86, NEON on 64-bit Arm,
// simd128 in the browser, plain numbers elsewhere. Every lane does what the scalar code would, so the results are the
// same everywhere. Four<double> is always plain: only the tests use it, to hold the model to the research's numbers.
#pragma once

#if defined(__SSE2__) || defined(_M_X64)
#include <emmintrin.h>
#define GUITAR_SSE 1
#elif defined(__aarch64__) || defined(_M_ARM64)
#include <arm_neon.h>
#define GUITAR_NEON 1
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#define GUITAR_WASM 1
#endif

namespace guitar {

template <class R>
struct Four {
  R v[4];
  static Four load(const R* p) { return {{p[0], p[1], p[2], p[3]}}; }
  void store(R* p) const { for (int i = 0; i < 4; ++i) p[i] = v[i]; }
  static Four all(R x) { return {{x, x, x, x}}; }
  R sum() const { return (v[0] + v[2]) + (v[1] + v[3]); }
  friend Four operator+(Four a, Four b) { return {{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3]}}; }
  friend Four operator-(Four a, Four b) { return {{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2], a.v[3] - b.v[3]}}; }
  friend Four operator*(Four a, Four b) { return {{a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3]}}; }
};

#if defined(GUITAR_SSE)
template <>
struct Four<float> {
  __m128 v;
  static Four load(const float* p) { return {_mm_loadu_ps(p)}; }
  void store(float* p) const { _mm_storeu_ps(p, v); }
  static Four all(float x) { return {_mm_set1_ps(x)}; }
  float sum() const {
    const __m128 t = _mm_add_ps(v, _mm_movehl_ps(v, v));
    return _mm_cvtss_f32(_mm_add_ss(t, _mm_shuffle_ps(t, t, 1)));
  }
  friend Four operator+(Four a, Four b) { return {_mm_add_ps(a.v, b.v)}; }
  friend Four operator-(Four a, Four b) { return {_mm_sub_ps(a.v, b.v)}; }
  friend Four operator*(Four a, Four b) { return {_mm_mul_ps(a.v, b.v)}; }
};
#elif defined(GUITAR_NEON)
template <>
struct Four<float> {
  float32x4_t v;
  static Four load(const float* p) { return {vld1q_f32(p)}; }
  void store(float* p) const { vst1q_f32(p, v); }
  static Four all(float x) { return {vdupq_n_f32(x)}; }
  float sum() const {
    const float32x2_t t = vadd_f32(vget_low_f32(v), vget_high_f32(v));
    return vget_lane_f32(t, 0) + vget_lane_f32(t, 1);
  }
  friend Four operator+(Four a, Four b) { return {vaddq_f32(a.v, b.v)}; }
  friend Four operator-(Four a, Four b) { return {vsubq_f32(a.v, b.v)}; }
  friend Four operator*(Four a, Four b) { return {vmulq_f32(a.v, b.v)}; }
};
#elif defined(GUITAR_WASM)
template <>
struct Four<float> {
  v128_t v;
  static Four load(const float* p) { return {wasm_v128_load(p)}; }
  void store(float* p) const { wasm_v128_store(p, v); }
  static Four all(float x) { return {wasm_f32x4_splat(x)}; }
  float sum() const {
    return (wasm_f32x4_extract_lane(v, 0) + wasm_f32x4_extract_lane(v, 2)) + (wasm_f32x4_extract_lane(v, 1) + wasm_f32x4_extract_lane(v, 3));
  }
  friend Four operator+(Four a, Four b) { return {wasm_f32x4_add(a.v, b.v)}; }
  friend Four operator-(Four a, Four b) { return {wasm_f32x4_sub(a.v, b.v)}; }
  friend Four operator*(Four a, Four b) { return {wasm_f32x4_mul(a.v, b.v)}; }
};
#endif

}  // namespace guitar
