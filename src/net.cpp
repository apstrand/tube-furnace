#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Update.h>
#include <Preferences.h>
#include "config.h"
#include "net.h"
#include "webpage.h"

namespace {

// Settings stored in NVS; editable from the web Settings form.
struct Settings {
    String staSsid, staPass;   // network to join; empty = access point only
    String apSsid, apPass;     // fallback/setup access point
    String host;               // hostname and mDNS name (<host>.local)
    String user, pass;         // web UI basic auth; pass is also the OTA password
} cfg;

WebServer server(80);
String info = "WiFi starting";
bool apOn = false, staUp = false, otaUp = false;
uint32_t staTryAt = 0, staUpAt = 0;
bool restartPending = false;
uint32_t restartAt = 0;

// Chart history: one sample every HISTORY_INTERVAL_MS, temps in 0.25 °C units.
constexpr int16_t NO_TEMP = INT16_MIN;
struct Sample {
    int16_t a, b, sp;   // TC1, TC2, auto setpoint in 1/16 °C (NO_TEMP outside auto)
    uint16_t power;     // heater power, hundredths of a percent
};
Sample hist[HISTORY_LEN];
uint32_t histCount = 0, lastHistAt = 0;

// Build-time defaults replace saved settings when they change, so editing
// platformio.ini and reflashing takes effect; otherwise web settings persist.
void applyBuildDefaults() {
    String build = String(DEFAULT_STA_SSID) + '\n' + DEFAULT_STA_PASS + '\n' + DEFAULT_AP_SSID + '\n' +
                   DEFAULT_AP_PASS + '\n' + DEFAULT_HOSTNAME + '\n' + DEFAULT_WEB_USER + '\n' + DEFAULT_WEB_PASS;
    Preferences p;
    p.begin("furnace", false);
    if (p.getString("build", "") != build) {
        if (p.isKey("build")) Serial.println("net: build settings changed, replacing saved settings");
        p.clear();
        p.putString("build", build);
    }
    p.end();
}

void loadSettings() {
    applyBuildDefaults();
    Preferences p;
    p.begin("furnace", true);
    cfg.staSsid = p.getString("sta_ssid", DEFAULT_STA_SSID);
    cfg.staPass = p.getString("sta_pass", DEFAULT_STA_PASS);
    cfg.apSsid = p.getString("ap_ssid", DEFAULT_AP_SSID);
    cfg.apPass = p.getString("ap_pass", DEFAULT_AP_PASS);
    cfg.host = p.getString("host", DEFAULT_HOSTNAME);
    cfg.user = p.getString("user", DEFAULT_WEB_USER);
    cfg.pass = p.getString("pass", DEFAULT_WEB_PASS);
    p.end();
}

void saveSettings() {
    Preferences p;
    p.begin("furnace", false);
    p.putString("sta_ssid", cfg.staSsid);
    p.putString("sta_pass", cfg.staPass);
    p.putString("ap_ssid", cfg.apSsid);
    p.putString("ap_pass", cfg.apPass);
    p.putString("host", cfg.host);
    p.putString("user", cfg.user);
    p.putString("pass", cfg.pass);
    p.end();
}

String jsonStr(const String &s) {
    String o = "\"";
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') {
            o += '\\';
            o += c;
        } else if ((uint8_t)c < 0x20) {
            char b[8];
            snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else {
            o += c;
        }
    }
    return o + "\"";
}

void appendTemp(String &o, int16_t q) {
    if (q == NO_TEMP) {
        o += "null";
    } else {
        char b[12];
        snprintf(b, sizeof(b), "%.2f", q / 16.0f);
        o += b;
    }
}

// 1/16 °C in an int16 covers -2047..2047 °C.
int16_t quant(float c) { return (int16_t)lroundf(c * 16); }
int16_t quant(const Reading &r) { return r.ok ? quant(r.c) : NO_TEMP; }

void appendTemp(String &o, const Reading &r) {
    if (!r.ok) o += "null";
    else o += String(r.c, 2);
}

