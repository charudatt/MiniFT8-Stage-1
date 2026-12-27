#pragma once
#include <math.h>
#include <stdint.h>

class Decimator {
 public:
  static constexpr int TAPS = 96;
  static constexpr int FACTOR = 4;

  void begin(float fsIn = 48000.0f, float cutoff = 5000.0f) {
    const double pi = 3.14159265358979323846;
    double h[TAPS], sum = 0;
    for (int i = 0; i < TAPS; i++) {
      double t = i - (TAPS - 1) / 2.0;
      double x = 2.0 * pi * cutoff / fsIn * t;
      double w = 0.42 - 0.5 * cos(2 * pi * i / (TAPS - 1)) + 0.08 * cos(4 * pi * i / (TAPS - 1));
      h[i] = (fabs(x) < 1e-12 ? 1.0 : sin(x) / x) * w;
      sum += h[i];
    }
    for (int i = 0; i < TAPS; i++) coef_[i] = (float)(h[i] / sum);
    for (int i = 0; i < 2 * TAPS; i++) hist_[i] = 0;
    pos_ = 0;
    phase_ = 0;
  }

  bool push(float in, float *out) {
    hist_[pos_] = hist_[pos_ + TAPS] = in;
    if (++pos_ == TAPS) pos_ = 0;
    if (++phase_ < FACTOR) return false;
    phase_ = 0;
    const float *p = &hist_[pos_];
    float acc = 0;
    for (int i = 0; i < TAPS; i++) acc += p[i] * coef_[i];
    *out = acc;
    return true;
  }

 private:
  float coef_[TAPS];
  float hist_[2 * TAPS];
  int pos_ = 0, phase_ = 0;
};
