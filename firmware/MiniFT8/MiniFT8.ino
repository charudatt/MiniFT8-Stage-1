#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFiUdp.h>
#include <Preferences.h>

#include <WiFi.h>
#include <sys/time.h>
#include <time.h>
#include "adc_audio.h"
#include "ft8_engine.h"
#include "wifi_setup.h"

static constexpr int AUDIO_GPIO = 4;
static constexpr int RELAY_GPIO = 48;
static constexpr int LED_GPIO = 41;

struct Slot {
  int monitor;
  time_t start;
  float rmsMv, rateRatio;
  uint32_t clipped, lost;
};

static monitor_t monitors[2];
static volatile bool decoderBusy;
static QueueHandle_t slotQueue;
static WebServer server(80);

static SemaphoreHandle_t textLock;

// ===================== PSK Reporter configuration =====================
// Edit these two lines with your station details
static const char *MY_CALLSIGN = "VU2UPX";   // your callsign
static const char *MY_GRID     = "MK69";     // 4 or 6 character Maidenhead grid
static const char *PSK_HOST    = "report.pskreporter.info";
static const uint16_t PSK_PORT = 4739;
static const uint32_t DIAL_FREQ_HZ = 14074000;  // 20 m FT8 dial frequency
// =====================================================================

static Preferences prefs;
static WiFiUDP pskUdp;
static bool pskEnabled = false;
static uint32_t pskSeq = 1;

static bool validCallsign(const char *s) {
  if (!s || strlen(s) < 3 || strlen(s) > 12) return false;
  for (const char *p = s; *p; p++) {
    if (!isalnum((unsigned char)*p) && *p != '/') return false;
  }
  return true;
}
static bool validGrid(const char *s) {
  size_t n = s ? strlen(s) : 0;
  if (n != 4 && n != 6) return false;
  if (!isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[1])) return false;
  if (!isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3])) return false;
  if (n == 6) {
    if (!isalpha((unsigned char)s[4]) || !isalpha((unsigned char)s[5])) return false;
  }
  return true;
}

// Extract callsign from a CQ message. Returns true if it is a CQ and fills callOut.
// Patterns handled: "CQ CALL GRID", "CQ DX CALL GRID", "CQ 20M CALL GRID", etc.
static bool isCqAndExtract(const char *msg, char *callOut, size_t callLen) {
  if (!msg || strncmp(msg, "CQ", 2) != 0) return false;
  const char *p = msg + 2;
  while (*p == ' ') p++;
  // skip optional modifiers (DX, 20M, etc.)
  while (*p && !isalnum((unsigned char)*p)) p++;
  char token[16];
  int i = 0;
  while (*p && *p != ' ' && i < 15) token[i++] = *p++;
  token[i] = 0;
  // if token looks like a modifier (all digits or known words), take next token
  if (strcmp(token, "DX") == 0 || (strlen(token) <= 3 && isdigit((unsigned char)token[0]))) {
    while (*p == ' ') p++;
    i = 0;
    while (*p && *p != ' ' && i < 15) token[i++] = *p++;
    token[i] = 0;
  }
  if (!validCallsign(token)) return false;
  strlcpy(callOut, token, callLen);
  return true;
}

// Minimal PSK Reporter UDP packet (receiver info + one spot)
static void sendPskReport(const char *heardCall, int freqHz, int snr, time_t ts) {
  if (!pskEnabled || !validCallsign(MY_CALLSIGN) || !validGrid(MY_GRID)) return;
  if (!validCallsign(heardCall)) return;

  uint8_t pkt[256];
  int o = 0;
  auto put16 = [&](uint16_t v) { pkt[o++] = v >> 8; pkt[o++] = v & 0xff; };
  auto put32 = [&](uint32_t v) { pkt[o++] = v >> 24; pkt[o++] = (v >> 16) & 0xff; pkt[o++] = (v >> 8) & 0xff; pkt[o++] = v & 0xff; };
  auto putStr = [&](const char *s) { int n = strlen(s); memcpy(pkt + o, s, n); o += n; pkt[o++] = 0; };

  // Simplified header (many implementations use a compact form accepted by the server)
  put16(0x000A);          // length placeholder, filled later
  put16(0x0000);          // flags
  put32(pskSeq++);
  put32((uint32_t)ts);

  // Receiver record
  putStr(MY_CALLSIGN);
  putStr(MY_GRID);
  putStr("FT8");
  put32(DIAL_FREQ_HZ);

  // Spot
  putStr(heardCall);
  put32(DIAL_FREQ_HZ + freqHz);
  put16((uint16_t)(snr & 0xffff));
  put32((uint32_t)ts);
  putStr("FT8");

  // fix length
  pkt[0] = (o >> 8) & 0xff;
  pkt[1] = o & 0xff;

  if (pskUdp.beginPacket(PSK_HOST, PSK_PORT)) {
    pskUdp.write(pkt, o);
    if (!pskUdp.endPacket()) {
      Serial.println("PSK Reporter: UDP send failed");
    } else {
      Serial.printf("PSK Reporter: sent %s\n", heardCall);
    }
  } else {
    Serial.println("PSK Reporter: beginPacket failed");
  }
}