void appendSample(String &o, const Sample &s) {
    o += '[';
    appendTemp(o, s.a);
    o += ',';
    appendTemp(o, s.b);
    o += ',';
    appendTemp(o, s.sp);
    o += ',' + String(s.power / 100.0f, 2) + ']';
}

bool auth() {
    if (server.authenticate(cfg.user.c_str(), cfg.pass.c_str())) return true;
    server.requestAuthentication(BASIC_AUTH, "Tube furnace");
    return false;
}

void sendJson(int code, const String &body) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(code, "application/json", body);
}

void startAp() {
    WiFi.mode(cfg.staSsid.isEmpty() ? WIFI_AP : WIFI_AP_STA);
    WiFi.softAP(cfg.apSsid.c_str(), cfg.apPass.c_str());
    apOn = true;
    Serial.printf("wifi: access point \"%s\" up at %s\n", cfg.apSsid.c_str(),
                  WiFi.softAPIP().toString().c_str());
}

void stopAp() {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    apOn = false;
    Serial.println("wifi: access point off");
}

void startOta() {
    ArduinoOTA.setHostname(cfg.host.c_str());
    ArduinoOTA.setPassword(cfg.pass.c_str());
    ArduinoOTA.onStart([] {
        appHeaterOff("Firmware update");
        Serial.println("ota: update started, heater off");
    });
    ArduinoOTA.onEnd([] { Serial.println("ota: done, restarting"); });
    ArduinoOTA.onError([](ota_error_t e) { Serial.printf("ota: error %u\n", e); });
    ArduinoOTA.begin();   // also starts mDNS as <host>.local
    MDNS.addService("http", "tcp", 80);
    otaUp = true;
}

// Parses an optional numeric argument. Missing: leaves v alone, returns true.
bool argFloat(const char *name, float &v) {
    if (!server.hasArg(name)) return true;
    String a = server.arg(name);
    char *end;
    float f = strtof(a.c_str(), &end);
    if (a.isEmpty() || *end || isnan(f) || isinf(f)) return false;
    v = f;
    return true;
}

String g(float v) {
    char b[20];
    snprintf(b, sizeof(b), "%g", v);
    return b;
}

void replyResult(const char *err) {
    sendJson(err ? 400 : 200, err ? "{\"ok\":false,\"error\":" + jsonStr(err) + "}" : "{\"ok\":true}");
}

void handleStatus() {
    if (!auth()) return;
    AppStatus s = appStatus();
    String o = "{\"tc1\":";
    appendTemp(o, s.tc1);
    o += ",\"tc2\":";
    appendTemp(o, s.tc2);
    o += ",\"mode\":\"";
    o += modeName(s.mode);
    o += "\",\"heater\":";
    o += s.heater ? "true" : "false";
    o += ",\"power\":" + g(s.power * 100);
    o += ",\"target\":" + String(s.target, 1) + ",\"rate\":" + String(s.rate, 1);
    o += ",\"remote\":";
    o += s.remote ? "true" : "false";
    o += ",\"sp\":";
    if (s.mode == Mode::Auto) o += String(s.setpoint, 2);
    else o += "null";
    o += ",\"tc1_raw\":";
    appendTemp(o, s.tc1Raw);
    o += ",\"tc2_raw\":";
    appendTemp(o, s.tc2Raw);
    o += ",\"manual_power\":" + String(s.manualPower * 100, 1);
    o += ",\"kp\":" + g(s.kp) + ",\"ki\":" + g(s.ki) + ",\"kd\":" + g(s.kd);
    o += ",\"ff_loss\":" + g(s.ffLoss) + ",\"ff_rad\":" + g(s.ffRad) + ",\"ff_heat\":" + g(s.ffHeat);
    o += ",\"p\":" + g(s.pTerm) + ",\"i\":" + g(s.iTerm) + ",\"d\":" + g(s.dTerm) + ",\"ff\":" + g(s.ffTerm);
    o += ",\"max_c\":" + String(s.maxC, 1) + ",\"max_power\":" + g(s.maxPower * 100);
    o += ",\"ms\":" + String(millis());
    o += ",\"trip\":";
    o += s.trip ? jsonStr(s.trip) : "null";
    o += ",\"ain1\":" + String(s.ain1Mv) + ",\"ain2\":" + String(s.ain2Mv);
    o += ",\"seq\":" + String(histCount);
    o += ",\"last\":";
    if (histCount) appendSample(o, hist[(histCount - 1) % HISTORY_LEN]);
    else o += "null";
    o += ",\"net\":" + jsonStr(info);
    o += ",\"uptime\":" + String(millis() / 1000);
    o += ",\"defpass\":";
    o += cfg.pass == FACTORY_WEB_PASS ? "true" : "false";
    o += "}";
    sendJson(200, o);
}

