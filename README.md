# ESP32-S3 NHL Live Scoreboard

Live NHL scoreboard firmware for the **Waveshare ESP32-S3-Touch-LCD-4.3B** (800×480 RGB LCD) using the public NHL Web API and onboard LittleFS storage for all 32 NHL team logos.

## Features
- **Configurable NHL Team & Colors:** Change `TEAM_ABBREV`, `TEAM_NAME`, `TEAM_PRIMARY_COLOR`, and `TEAM_ACCENT_COLOR` in `include/config.h` to follow any of the 32 NHL teams.
- **All 32 NHL Team Logos Included:** Pre-converted `96×96` RGB565 logos in `data/logos/` stored in LittleFS.
- **Live Score & Period Clock:** Auto-updates every 30 seconds while a game is live (and every 5 minutes when idle) with blink-free partial screen updates.
- **Automatic Off-Day Schedule:** Shows the latest Final score or next scheduled game with local start time when your team isn't playing today.

## Setup

### 1. Configure Wi-Fi & Team
Edit `include/config.h`:
- `WIFI_SSID` / `WIFI_PASSWORD` — your Wi-Fi credentials.
- `DEVICE_HOSTNAME` — network hostname (default `nhl-scoreboard`).
- `TEAM_ABBREV` / `TEAM_NAME` — your NHL team (default `DAL` / `DALLAS STARS`).
- `TEAM_PRIMARY_COLOR` / `TEAM_ACCENT_COLOR` — RGB565 theme colors.
- `TZ_INFO` — your POSIX timezone string (default US Central).

### 2. Upload Logos & Firmware (PlatformIO)
```bash
# 1. Flash all 32 NHL team logos to LittleFS
pio run -t uploadfs

# 2. Build and flash the firmware
pio run -t upload
```