static constexpr int LINES = 60;
static char lines[LINES][96];
static int lineNext;
static char status[160] = "Waiting for the clock";

static void addLine(const char *text) {
  Serial.println(text);
  xSemaphoreTake(textLock, portMAX_DELAY);
  strlcpy(lines[lineNext], text, sizeof(lines[0]));
  lineNext = (lineNext + 1) % LINES;
  xSemaphoreGive(textLock);
}

static void setStatus(const char *text) {
  Serial.println(text);
  xSemaphoreTake(textLock, portMAX_DELAY);
  strlcpy(status, text, sizeof(status));
  xSemaphoreGive(textLock);
}

static double utcNow() {
  timeval tv;
  gettimeofday(&tv, nullptr);
  return tv.tv_sec > 1700000000 ? tv.tv_sec + tv.tv_usec * 1e-6 : 0;
}

static void collectTask(void *) {
  static float block[FT8_BLOCK];
  AudioConditioner cond;
  int cur = 0;
  int64_t lastSlot = 0;
  uint32_t lostBefore = 0;
  for (;;) {
    int64_t slot;
    for (;;) {
      const size_t n = adcAudioRead(block, 64, 1000);
      if (!n) {
        setStatus("NO SAMPLES from the ADC");
        continue;
      }
      cond.process(block, n);
      const double now = utcNow();
      if (now == 0) continue;
      slot = (int64_t)(now / 15);
      if (lastSlot == 0) lastSlot = slot;
      if (slot != lastSlot) break;
    }
    lastSlot = slot;

    digitalWrite(LED_GPIO, HIGH);
    AdcStats st;
    adcAudioStats(&st);
    monitor_t *m = &monitors[cur];
    ft8MonitorRestart(m);
    double sq = 0;
    bool complete = true;
    for (int b = 0; b < FT8_SLOT_BLOCKS && complete; b++) {
      for (size_t have = 0; have < FT8_BLOCK;) {
        const size_t n = adcAudioRead(block + have, FT8_BLOCK - have, 1000);
        if (!n) {
          complete = false;
          break;
        }
        have += n;
      }
      if (!complete) break;
      cond.process(block, FT8_BLOCK);
      for (float v : block) sq += v * v;
      monitor_process(m, block);
    }
    digitalWrite(LED_GPIO, LOW);
    if (!complete) {
      setStatus("NO SAMPLES from the ADC");
      continue;
    }

    adcAudioStats(&st);
    Slot s = {};
    s.monitor = cur;
    s.start = (time_t)(slot * 15);
    const float mean = st.n ? st.sumRaw / st.n : 2048;
    const float mvPerCount = (adcAudioCountsToMv(mean + 200) - adcAudioCountsToMv(mean - 200)) / 400.0f;
    s.rmsMv = sqrt(sq / (FT8_SLOT_BLOCKS * FT8_BLOCK)) * 2048.0f * mvPerCount;
    s.rateRatio = st.rawTotal * 1e6 / (double)(st.rawTimeUs - st.startTimeUs) / 48000.0;
    s.clipped = st.clipped;
    s.lost = st.overflows + st.dropped - lostBefore;
    lostBefore = st.overflows + st.dropped;
    if (decoderBusy) {
      setStatus("Slot skipped: the decoder was still busy");
      continue;
    }
    decoderBusy = true;
    xQueueSend(slotQueue, &s, portMAX_DELAY);
    cur ^= 1;
  }
}

