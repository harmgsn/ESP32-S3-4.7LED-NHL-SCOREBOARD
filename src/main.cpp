#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <esp_netif.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Arduino_GFX_Library.h>
#include <time.h>
#include "config.h"

// =============================================================================
// Dark Theme Palette (RGB565)
// =============================================================================
#define COL_BG          0x0841 // Deep charcoal (#080A0F)
#define COL_SURFACE     0x10A3 // Elevated card (#12161F)
#define COL_BORDER      0x2965 // Crisp subtle border (#2A3142)
#define COL_ACCENT      0x1A9F // Scheduled badge blue
#define COL_TEXT        0xFFFF // Pure white
#define COL_MUTED       0x94B2 // Cool slate gray
#define COL_RED         0xF800 // Live badge red
#define COL_WHITE       0xFFFF
#define COL_BLACK       0x0000

// =============================================================================
// Waveshare ESP32-S3-Touch-LCD-4.3B (800x480 RGB + CH422G I/O Expander)
// =============================================================================
#define I2C_SDA       8
#define I2C_SCL       9
#define CH422G_WR_SET 0x24
#define CH422G_WR_IO  0x38

void initCH422G() {
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(400000);
  delay(20);

  Wire.beginTransmission(CH422G_WR_SET);
  Wire.write(0x01);
  Wire.endTransmission();

  Wire.beginTransmission(CH422G_WR_IO);
  Wire.write(0x14);
  Wire.endTransmission();
  delay(20);

  // Pull EXIO1 (TP_RST), EXIO2 (DISP/BL), EXIO3 (LCD_RST), EXIO4 (SD_CS) HIGH
  Wire.beginTransmission(CH422G_WR_IO);
  Wire.write(0x1E);
  Wire.endTransmission();
  delay(60);
}

Arduino_ESP32RGBPanel *rgbpanel = new Arduino_ESP32RGBPanel(
    5,   // DE
    3,   // VSYNC
    46,  // HSYNC
    7,   // PCLK
    1,   // R0
    2,   // R1
    42,  // R2
    41,  // R3
    40,  // R4
    39,  // G0
    0,   // G1
    45,  // G2
    48,  // G3
    47,  // G4
    21,  // G5
    14,  // B0
    38,  // B1
    18,  // B2
    17,  // B3
    10,  // B4
    0,        // hsync_polarity
    8,        // hsync_front_porch
    4,        // hsync_pulse_width
    8,        // hsync_back_porch
    0,        // vsync_polarity
    8,        // vsync_front_porch
    4,        // vsync_pulse_width
    8,        // vsync_back_porch
    1,        // pclk_active_neg
    14000000, // prefer_speed (14 MHz)
    false,    // useBigEndian
    0,        // de_idle_high
    0,        // pclk_idle_high
    800 * 20  // bounce_buffer_size_px
);

Arduino_RGB_Display *gfx = new Arduino_RGB_Display(
    800, 480, rgbpanel, SCREEN_ROTATION, true
);

// =============================================================================
// Scoreboard State
// =============================================================================
struct NhlGame {
  bool valid = false;
  bool isLive = false;
  String gameState = "";     // LIVE, CRIT, FINAL, OFF, FUT, PRE
  String awayAbbrev = "";
  String homeAbbrev = "";
  int awayScore = 0;
  int homeScore = 0;
  String statusLine = "";    // e.g. "P2  12:34", "FINAL", "Tue 19:00"
  String gameDate = "";
  String errorMsg = "";
};

NhlGame currentGame;
unsigned long lastPollMs = 0;
unsigned long lastClockUpdateMs = 0;
bool needsFullRedraw = true;
bool needsPartialUpdate = false;
String lastMatchup = "";
String lastState = "";
String lastClockStr = "";

// =============================================================================
// Time Helpers
// =============================================================================
time_t utcTmToEpoch(struct tm *t) {
  int y = t->tm_year + 1900;
  int m = t->tm_mon + 1;
  int d = t->tm_mday;
  if (m <= 2) {
    y -= 1;
    m += 12;
  }
  long days = 365L * y + y / 4 - y / 100 + y / 400 + (153L * m - 457) / 5 + d - 719469;
  return (time_t)days * 86400L + t->tm_hour * 3600L + t->tm_min * 60L + t->tm_sec;
}