void handleMode() {
    if (!auth()) return;
    String m = server.arg("mode");
    Mode want;
    if (m == "off") want = Mode::Off;
    else if (m == "manual") want = Mode::Manual;
    else if (m == "auto") want = Mode::Auto;
    else {
        sendJson(400, "{\"ok\":false,\"error\":\"mode must be off, manual or auto\"}");
        return;
    }
    const char *err = nullptr;
    float pw;
    if (!argFloat("power", pw)) err = "power must be a number";
    else if (server.hasArg("power")) err = appSetManualPower(pw / 100);
    if (!err) err = appSetMode(want);
    Serial.printf("web: mode %s requested%s%s\n", m.c_str(), err ? ", refused: " : "", err ? err : "");
    replyResult(err);
}

// GET: current control settings. POST: change any subset of
//   target (°C) and rate (°C/min): take over from the knobs (rate defaults to the current one)
//   knobs=1: hand target and rate back to the knobs
//   kp, ki, kd: controller gains (missing ones keep their value); save=1 keeps them in NVS
//   ff_loss (power per °C above ambient), ff_rad (power per (K/1000)^4), ff_heat (°C/s per unit power, 0 = off): feed-forward
//   max_c: trip temperature (30..HEATER_MAX_C); resets to HEATER_MAX_C on restart
//   manual_power: Manual mode power in percent
//   max_power: cap on heater power in percent, Auto and Manual (save=1 keeps it)
void handleControl() {
    if (!auth()) return;
    if (server.method() == HTTP_POST) {
        AppStatus s = appStatus();
        float t = s.target, r = s.rate, kp = s.kp, ki = s.ki, kd = s.kd, fl = s.ffLoss, fr = s.ffRad, fh = s.ffHeat, mc, mp, xp;
        const char *err = nullptr;
        bool okArgs = argFloat("target", t) && argFloat("rate", r) && argFloat("kp", kp) && argFloat("ki", ki) &&
                      argFloat("kd", kd) && argFloat("ff_loss", fl) && argFloat("ff_rad", fr) && argFloat("ff_heat", fh) && argFloat("max_c", mc) && argFloat("manual_power", mp) && argFloat("max_power", xp);
        if (!okArgs) err = "values must be numbers";
        if (!err && server.hasArg("max_c")) err = appSetMaxC(mc);
        if (!err && server.hasArg("max_power")) err = appSetMaxPower(xp / 100, server.arg("save") == "1");
        if (!err && server.hasArg("manual_power")) err = appSetManualPower(mp / 100);
        if (!err && (server.hasArg("kp") || server.hasArg("ki") || server.hasArg("kd") || server.hasArg("ff_loss") ||
                     server.hasArg("ff_rad") || server.hasArg("ff_heat") || server.hasArg("save")))
            err = appSetGains(kp, ki, kd, fl, fr, fh, server.arg("save") == "1");
        if (!err && server.arg("knobs") == "1") appUseKnobs();
        else if (!err && (server.hasArg("target") || server.hasArg("rate"))) err = appSetTarget(t, r);
        Serial.printf("web: control %s%s\n", err ? "refused: " : "ok", err ? err : "");
        if (err) {
            replyResult(err);
            return;
        }
    }
    AppStatus s = appStatus();
    sendJson(200, "{\"ok\":true,\"target\":" + String(s.target, 1) + ",\"rate\":" + String(s.rate, 2) +
                      ",\"remote\":" + (s.remote ? "true" : "false") + ",\"kp\":" + g(s.kp) + ",\"ki\":" + g(s.ki) +
                      ",\"kd\":" + g(s.kd) + ",\"ff_loss\":" + g(s.ffLoss) + ",\"ff_rad\":" + g(s.ffRad) +
                      ",\"ff_heat\":" + g(s.ffHeat) + ",\"max_c\":" + String(s.maxC, 1) +
                      ",\"max_power\":" + g(s.maxPower * 100) + ",\"manual_power\":" + g(s.manualPower * 100) +
                      "}");
}

