#include "adc_audio.h"
#include "decimator.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_continuous.h"
#include "esp_timer.h"
#include "freertos/stream_buffer.h"

static constexpr uint32_t RAW_RATE = 48000;
static constexpr uint32_t FRAME_BYTES = 256 * SOC_ADC_DIGI_RESULT_BYTES;
static constexpr uint32_t POOL_BYTES = FRAME_BYTES * 16;
static constexpr size_t OUT_SAMPLES = 12000;

static adc_continuous_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_channel;
static StreamBufferHandle_t s_out;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static AdcStats s_stats;
static volatile uint32_t s_overflows;
static Decimator s_dec;

static bool IRAM_ATTR onOverflow(adc_continuous_handle_t, const adc_continuous_evt_data_t *, void *) {
  s_overflows = s_overflows + 1;
  return false;
}

static void resetInterval() {
  s_stats.n = s_stats.clipped = 0;
  s_stats.minRaw = 4095;
  s_stats.maxRaw = 0;
  s_stats.sumRaw = 0;
}

static void captureTask(void *) {
  static uint8_t frame[FRAME_BYTES];
  static float out[FRAME_BYTES / SOC_ADC_DIGI_RESULT_BYTES];
  bool first = true;
  for (;;) {
    uint32_t got = 0;
    if (adc_continuous_read(s_adc, frame, FRAME_BYTES, &got, 1000) != ESP_OK) continue;
    const int64_t now = esp_timer_get_time();
    uint32_t n = 0, clipped = 0, sum = 0;
    uint16_t lo = 4095, hi = 0;
    size_t outN = 0;
    for (uint32_t i = 0; i + SOC_ADC_DIGI_RESULT_BYTES <= got; i += SOC_ADC_DIGI_RESULT_BYTES) {
      const adc_digi_output_data_t *d = (const adc_digi_output_data_t *)&frame[i];
      if (d->type2.unit != 0 || d->type2.channel != s_channel) continue;
      const uint16_t v = d->type2.data;
      n++;
      sum += v;
      if (v < lo) lo = v;
      if (v > hi) hi = v;
      if (v < 20 || v > 4075) clipped++;
      float y;
      if (s_dec.push((float)v, &y)) out[outN++] = y;
    }
    const size_t sent = xStreamBufferSend(s_out, out, outN * sizeof(float), 0) / sizeof(float);

    portENTER_CRITICAL(&s_mux);
    if (first) s_stats.startTimeUs = now;
    else s_stats.rawTotal += n;
    s_stats.rawTimeUs = now;
    s_stats.dropped += outN - sent;
    s_stats.n += n;
    s_stats.clipped += clipped;
    s_stats.sumRaw += sum;
    if (lo < s_stats.minRaw) s_stats.minRaw = lo;
    if (hi > s_stats.maxRaw) s_stats.maxRaw = hi;
    portEXIT_CRITICAL(&s_mux);
    first = false;
  }
}

bool adcAudioBegin(int gpio) {
  adc_unit_t unit;
  if (adc_continuous_io_to_channel(gpio, &unit, &s_channel) != ESP_OK || unit != ADC_UNIT_1) return false;
  s_dec.begin((float)RAW_RATE);
  resetInterval();
  s_out = xStreamBufferCreate(OUT_SAMPLES * sizeof(float), sizeof(float));
  if (!s_out) return false;

  adc_continuous_handle_cfg_t hc = {};
  hc.max_store_buf_size = POOL_BYTES;
  hc.conv_frame_size = FRAME_BYTES;
  if (adc_continuous_new_handle(&hc, &s_adc) != ESP_OK) return false;

  adc_digi_pattern_config_t pat = {};
  pat.atten = ADC_ATTEN_DB_12;
  pat.channel = s_channel;
  pat.unit = ADC_UNIT_1;
  pat.bit_width = ADC_BITWIDTH_12;
  adc_continuous_config_t cfg = {};
  cfg.pattern_num = 1;
  cfg.adc_pattern = &pat;
  cfg.sample_freq_hz = RAW_RATE;
  cfg.conv_mode = ADC_CONV_SINGLE_UNIT_1;
  cfg.format = ADC_DIGI_OUTPUT_FORMAT_TYPE2;
  if (adc_continuous_config(s_adc, &cfg) != ESP_OK) return false;

  adc_continuous_evt_cbs_t cbs = {};
  cbs.on_pool_ovf = onOverflow;
  if (adc_continuous_register_event_callbacks(s_adc, &cbs, nullptr) != ESP_OK) return false;

  adc_cali_curve_fitting_config_t cc = {};
  cc.unit_id = ADC_UNIT_1;
  cc.chan = s_channel;
  cc.atten = ADC_ATTEN_DB_12;
  cc.bitwidth = ADC_BITWIDTH_12;
  if (adc_cali_create_scheme_curve_fitting(&cc, &s_cali) != ESP_OK) s_cali = nullptr;

  if (adc_continuous_start(s_adc) != ESP_OK) return false;
  return xTaskCreatePinnedToCore(captureTask, "adc_audio", 4096, nullptr, 10, nullptr, 0) == pdPASS;
}

size_t adcAudioRead(float *dst, size_t count, uint32_t timeoutMs) {
  return xStreamBufferReceive(s_out, dst, count * sizeof(float), pdMS_TO_TICKS(timeoutMs)) / sizeof(float);
}

void adcAudioStats(AdcStats *out) {
  portENTER_CRITICAL(&s_mux);
  *out = s_stats;
  resetInterval();
  portEXIT_CRITICAL(&s_mux);
  out->overflows = s_overflows;
}

float adcAudioCountsToMv(float counts) {
  int mv;
  if (s_cali && adc_cali_raw_to_voltage(s_cali, (int)lroundf(counts), &mv) == ESP_OK) return (float)mv;
  return counts * 3100.0f / 4095.0f;
}