static void decodeTask(void *) {
  static Ft8Result res[FT8_MAX_RESULTS];
  for (;;) {
    Slot s;
    xQueueReceive(slotQueue, &s, portMAX_DELAY);
    const uint32_t t0 = millis();
    int cands = 0;
    const int n = ft8Decode(&monitors[s.monitor], s.rateRatio, res, FT8_MAX_RESULTS, &cands);
    const uint32_t took = millis() - t0;
    decoderBusy = false;
    tm t;
    gmtime_r(&s.start, &t);
    char hms[12];
    strftime(hms, sizeof(hms), "%H:%M:%S", &t);
    for (int i = 0; i < n; i++) {
      char line[96];
      snprintf(line, sizeof(line), "%s %+5.1f %4d Hz  %s", hms, res[i].dt, res[i].freqHz, res[i].text);
      addLine(line);
      char heard[16];
      if (isCqAndExtract(res[i].text, heard, sizeof(heard))) {
        // use score as a rough SNR proxy when true SNR is not available
        sendPskReport(heard, res[i].freqHz, res[i].score, s.start);
      }
    }
    char buf[160];
    snprintf(buf, sizeof(buf), "[%s UTC] %d decoded, %d candidates, %u ms | audio %.1f mV rms%s | lost %u", hms, n,
             cands, (unsigned)took, s.rmsMv,
             s.clipped ? " CLIPPING: turn it down" : (s.rmsMv < 3 ? " (very low)" : ""), (unsigned)s.lost);
    setStatus(buf);
  }
}

static void appendEscaped(String &out, const char *p) {
  for (; *p; p++) {
    if (*p == '<') out += "&lt;";
    else if (*p == '>') out += "&gt;";
    else if (*p == '&') out += "&amp;";
    else out += *p;
  }
}


static void handleLevel() {
  AdcStats st;
  adcAudioStats(&st);
  float pp = 0;
  if (st.n > 10 && st.maxRaw > st.minRaw) {
    pp = adcAudioCountsToMv(st.maxRaw) - adcAudioCountsToMv(st.minRaw);
  }
  // rough rms estimate from peak-to-peak (sine-ish)
  float rms = pp / 2.828f;
  char buf[64];
  snprintf(buf, sizeof(buf), "{\"rms\":%.1f,\"pp\":%.1f}", rms, pp);
  server.send(200, "application/json", buf);
}



static void handleMessages() {
  String json = "[";
  xSemaphoreTake(textLock, portMAX_DELAY);
  bool first = true;
  for (int i = 1; i <= LINES; i++) {
    const char *l = lines[(lineNext - i + LINES) % LINES];
    if (!*l) break;
    if (!first) json += ",";
    first = false;
    json += "\"";
    // minimal JSON escape
    for (const char *p = l; *p; p++) {
      if (*p == '"' || *p == '\\') json += '\\';
      json += *p;
    }
    json += "\"";
  }
  xSemaphoreGive(textLock);
  json += "]";
  server.send(200, "application/json", json);
}

static void handleWaterfall() {
  // Downsampled magnitude row from the most recently used monitor (keeps RAM low)
  monitor_t *m = &monitors[0];
  if (m->wf.num_blocks <= 0 || !m->wf.mag) {
    server.send(200, "application/json", "[]");
    return;
  }
  const int bins = m->wf.num_bins;
  const int step = (bins > 128) ? (bins / 128) : 1;
  const int outBins = (bins + step - 1) / step;
  String json = "[";
  int last = m->wf.num_blocks - 1;
  for (int i = 0; i < outBins; i++) {
    int src = i * step;
    if (src >= bins) src = bins - 1;
    // mag is stored as uint8_t; convert roughly to 0-255 intensity
    uint8_t v = m->wf.mag[last * m->wf.block_stride + src];
    if (i) json += ",";
    json += String(v);
  }
  json += "]";
  server.send(200, "application/json", json);
}


static void handlePskToggle() {
  if (server.hasArg("en")) {
    pskEnabled = (server.arg("en") == "1");
    prefs.putBool("psk", pskEnabled);
  }
  server.send(200, "text/plain", pskEnabled ? "1" : "0");
}

