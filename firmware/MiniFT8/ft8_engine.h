#pragma once
#include <stdint.h>
#include "monitor.h"

static constexpr int FT8_BLOCK = 1920;
static constexpr int FT8_SLOT_BLOCKS = 92;
static constexpr int FT8_MAX_RESULTS = 40;

struct Ft8Result {
  char text[48];
  int freqHz;
  float dt;
  int score;
};

class AudioConditioner {
 public:
  void process(float *x, int n) {
    if (!primed_ && n) dc_ = x[0], primed_ = true;
    for (int i = 0; i < n; i++) {
      dc_ += (x[i] - dc_) * 0.002f;
      x[i] = (x[i] - dc_) / 2048.0f;
    }
  }
 private:
  float dc_ = 0;
  bool primed_ = false;
};

bool ft8MonitorInit(monitor_t *m);
void ft8MonitorRestart(monitor_t *m);

int ft8Decode(const monitor_t *m, float rateRatio, Ft8Result *out, int maxOut, int *candidates);
