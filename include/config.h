#pragma once

// =============================================================================
// Wi-Fi & Network Configuration
// =============================================================================
#define WIFI_SSID        "YOUR_WIFI_SSID"
#define WIFI_PASSWORD    "YOUR_WIFI_PASSWORD"
#define DEVICE_HOSTNAME  "nhl-scoreboard"

// =============================================================================
// NHL Team Configuration
// =============================================================================
// 3-letter NHL team abbreviation (e.g. DAL, COL, EDM, NYR, BOS, TOR, VGK, etc.)
#define TEAM_ABBREV        "DAL"
#define TEAM_NAME          "DALLAS STARS"

// Team theme colors in RGB565 format:
//   Dallas Stars Victory Green (#006847): 0x0348  / Accent: 0x2668
//   Colorado Avalanche Burgundy (#6F263D): 0x6927 / Accent: 0x2394
//   Boston Bruins Gold (#FFB81C):          0xFDC3 / Accent: 0xFFE0
//   Toronto Maple Leafs Blue (#00205B):    0x010B / Accent: 0x1A9F
//   NY Rangers Blue (#0038A8):             0x01D5 / Accent: 0xF800
#define TEAM_PRIMARY_COLOR 0x0348
#define TEAM_ACCENT_COLOR  0x2668

// =============================================================================
// Polling Intervals (milliseconds)
// =============================================================================
#define LIVE_POLL_INTERVAL_MS 30000UL  // 30 seconds while game is live
#define IDLE_POLL_INTERVAL_MS 300000UL // 5 minutes when not live

// =============================================================================
// Time & Timezone (POSIX TZ format)
// =============================================================================
// Examples:
//   US Central:  "CST6CDT,M3.2.0,M11.1.0"
//   US Eastern:  "EST5EDT,M3.2.0,M11.1.0"
//   US Mountain: "MST7MDT,M3.2.0,M11.1.0"
//   US Pacific:  "PST8PDT,M3.2.0,M11.1.0"
#define NTP_SERVER "pool.ntp.org"
#define TZ_INFO    "CST6CDT,M3.2.0,M11.1.0"

// =============================================================================
// Display Settings (Waveshare ESP32-S3-Touch-LCD-4.3B, 800x480 RGB)
// =============================================================================
#define SCREEN_ROTATION 0 // 0 = landscape (800x480), 2 = landscape flipped
