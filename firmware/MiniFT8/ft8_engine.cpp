#include "ft8_engine.h"
#include <math.h>
#include <string.h>
#include "decode.h"
#include "message.h"

static constexpr int MAX_CANDIDATES = 140;
static constexpr int MIN_SCORE = 10;
static constexpr int LDPC_ITERATIONS = 25;

struct HashEntry {
  uint32_t n22;
  char call[12];
};
static HashEntry s_calls[256];
static int s_next;

static void saveHash(const char *call, uint32_t n22) {
  for (auto &e : s_calls)
    if (e.call[0] && e.n22 == n22 && !strcmp(e.call, call)) return;
  s_calls[s_next].n22 = n22;
  strncpy(s_calls[s_next].call, call, sizeof(s_calls[0].call) - 1);
  s_calls[s_next].call[sizeof(s_calls[0].call) - 1] = 0;
  s_next = (s_next + 1) % 256;
}

static bool lookupHash(ftx_callsign_hash_type_t type, uint32_t hash, char *call) {
  const int shift = type == FTX_CALLSIGN_HASH_10_BITS ? 12 : type == FTX_CALLSIGN_HASH_12_BITS ? 10 : 0;
  for (int i = 1; i <= 256; i++) {
    const HashEntry &e = s_calls[(s_next - i + 256) % 256];
    if (e.call[0] && (e.n22 >> shift) == hash) {
      strcpy(call, e.call);
      return true;
    }
  }
  call[0] = 0;
  return false;
}

bool ft8MonitorInit(monitor_t *m) {
  monitor_config_t cfg = {};
  cfg.f_min = 200;
  cfg.f_max = 3000;
  cfg.sample_rate = 12000;
  cfg.time_osr = 2;
  cfg.freq_osr = 2;
  cfg.protocol = FTX_PROTOCOL_FT8;
  monitor_init(m, &cfg);
  return m->window && m->last_frame && m->fft_work && m->fft_cfg && m->wf.mag;
}

void ft8MonitorRestart(monitor_t *m) {
  monitor_reset(m);
  memset(m->last_frame, 0, m->nfft * sizeof(float));
}

int ft8Decode(const monitor_t *m, float rateRatio, Ft8Result *out, int maxOut, int *candidates) {
  static ftx_candidate_t cand[MAX_CANDIDATES];
  static ftx_message_t seen[FT8_MAX_RESULTS];
  const int n = ftx_find_candidates(&m->wf, MAX_CANDIDATES, cand, MIN_SCORE);
  if (candidates) *candidates = n;
  if (maxOut > FT8_MAX_RESULTS) maxOut = FT8_MAX_RESULTS;
  ftx_callsign_hash_interface_t hashIf = {lookupHash, saveHash};
  int found = 0;
  for (int i = 0; i < n && found < maxOut; i++) {
    ftx_message_t msg;
    ftx_decode_status_t st;
    if (!ftx_decode_candidate(&m->wf, &cand[i], LDPC_ITERATIONS, &msg, &st)) continue;
    bool dup = false;
    for (int k = 0; k < found && !dup; k++) dup = !memcmp(seen[k].payload, msg.payload, sizeof(msg.payload));
    if (dup) continue;
    Ft8Result &r = out[found];
    memset(&r, 0, sizeof(r));
    ftx_message_offsets_t off;
    if (ftx_message_decode(&msg, &hashIf, r.text, &off) != FTX_MESSAGE_RC_OK) continue;
    const float bin = m->min_bin + cand[i].freq_offset + (float)cand[i].freq_sub / m->wf.freq_osr;
    const float blk = cand[i].time_offset + (float)cand[i].time_sub / m->wf.time_osr;
    r.freqHz = (int)lroundf(bin / m->symbol_period * rateRatio);
    r.dt = (blk - 1.0f) * m->symbol_period - 0.5f;
    r.score = cand[i].score;
    seen[found++] = msg;
  }
  return found;
}