void handleHistory() {
    if (!auth()) return;
    uint32_t n = histCount < (uint32_t)HISTORY_LEN ? histCount : HISTORY_LEN;
    uint32_t first = histCount - n;
    server.sendHeader("Cache-Control", "no-store");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");
    String o = "{\"interval\":" + String(HISTORY_INTERVAL_MS) + ",\"seq\":" + String(histCount) + ",\"d\":[";
    for (uint32_t i = 0; i < n; i++) {
        const Sample &s = hist[(first + i) % HISTORY_LEN];
        if (i) o += ',';
        appendSample(o, s);
        if (o.length() > 1400) {
            server.sendContent(o);
            o = "";
        }
    }
    o += "]}";
    server.sendContent(o);
    server.sendContent("");
}

void handleGetConfig() {
    if (!auth()) return;
    sendJson(200, "{\"sta_ssid\":" + jsonStr(cfg.staSsid) + ",\"ap_ssid\":" + jsonStr(cfg.apSsid) +
                      ",\"host\":" + jsonStr(cfg.host) + ",\"user\":" + jsonStr(cfg.user) + "}");
}

bool validHost(const String &h) {
    if (h.isEmpty() || h.length() > 32) return false;
    for (size_t i = 0; i < h.length(); i++) {
        char c = h[i];
        if (!isalnum((unsigned char)c) && c != '-') return false;
    }
    return true;
}

void handleSetConfig() {
    if (!auth()) return;
    Settings n = cfg;
    n.staSsid = server.arg("sta_ssid");
    n.apSsid = server.arg("ap_ssid");
    n.host = server.arg("host");
    n.user = server.arg("user");
    // Passwords: blank means keep the current one.
    if (server.arg("sta_pass").length()) n.staPass = server.arg("sta_pass");
    if (server.arg("ap_pass").length()) n.apPass = server.arg("ap_pass");
    if (server.arg("pass").length()) n.pass = server.arg("pass");
    if (n.staSsid.isEmpty()) n.staPass = "";

    const char *err = nullptr;
    if (n.staSsid.length() > 32 || n.apSsid.length() > 32) err = "Network names are at most 32 characters";
    else if (n.apSsid.isEmpty()) err = "The access point needs a name";
    else if (n.apPass.length() < 8 || n.apPass.length() > 63) err = "The access point password needs 8 to 63 characters";
    else if (n.staPass.length() > 63) err = "The WiFi password is at most 63 characters";
    else if (!validHost(n.host)) err = "Hostname: letters, digits and - only";
    else if (n.user.isEmpty() || n.pass.isEmpty()) err = "Web user and password can't be empty";
    if (err) {
        sendJson(400, "{\"ok\":false,\"error\":" + jsonStr(err) + "}");
        return;
    }
    cfg = n;
    saveSettings();
    Serial.println("web: settings saved, restarting");
    sendJson(200, "{\"ok\":true}");
    restartPending = true;
    restartAt = millis() + 1000;
}

bool uploadAuthed = false;

void handleUpdateDone() {
    if (!auth()) return;
    bool ok = uploadAuthed && !Update.hasError();
    server.sendHeader("Connection", "close");
    server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : "Update failed");
    if (ok) {
        restartPending = true;
        restartAt = millis() + 1000;
    }
}

