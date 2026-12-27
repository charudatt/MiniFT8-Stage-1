#include "wifi_setup.h"
#include <Arduino.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

static const char *AP_NAME = "FT8-ESP32-S3";
static const char *AP_PASS = "ft8setup";
static constexpr uint32_t PORTAL_MS = 300000;

static String escapeHtml(String s) {
  s.replace("&", "&amp;");
  s.replace("<", "&lt;");
  s.replace(">", "&gt;");
  s.replace("\"", "&quot;");
  return s;
}

static void portal() {
  WiFi.mode(WIFI_STA);
  String options;
  const int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) options += "<option value=\"" + escapeHtml(WiFi.SSID(i)) + "\">";
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_NAME, AP_PASS);
  delay(200);
  const IPAddress ip = WiFi.softAPIP();
  Serial.printf("\nWI-FI SETUP: join network \"%s\" (password %s), then open http://%s\n", AP_NAME, AP_PASS,
                ip.toString().c_str());

  WebServer web(80);
  DNSServer dns;
  dns.start(53, "*", ip);
  const String page =
      "<!DOCTYPE html><meta name=viewport content='width=device-width'><title>FT8 Wi-Fi setup</title>"
      "<body style='font-family:sans-serif;margin:2em'><h2>FT8 receiver: Wi-Fi setup</h2>"
      "<p>Use a 2.4 GHz network.</p><form method=post action=/save>"
      "<p>Network<br><input name=s list=n required maxlength=32><datalist id=n>" +
      options +
      "</datalist><p>Password<br><input name=p type=password maxlength=63>"
      "<p><button>Save and connect</button></form>";
  bool saved = false;
  web.on("/save", HTTP_POST, [&]() {
    Preferences pf;
    pf.begin("ft8wifi", false);
    pf.putString("ssid", web.arg("s"));
    pf.putString("pass", web.arg("p"));
    pf.end();
    web.send(200, "text/html", "<h2>Saved. The receiver is restarting.</h2>");
    saved = true;
  });
  web.onNotFound([&]() { web.send(200, "text/html", page); });
  web.begin();
  const uint32_t t0 = millis();
  while (!saved && millis() - t0 < PORTAL_MS) {
    dns.processNextRequest();
    web.handleClient();
    delay(2);
  }
  delay(1000);
  ESP.restart();
}

bool wifiConnect() {
  Preferences pf;
  pf.begin("ft8wifi", false);
  const String ssid = pf.getString("ssid", ""), pass = pf.getString("pass", "");
  pf.end();
  if (ssid.length()) {
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid.c_str(), pass.c_str());
    Serial.print("Joining saved Wi-Fi");
    for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) {
      delay(500);
      Serial.print(".");
    }
    Serial.println();
    if (WiFi.status() == WL_CONNECTED) return true;
    Serial.println("Could not join it.");
  }
  portal();
  return false;
}
