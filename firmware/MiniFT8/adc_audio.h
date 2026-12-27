#pragma once
#include <Arduino.h>

struct AdcStats {
  uint64_t rawTotal;
  int64_t rawTimeUs;
  int64_t startTimeUs;
  uint32_t overflows;
  uint32_t dropped;
  uint32_t n;
  uint32_t clipped;
  uint16_t minRaw, maxRaw;
  double sumRaw;
};

bool adcAudioBegin(int gpio);
size_t adcAudioRead(float *dst, size_t count, uint32_t timeoutMs);
void adcAudioStats(AdcStats *out);
float adcAudioCountsToMv(float counts);