String formatDayOfWeek(time_t epoch) {
  static const char *DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  struct tm t;
  localtime_r(&epoch, &t);
  return String(DAYS[t.tm_wday % 7]);
}

String formatClock(time_t epoch) {
  struct tm t;
  localtime_r(&epoch, &t);
  char buf[16];
  snprintf(buf, sizeof(buf), "%02d:%02d", t.tm_hour, t.tm_min);
  return String(buf);
}

String formatIsoUtcToLocal(const String &iso) {
  if (iso.length() < 19) return "";
  struct tm t = {};
  t.tm_year = iso.substring(0, 4).toInt() - 1900;
  t.tm_mon  = iso.substring(5, 7).toInt() - 1;
  t.tm_mday = iso.substring(8, 10).toInt();
  t.tm_hour = iso.substring(11, 13).toInt();
  t.tm_min  = iso.substring(14, 16).toInt();
  t.tm_sec  = iso.substring(17, 19).toInt();
  time_t ep = utcTmToEpoch(&t);
  return formatDayOfWeek(ep) + " " + formatClock(ep);
}

void drawStatusScreen(const String &line1, const String &line2 = "") {
  gfx->fillScreen(COL_BG);
  gfx->fillRoundRect(48, 120, 704, 240, 20, COL_SURFACE);
  gfx->drawRoundRect(48, 120, 704, 240, 20, COL_BORDER);
  gfx->fillRoundRect(48, 120, 10, 240, 5, TEAM_PRIMARY_COLOR);

  gfx->setTextColor(COL_TEXT);
  gfx->setTextSize(4);
  gfx->setCursor(84, 165);
  gfx->println(line1);
  if (line2.length() > 0) {
    gfx->setTextColor(COL_MUTED);
    gfx->setTextSize(2);
    gfx->setCursor(84, 225);
    gfx->println(line2);
  }
}

// =============================================================================
// Wi-Fi & NTP
// =============================================================================
void connectWiFi() {
  WiFi.setHostname(DEVICE_HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(DEVICE_HOSTNAME);
  esp_netif_t *staNetif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  if (staNetif != nullptr) {
    esp_netif_set_hostname(staNetif, DEVICE_HOSTNAME);
  }
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  drawStatusScreen("Connecting Wi-Fi...", String(WIFI_SSID) + " (" + DEVICE_HOSTNAME + ")");

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    WiFi.setSleep(false);
    MDNS.begin(DEVICE_HOSTNAME);
    Serial.printf("Connected! IP: %s, Hostname: %s\n",
                  WiFi.localIP().toString().c_str(), DEVICE_HOSTNAME);
  } else {
    drawStatusScreen("Wi-Fi Failed", "Check WIFI_SSID / WIFI_PASSWORD in config.h");
  }
}

void syncTime() {
  configTzTime(TZ_INFO, "time.google.com", NTP_SERVER, "time.nist.gov");
  drawStatusScreen("Syncing clock...", NTP_SERVER);
  struct tm timeinfo;
  for (int i = 0; i < 15; i++) {
    if (getLocalTime(&timeinfo, 500)) return;
  }
}