static void handleRoot() {
  char utc[32] = "not set yet";
  const time_t now = (time_t)utcNow();
  if (now) {
    tm t;
    gmtime_r(&now, &t);
    strftime(utc, sizeof(utc), "%Y-%m-%d %H:%M:%S", &t);
  }
  String h;
  h.reserve(22000);
  h = R"rawliteral(<!DOCTYPE html><html><head><meta charset=utf-8>
<meta name=viewport content='width=device-width'><title>FT8 Stage 1</title>
<style>
*{box-sizing:border-box}
body{margin:0;background:#1e1e1e;color:#ddd;font-family:Consolas,Menlo,monospace;font-size:12px;height:100vh;display:flex;flex-direction:column}
.header{background:#252525;padding:4px 8px;border-bottom:1px solid #333;display:flex;align-items:center;gap:10px;flex-shrink:0}
.header h1{margin:0;font-size:14px;font-weight:600;color:#fff}
.status{color:#aaa;font-size:11px;flex:1}
.level-wrap{display:flex;align-items:center;gap:6px}
.level-bar{width:100px;height:10px;background:#333;border-radius:2px;overflow:hidden;border:1px solid #444}
.level-fill{height:100%;width:0%;transition:width .15s,background .15s}
.level-val{font-size:11px;min-width:46px;text-align:right}
.top{display:flex;flex:1;min-height:0;gap:6px;padding:4px}
.panel{background:#252525;border:1px solid #333;border-radius:4px;display:flex;flex-direction:column;min-width:0;flex:1}
.panel-title{background:#2a2a2a;padding:3px 8px;font-weight:600;color:#ccc;border-bottom:1px solid #333;font-size:12px;display:flex;justify-content:space-between}
.scroll{flex:1;overflow-y:auto;padding:2px 4px}
table{width:100%;border-collapse:collapse}
th{text-align:left;padding:2px 6px;background:#252525;color:#bbb;font-size:11px;position:sticky;top:0}
td{padding:1px 6px;border-bottom:1px solid #2a2a2a;white-space:nowrap;line-height:1.3}
tr.cq{background:#1a4d1a;color:#cfc}
tr.other{background:#4d1a1a;color:#fcc}
.txbox{flex:1;background:#1a1a1a;color:#e0e0e0;border:none;padding:4px;font-family:inherit;font-size:12px;resize:none}
.wfpanel{flex-shrink:0;height:220px;background:#111;border-top:1px solid #333;padding:4px;display:flex;flex-direction:column}
.wfpanel canvas{
  flex:1;width:100%;background:#000;
  image-rendering:pixelated;
  image-rendering:-moz-crisp-edges;
  image-rendering:crisp-edges;
  will-change:transform;
  transform:translateZ(0);
  backface-visibility:hidden;
  -webkit-backface-visibility:hidden;
  contain:strict;
}
.btnbar{background:#252525;border-top:1px solid #333;padding:6px;display:flex;gap:8px;flex-shrink:0}
.funcbtn{flex:1;height:36px;font-weight:600;color:#fff;cursor:pointer;background:linear-gradient(#5a5a5a,#3a3a3a);border:1px solid #222;border-radius:4px;box-shadow:inset 0 1px 0 #777,0 2px 2px #000}
.funcbtn:active{background:linear-gradient(#3a3a3a,#2a2a2a)}
.jump{background:#444;color:#fff;border:none;padding:1px 6px;border-radius:3px;cursor:pointer;font-size:11px;display:none}
</style></head><body>
<div class="header">
  <h1>FT8 Stage 1 – )rawliteral";
  h += MY_CALLSIGN;
  h += " ";
  h += MY_GRID;
  h += R"rawliteral(</h1>
  <label style="font-size:12px;display:flex;align-items:center;gap:4px">
    <input type="checkbox" id="psktoggle" onchange="fetch('/psk?en='+(this.checked?1:0))"> PSK Reporter
  </label>
  <span class="status" id="utc">UTC )rawliteral";
  h += utc;
  h += R"rawliteral(</span>
  <div class="level-wrap">
    <div class="level-bar"><div class="level-fill" id="levelfill"></div></div>
    <span class="level-val" id="levelval">-- mV</span>
  </div>
</div>
<div class="top">
  <div class="panel">
    <div class="panel-title">Rx <button class="jump" id="jumpbtn">↓ latest</button></div>
    <div class="scroll" id="rxwrap">
      <table><thead><tr><th>Time</th><th>Δ</th><th>Freq</th><th>Message</th></tr></thead>
      <tbody id="tbody">)rawliteral";

  xSemaphoreTake(textLock, portMAX_DELAY);
  for (int i = 1; i <= LINES; i++) {
    const char *l = lines[(lineNext - i + LINES) % LINES];
    if (!*l) break;
    char timebuf[16]="", dtbuf[16]="", freqbuf[16]="", msgbuf[64]="";
    const char *p = l;
    int ti=0; while (*p && *p!=' ' && ti<15) timebuf[ti++]=*p++; timebuf[ti]=0;
    while (*p==' ') p++;
    int di=0; while (*p && *p!=' ' && di<15) dtbuf[di++]=*p++; dtbuf[di]=0;
    while (*p==' ') p++;
    int fi=0; while (*p && *p!=' ' && fi<15) freqbuf[fi++]=*p++; freqbuf[fi]=0;
    while (*p==' ') p++;
    if (strncmp(p,"Hz",2)==0) { p+=2; while (*p==' ') p++; }
    strlcpy(msgbuf, p, sizeof(msgbuf));
    bool isCq = (strstr(msgbuf,"CQ ")==msgbuf || strstr(msgbuf,"CQ")!=nullptr);
    h += isCq ? "<tr class=cq>" : "<tr class=other>";
    h += "<td>"; appendEscaped(h, timebuf); h += "</td><td>";
    appendEscaped(h, dtbuf); h += "</td><td>";
    appendEscaped(h, freqbuf); h += "</td><td>";
    appendEscaped(h, msgbuf); h += "</td></tr>";
  }
  xSemaphoreGive(textLock);

  h += R"rawliteral(</tbody></table></div></div>
  <div class="panel">
    <div class="panel-title">Tx</div>
    <textarea class="txbox" id="txbox" placeholder="Tx messages (Stage 2)"></textarea>
  </div>
</div>
<div class="wfpanel">
  <canvas id="wf"></canvas>
</div>
<div class="btnbar">
  <button class="funcbtn" onclick="func(1)">Func 1</button>
  <button class="funcbtn" onclick="func(2)">Func 2</button>
  <button class="funcbtn" onclick="func(3)">Func 3</button>
  <button class="funcbtn" onclick="func(4)">Func 4</button>
  <button class="funcbtn" onclick="func(5)">Func 5</button>
  <button class="funcbtn" onclick="func(6)">Func 6</button>
</div>
<script>
const rxwrap = document.getElementById('rxwrap');
const jump = document.getElementById('jumpbtn');
const txbox = document.getElementById('txbox');
let autoScroll = true;
function atBottom(){ return rxwrap.scrollHeight - rxwrap.scrollTop - rxwrap.clientHeight < 40; }
rxwrap.addEventListener('scroll', () => {
  autoScroll = atBottom();
  jump.style.display = autoScroll ? 'none' : 'inline-block';
});
jump.onclick = () => { rxwrap.scrollTop = rxwrap.scrollHeight; autoScroll = true; jump.style.display='none'; };
function scrollRx(){ if (autoScroll) rxwrap.scrollTop = rxwrap.scrollHeight; }
scrollRx();
function func(n){
  txbox.value += '[' + new Date().toLocaleTimeString() + '] Func ' + n + ' (TODO)\\n';
  txbox.scrollTop = txbox.scrollHeight;
}
function updateLevel(){
  fetch('/level').then(r=>r.json()).then(d=>{
    const rms = d.rms||0;
    const pct = Math.min(100, (rms/50)*100);
    const fill = document.getElementById('levelfill');
    fill.style.width = pct+'%';
    let col = '#c33';
    if (rms>=8 && rms<=35) col='#3c3';
    else if (rms>35 && rms<=55) col='#cc3';
    else if (rms>55) col='#c33';
    fill.style.background = col;
    document.getElementById('levelval').textContent = rms.toFixed(1)+' mV';
  }).catch(()=>{});
}
setInterval(updateLevel, 500);
updateLevel();

// Waterfall
const canvas = document.getElementById('wf');
const ctx = canvas.getContext('2d');
function resize(){ canvas.width = canvas.clientWidth; canvas.height = canvas.clientHeight; }
window.addEventListener('resize', resize); resize();
function colorMap(v){ // 0-255 -> blue to red
  const t = v / 255;
  const r = Math.min(255, Math.floor(t * 2 * 255));
  const g = Math.min(255, Math.floor((t < 0.5 ? t*2 : (1-t)*2) * 180));
  const b = Math.min(255, Math.floor((1-t) * 255));
  return 'rgb('+r+','+g+','+b+')';
}
function drawRow(data){
  const w = canvas.width, h = canvas.height;
  const img = ctx.getImageData(0, 1, w, h-1);
  ctx.putImageData(img, 0, 0); // scroll up (newest at bottom)
  const bw = w / data.length;
  for (let i = 0; i < data.length; i++){
    ctx.fillStyle = colorMap(data[i]);
    ctx.fillRect(i*bw, h-1, Math.ceil(bw), 1);
  }
}
function pollWf(){
  fetch('/waterfall').then(r=>r.json()).then(drawRow).catch(()=>{});
}
setInterval(pollWf, 100); // ~10 Hz
// Update Rx table without reloading the page (keeps waterfall alive)
function refreshMessages(){
  fetch('/messages').then(r=>r.json()).then(lines=>{
    const tb = document.getElementById('tbody');
    tb.innerHTML = '';
    lines.forEach(l=>{
      // parse "HH:MM:SS +DT FREQ Hz message"
      const parts = l.split(/\s+/);
      const time = parts[0]||'';
      const dt = parts[1]||'';
      const freq = parts[2]||'';
      const msg = parts.slice(4).join(' ')||parts.slice(3).join(' ');
      const isCq = msg.startsWith('CQ');
      const tr = document.createElement('tr');
      tr.className = isCq ? 'cq' : 'other';
      tr.innerHTML = '<td>'+time+'</td><td>'+dt+'</td><td>'+freq+'</td><td>'+msg+'</td>';
      tb.appendChild(tr);
    });
    if (autoScroll) rxwrap.scrollTop = rxwrap.scrollHeight;
  }).catch(()=>{});
}
setInterval(refreshMessages, 2000);
fetch('/psk').then(r=>r.text()).then(t=>{ document.getElementById('psktoggle').checked = (t.trim()==='1'); }).catch(()=>{});
</script></body></html>)rawliteral";
  server.send(200, "text/html", h);
}

static void halt(const char *why) {
  for (;;) {
    Serial.printf("STOPPED: %s\n", why);
    delay(3000);
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println("\n\nFT8 receiver starting");
  pinMode(RELAY_GPIO, OUTPUT);
  digitalWrite(RELAY_GPIO, LOW);
  pinMode(LED_GPIO, OUTPUT);
  if (!psramFound()) halt("no PSRAM. Set Tools > PSRAM to OPI PSRAM and upload again.");
  textLock = xSemaphoreCreateMutex();
  slotQueue = xQueueCreate(1, sizeof(Slot));
  if (!textLock || !slotQueue || !ft8MonitorInit(&monitors[0]) || !ft8MonitorInit(&monitors[1]))
    halt("out of memory");

  wifiConnect();
  prefs.begin("ft8", false);
  pskEnabled = prefs.getBool("psk", false);
  if (!validCallsign(MY_CALLSIGN) || !validGrid(MY_GRID)) {
    Serial.println("PSK Reporter: invalid callsign or grid – reporting disabled");
    pskEnabled = false;
  }
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  MDNS.begin("ft8");
  server.on("/", handleRoot);
  server.on("/level", handleLevel);
  server.on("/waterfall", handleWaterfall);
  server.on("/messages", handleMessages);
  server.on("/psk", handlePskToggle);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
  Serial.printf("Web page: http://%s  or  http://ft8.local\n", WiFi.localIP().toString().c_str());

  if (!adcAudioBegin(AUDIO_GPIO)) halt("the ADC did not start");
  if (xTaskCreatePinnedToCore(decodeTask, "decode", 16384, nullptr, 1, nullptr, 1) != pdPASS ||
      xTaskCreatePinnedToCore(collectTask, "collect", 40960, nullptr, 5, nullptr, 1) != pdPASS)
    halt("could not start the tasks");
  Serial.println("Listening. The first full slot starts once the clock is set.");
}

void loop() {
  server.handleClient();
  delay(2);
}
