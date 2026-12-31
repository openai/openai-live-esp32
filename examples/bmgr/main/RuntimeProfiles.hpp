#pragma once

struct LiveWifiProfile {
  char ssid[33];
  char password[65];
};
constexpr unsigned LIVE_WIFI_PROFILE_COUNT = 1;
extern LiveWifiProfile LIVE_WIFI_PROFILES[LIVE_WIFI_PROFILE_COUNT];