// =============================================================================
// NHL Public Web API Fetcher
// =============================================================================
void fetchTeamScore() {
  if (WiFi.status() != WL_CONNECTED) {
    currentGame.errorMsg = "Wi-Fi disconnected";
    needsFullRedraw = true;
    return;
  }

  // 1. Check live/today's scoreboard first (includes period & clock)
  bool foundToday = false;
  {
    WiFiClientSecure client1;
    client1.setInsecure();
    HTTPClient http1;
    http1.setReuse(false);
    http1.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http1.setTimeout(10000);

    if (http1.begin(client1, "https://api-web.nhle.com/v1/score/now")) {
      http1.addHeader("Accept-Encoding", "identity");
      int code = http1.GET();
      if (code == HTTP_CODE_OK) {
        String body = http1.getString();
        JsonDocument filter;
        filter["games"][0]["gameState"] = true;
        filter["games"][0]["gameDate"] = true;
        filter["games"][0]["startTimeUTC"] = true;
        filter["games"][0]["awayTeam"]["abbrev"] = true;
        filter["games"][0]["awayTeam"]["score"] = true;
        filter["games"][0]["homeTeam"]["abbrev"] = true;
        filter["games"][0]["homeTeam"]["score"] = true;
        filter["games"][0]["periodDescriptor"]["number"] = true;
        filter["games"][0]["periodDescriptor"]["periodType"] = true;
        filter["games"][0]["clock"]["timeRemaining"] = true;
        filter["games"][0]["clock"]["inIntermission"] = true;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
        if (!err) {
          for (JsonObject g : doc["games"].as<JsonArray>()) {
            String away = g["awayTeam"]["abbrev"] | "";
            String home = g["homeTeam"]["abbrev"] | "";
            if (away == TEAM_ABBREV || home == TEAM_ABBREV) {
              currentGame.valid = true;
              currentGame.errorMsg = "";
              currentGame.awayAbbrev = away;
              currentGame.homeAbbrev = home;
              currentGame.awayScore = g["awayTeam"]["score"] | 0;
              currentGame.homeScore = g["homeTeam"]["score"] | 0;
              currentGame.gameState = g["gameState"] | "";
              currentGame.gameDate = g["gameDate"] | "";
              currentGame.isLive = (currentGame.gameState == "LIVE" || currentGame.gameState == "CRIT");

              if (currentGame.isLive) {
                int per = g["periodDescriptor"]["number"] | 1;
                String pType = g["periodDescriptor"]["periodType"] | "REG";
                String rem = g["clock"]["timeRemaining"] | "";
                bool inter = g["clock"]["inIntermission"] | false;
                String pLabel = (pType == "OT") ? "OT" : (pType == "SO" ? "SO" : ("P" + String(per)));
                currentGame.statusLine = inter ? (pLabel + " INT") : (pLabel + "  " + rem);
              } else if (currentGame.gameState == "FINAL" || currentGame.gameState == "OFF") {
                String pType = g["periodDescriptor"]["periodType"] | "REG";
                currentGame.statusLine = (pType == "REG") ? "FINAL" : ("FINAL / " + pType);
              } else {
                currentGame.statusLine = formatIsoUtcToLocal(g["startTimeUTC"] | "");
              }
              foundToday = true;
              break;
            }
          }
        }
      }
      http1.end();
    }
  }

  // 2. If team doesn't play today, fetch current week schedule
  if (!foundToday) {
    WiFiClientSecure client2;
    client2.setInsecure();
    HTTPClient http2;
    http2.setReuse(false);
    http2.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    http2.setTimeout(10000);

    String url = String("https://api-web.nhle.com/v1/club-schedule/") + TEAM_ABBREV + "/week/now";
    if (http2.begin(client2, url)) {
      http2.addHeader("Accept-Encoding", "identity");
      int code = http2.GET();
      if (code == HTTP_CODE_OK) {
        String body = http2.getString();
        JsonDocument filter;
        filter["games"][0]["gameState"] = true;
        filter["games"][0]["gameDate"] = true;
        filter["games"][0]["startTimeUTC"] = true;
        filter["games"][0]["awayTeam"]["abbrev"] = true;
        filter["games"][0]["awayTeam"]["score"] = true;
        filter["games"][0]["homeTeam"]["abbrev"] = true;
        filter["games"][0]["homeTeam"]["score"] = true;
        filter["games"][0]["periodDescriptor"]["periodType"] = true;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
        if (!err) {
          JsonArray arr = doc["games"].as<JsonArray>();
          JsonObject chosen;
          for (JsonObject g : arr) {
            String st = g["gameState"] | "";
            chosen = g;
            if (st == "LIVE" || st == "CRIT" || st == "FUT" || st == "PRE") {
              break;
            }
          }
          if (!chosen.isNull()) {
            currentGame.valid = true;
            currentGame.errorMsg = "";
            currentGame.awayAbbrev = chosen["awayTeam"]["abbrev"] | "";
            currentGame.homeAbbrev = chosen["homeTeam"]["abbrev"] | "";
            currentGame.awayScore = chosen["awayTeam"]["score"] | 0;
            currentGame.homeScore = chosen["homeTeam"]["score"] | 0;
            currentGame.gameState = chosen["gameState"] | "";
            currentGame.gameDate = chosen["gameDate"] | "";
            currentGame.isLive = (currentGame.gameState == "LIVE" || currentGame.gameState == "CRIT");
            if (currentGame.gameState == "FINAL" || currentGame.gameState == "OFF") {
              String pType = chosen["periodDescriptor"]["periodType"] | "REG";
              currentGame.statusLine = (pType == "REG") ? "FINAL" : ("FINAL / " + pType);
            } else {
              currentGame.statusLine = formatIsoUtcToLocal(chosen["startTimeUTC"] | "");
            }
          } else {
            currentGame.valid = false;
            currentGame.errorMsg = String("No ") + TEAM_ABBREV + " games this week";
          }
        }
      } else {
        currentGame.errorMsg = "NHL API HTTP " + String(code);
      }
      http2.end();
    }
  }

  lastPollMs = millis();
  String matchup = currentGame.awayAbbrev + "@" + currentGame.homeAbbrev;
  if (matchup != lastMatchup || currentGame.gameState != lastState) {
    lastMatchup = matchup;
    lastState = currentGame.gameState;
    needsFullRedraw = true;
  } else {
    needsPartialUpdate = true;
  }
}