void handleUpdateUpload() {
    HTTPUpload &up = server.upload();
    if (up.status == UPLOAD_FILE_START) {
        uploadAuthed = server.authenticate(cfg.user.c_str(), cfg.pass.c_str());
        if (!uploadAuthed) return;
        appHeaterOff("Firmware update");
        Serial.printf("web: firmware upload %s, heater off\n", up.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
    } else if (!uploadAuthed) {
        return;
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (Update.write(up.buf, up.currentSize) != up.currentSize) Update.printError(Serial);
    } else if (up.status == UPLOAD_FILE_END) {
        if (Update.end(true)) Serial.printf("web: firmware written, %u bytes\n", up.totalSize);
        else Update.printError(Serial);
    } else if (up.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        Serial.println("web: firmware upload aborted");
    }
}

void setupRoutes() {
    server.on("/", HTTP_GET, [] {
        if (!auth()) return;
        server.send(200, "text/html", WEB_PAGE);
    });
    server.on("/api/status", HTTP_GET, handleStatus);
    server.on("/api/mode", HTTP_POST, handleMode);
    server.on("/api/control", HTTP_ANY, handleControl);
    server.on("/api/history", HTTP_GET, handleHistory);
    server.on("/api/config", HTTP_GET, handleGetConfig);
    server.on("/api/config", HTTP_POST, handleSetConfig);
    server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
    server.onNotFound([] { server.send(404, "text/plain", "Not found"); });
}

}  // namespace

void netBegin() {
    loadSettings();
    WiFi.persistent(false);   // settings live in our own NVS namespace
    WiFi.setHostname(cfg.host.c_str());
    if (cfg.staSsid.isEmpty()) {
        Serial.println("wifi: no network configured");
        startAp();
    } else {
        WiFi.mode(WIFI_STA);
        WiFi.setAutoReconnect(true);
        WiFi.begin(cfg.staSsid.c_str(), cfg.staPass.c_str());
        Serial.printf("wifi: connecting to \"%s\"\n", cfg.staSsid.c_str());
    }
    staTryAt = millis();
    setupRoutes();
    server.begin();
}

void netLoop() {
    uint32_t now = millis();
    bool up = WiFi.status() == WL_CONNECTED;
    if (up != staUp) {
        staUp = up;
        if (up) {
            staUpAt = now;
            Serial.printf("wifi: connected to \"%s\", ip %s, http://%s.local/\n", cfg.staSsid.c_str(),
                          WiFi.localIP().toString().c_str(), cfg.host.c_str());
        } else {
            staTryAt = now;
            Serial.println("wifi: connection lost");
        }
    }

    if (!cfg.staSsid.isEmpty()) {
        if (!up && !apOn && now - staTryAt >= STA_CONNECT_TIMEOUT_MS) {
            Serial.println("wifi: can't connect, starting setup access point");
            startAp();
        }
        if (!up && now - staTryAt >= STA_RETRY_MS) {
            staTryAt = now;
            WiFi.begin(cfg.staSsid.c_str(), cfg.staPass.c_str());
        }
        if (up && apOn && now - staUpAt >= AP_LINGER_MS) stopAp();
    }

    if (!otaUp && (up || apOn)) startOta();

    if (up) info = "http://" + cfg.host + ".local  " + WiFi.localIP().toString();
    else if (apOn) info = "WiFi " + cfg.apSsid + "  http://" + WiFi.softAPIP().toString();
    else info = "WiFi connecting to " + cfg.staSsid;

    if (otaUp) ArduinoOTA.handle();
    server.handleClient();

    if (restartPending && (int32_t)(now - restartAt) >= 0) {
        appHeaterOff("Restarting");
        delay(100);
        ESP.restart();
    }
}

void netRecord(const AppStatus &s) {
    uint32_t now = millis();
    if (histCount && now - lastHistAt < HISTORY_INTERVAL_MS) return;
    lastHistAt = now;
    int16_t sp = s.mode == Mode::Auto ? quant(s.setpoint) : NO_TEMP;
    hist[histCount % HISTORY_LEN] = {quant(s.tc1), quant(s.tc2), sp, (uint16_t)lroundf(s.power * 10000)};
    histCount++;
}

const String &netInfo() { return info; }