// =============================================================================
// Scoreboard Rendering (800x480)
// =============================================================================
bool drawTeamLogo(const String &abbrev, int x, int y) {
  static uint16_t teamLogoBuf[96 * 96];
  if (!LittleFS.begin(true)) return false;
  String path = "/logos/" + abbrev + ".bin";
  if (!LittleFS.exists(path)) return false;
  File f = LittleFS.open(path, FILE_READ);
  if (!f) return false;
  size_t need = sizeof(teamLogoBuf);
  size_t got = f.read((uint8_t *)teamLogoBuf, need);
  f.close();
  if (got != need) return false;
  gfx->draw16bitRGBBitmap(x, y, teamLogoBuf, 96, 96);
  return true;
}

void drawDynamicFields() {
  if (!currentGame.valid) return;

  gfx->fillRect(100, 106, 600, 48, COL_SURFACE);
  uint16_t badgeCol = currentGame.isLive ? COL_RED :
                      ((currentGame.gameState == "FINAL" || currentGame.gameState == "OFF") ? TEAM_PRIMARY_COLOR : COL_ACCENT);
  String badgeText = currentGame.isLive ? ("LIVE  " + currentGame.statusLine) : currentGame.statusLine;
  int bw = badgeText.length() * 18 + 36;
  if (bw < 180) bw = 180;
  if (bw > 560) bw = 560;
  int bx = (gfx->width() - bw) / 2;
  gfx->fillRoundRect(bx, 108, bw, 44, 12, badgeCol);
  gfx->setTextSize(3);
  gfx->setTextColor(COL_WHITE, badgeCol);
  gfx->setCursor(bx + (bw - (int)badgeText.length() * 18) / 2, 118);
  gfx->print(badgeText);

  if (currentGame.gameState != "FUT" && currentGame.gameState != "PRE") {
    uint16_t awayCol = (currentGame.awayAbbrev == TEAM_ABBREV) ? TEAM_ACCENT_COLOR : COL_TEXT;
    uint16_t homeCol = (currentGame.homeAbbrev == TEAM_ABBREV) ? TEAM_ACCENT_COLOR : COL_TEXT;

    gfx->fillRect(90, 266, 140, 72, COL_SURFACE);
    gfx->setTextSize(8);
    gfx->setTextColor(awayCol, COL_SURFACE);
    String as = String(currentGame.awayScore);
    gfx->setCursor(155 - (as.length() * 24), 270);
    gfx->print(as);

    gfx->fillRect(570, 266, 140, 72, COL_SURFACE);
    gfx->setTextColor(homeCol, COL_SURFACE);
    String hs = String(currentGame.homeScore);
    gfx->setCursor(640 - (hs.length() * 24), 270);
    gfx->print(hs);
  }
}

void drawScoreboardUI(time_t now, bool fullRedraw) {
  String clockStr = formatClock(now);

  if (fullRedraw) {
    gfx->fillScreen(COL_BG);
    lastClockStr = "";

    // Top Header Bar with team primary color accent
    gfx->fillRect(0, 0, gfx->width(), 62, COL_SURFACE);
    gfx->fillRect(0, 62, gfx->width(), 3, TEAM_PRIMARY_COLOR);

    // Centered team title
    String title = String(TEAM_NAME);
    gfx->setTextSize(3);
    gfx->setTextColor(COL_TEXT, COL_SURFACE);
    gfx->setCursor((gfx->width() - ((int)title.length() * 18)) / 2, 19);
    gfx->print(title);

    // Main Scoreboard Card
    gfx->fillRoundRect(24, 86, 752, 354, 18, COL_SURFACE);
    gfx->drawRoundRect(24, 86, 752, 354, 18, COL_BORDER);
    gfx->fillRoundRect(24, 86, 10, 354, 5, TEAM_PRIMARY_COLOR);

    if (!currentGame.valid) {
      gfx->setTextColor(COL_MUTED, COL_SURFACE);
      gfx->setTextSize(3);
      gfx->setCursor(64, 225);
      gfx->print(currentGame.errorMsg.length() > 0 ? currentGame.errorMsg : "Loading NHL score...");
    } else {
      // Away team logo (left)
      uint16_t awayCol = (currentGame.awayAbbrev == TEAM_ABBREV) ? TEAM_ACCENT_COLOR : COL_TEXT;
      if (!drawTeamLogo(currentGame.awayAbbrev, 108, 162)) {
        gfx->setTextSize(5);
        gfx->setTextColor(awayCol, COL_SURFACE);
        gfx->setCursor(110, 184);
        gfx->print(currentGame.awayAbbrev);
      }

      // Home team logo (right)
      uint16_t homeCol = (currentGame.homeAbbrev == TEAM_ABBREV) ? TEAM_ACCENT_COLOR : COL_TEXT;
      if (!drawTeamLogo(currentGame.homeAbbrev, 594, 162)) {
        gfx->setTextSize(5);
        gfx->setTextColor(homeCol, COL_SURFACE);
        gfx->setCursor(595, 184);
        gfx->print(currentGame.homeAbbrev);
      }

      // Center "@"
      gfx->setTextSize(4);
      gfx->setTextColor(COL_MUTED, COL_SURFACE);
      gfx->setCursor(388, 194);
      gfx->print("@");

      if (currentGame.gameState == "FUT" || currentGame.gameState == "PRE") {
        gfx->setTextSize(4);
        gfx->setTextColor(COL_MUTED, COL_SURFACE);
        gfx->setCursor(280, 286);
        gfx->print("SCHEDULED");
      } else {
        gfx->setTextSize(8);
        gfx->setTextColor(COL_MUTED, COL_SURFACE);
        gfx->setCursor(376, 270);
        gfx->print("-");
      }

      drawDynamicFields();

      // Game date footer
      gfx->setTextSize(2);
      gfx->setTextColor(COL_MUTED, COL_SURFACE);
      String foot = currentGame.gameDate + (currentGame.isLive ? "  |  Auto-updating every 30s" : "");
      gfx->setCursor((gfx->width() - (int)foot.length() * 12) / 2, 384);
      gfx->print(foot);
    }
  }

  // Blink-free clock update
  if (clockStr != lastClockStr) {
    lastClockStr = clockStr;
    gfx->setTextColor(COL_TEXT, COL_SURFACE);
    gfx->setTextSize(4);
    gfx->setCursor(24, 15);
    while (clockStr.length() < 5) clockStr += ' ';
    gfx->print(clockStr);
  }
}

// =============================================================================
// Setup & Loop
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(300);

  initCH422G();
  gfx->begin();
  gfx->fillScreen(COL_BG);

  connectWiFi();
  if (WiFi.status() == WL_CONNECTED) {
    syncTime();
    drawStatusScreen("Loading NHL Score...", String(TEAM_NAME) + " (" + TEAM_ABBREV + ")");
    fetchTeamScore();
  }
}

void loop() {
  unsigned long nowMs = millis();

  if (WiFi.status() != WL_CONNECTED) {
    connectWiFi();
    delay(1000);
    return;
  }

  unsigned long pollInterval = currentGame.isLive ? LIVE_POLL_INTERVAL_MS : IDLE_POLL_INTERVAL_MS;
  if (nowMs - lastPollMs >= pollInterval) {
    fetchTeamScore();
  }

  time_t now = time(nullptr);
  if (needsFullRedraw) {
    needsFullRedraw = false;
    needsPartialUpdate = false;
    lastClockUpdateMs = nowMs;
    drawScoreboardUI(now, true);
  } else if (needsPartialUpdate) {
    needsPartialUpdate = false;
    drawDynamicFields();
  } else if (nowMs - lastClockUpdateMs >= 1000) {
    lastClockUpdateMs = nowMs;
    drawScoreboardUI(now, false);
  }

  delay(20);
}
