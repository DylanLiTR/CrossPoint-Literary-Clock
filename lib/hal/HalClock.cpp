#include "HalClock.h"

#include <Logging.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <time.h>

#include "UsDst.h"

HalClock halClock;  // Singleton instance

// Threshold: system time is considered valid if it's past 2024-01-01 00:00:00 UTC.
// Before NTP sync, time() returns seconds since boot (a small value).
static constexpr time_t SYSTEM_TIME_VALID_THRESHOLD = 1704067200;  // 2024-01-01 UTC

static bool isSystemTimeValid() { return time(nullptr) > SYSTEM_TIME_VALID_THRESHOLD; }

void HalClock::begin() {
  _available = _sdkRtc.begin();
  LOG_INF("CLK", _available ? "SDK RTC found" : "RTC not found (will use system time after NTP sync)");
}

bool HalClock::readUtc(Rtc::DateTime& dt) const {
  // Try hardware RTC first (if present)
  if (_available) {
    const unsigned long now = millis();
    if (_lastPollMs != 0 && (now - _lastPollMs) < CLOCK_POLL_MS) {
      dt = _cached;
      return true;
    }

    Rtc::DateTime fresh;
    if (_sdkRtc.now(fresh)) {
      _cached = fresh;
      _hasCachedTime = true;
    }
    if (_hasCachedTime) {
      _lastPollMs = now;
      dt = _cached;
      return true;
    }
  }

  // Fall back to ESP32 system time (set by NTP, persists across deep sleep)
  if (isSystemTimeValid()) {
    time_t now = time(nullptr);
    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);
    dt.year = static_cast<uint16_t>(timeinfo.tm_year + 1900);
    dt.month = static_cast<uint8_t>(timeinfo.tm_mon + 1);
    dt.day = static_cast<uint8_t>(timeinfo.tm_mday);
    dt.hour = static_cast<uint8_t>(timeinfo.tm_hour);
    dt.minute = static_cast<uint8_t>(timeinfo.tm_min);
    return true;
  }
  return false;
}

bool HalClock::getTime(uint8_t& hour, uint8_t& minute) const {
  Rtc::DateTime dt;
  if (!readUtc(dt)) return false;
  hour = dt.hour;
  minute = dt.minute;
  return true;
}

uint8_t HalClock::effectiveOffsetQ(uint8_t standardOffsetQ, const bool dstAuto) const {
  // Clamp against corrupted persisted values so display time can't drift outside [-12:00, +14:00].
  if (standardOffsetQ > 104) standardOffsetQ = 104;
  Rtc::DateTime dt;
  if (!dstAuto || !readUtc(dt)) return standardOffsetQ;
  const int offsetMinutes = (static_cast<int>(standardOffsetQ) - 48) * 15;
  const int dst = usdst::dstMinutes(dt.year, dt.month, dt.day, dt.hour * 60 + dt.minute, offsetMinutes);
  return static_cast<uint8_t>(standardOffsetQ + dst / 15);
}

bool HalClock::getLocalTime(const uint8_t standardOffsetQ, const bool dstAuto, uint8_t& hour, uint8_t& minute) const {
  Rtc::DateTime dt;
  if (!readUtc(dt)) return false;

  const int offsetMinutes = (static_cast<int>(effectiveOffsetQ(standardOffsetQ, dstAuto)) - 48) * 15;
  int totalMinutes = dt.hour * 60 + dt.minute + offsetMinutes;
  totalMinutes = ((totalMinutes % 1440) + 1440) % 1440;

  hour = static_cast<uint8_t>(totalMinutes / 60);
  minute = static_cast<uint8_t>(totalMinutes % 60);
  return true;
}

void HalClock::formatUtcOffset(char* buf, size_t bufSize, uint8_t offsetQ) {
  if (offsetQ > 104) offsetQ = 48;
  const int totalMinutes = (static_cast<int>(offsetQ) - 48) * 15;
  const int absMinutes = totalMinutes < 0 ? -totalMinutes : totalMinutes;
  snprintf(buf, bufSize, "UTC%c%d:%02d", totalMinutes < 0 ? '-' : '+', absMinutes / 60, absMinutes % 60);
}

bool HalClock::getSecond(uint8_t& second) const {
  if (_available) {
    Rtc::DateTime dt;
    if (!_sdkRtc.now(dt)) return false;
    second = dt.second;
    return true;
  }
  // Fall back to system time
  if (isSystemTimeValid()) {
    time_t now = time(nullptr);
    struct tm timeinfo;
    gmtime_r(&now, &timeinfo);
    second = static_cast<uint8_t>(timeinfo.tm_sec);
    return true;
  }
  return false;
}

bool HalClock::formatTime(char* buf, size_t bufSize, uint8_t utcOffsetQuarterHoursBiased, bool dstAuto,
                          bool use12Hour) const {
  if (bufSize < (use12Hour ? 9u : 6u)) return false;
  uint8_t hour24, min;
  if (!getLocalTime(utcOffsetQuarterHoursBiased, dstAuto, hour24, min)) return false;

  if (use12Hour) {
    const bool pm = hour24 >= 12;
    int hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;
    snprintf(buf, bufSize, "%d:%02d %s", hour12, min, pm ? "PM" : "AM");
  } else {
    snprintf(buf, bufSize, "%02d:%02d", hour24, min);
  }
  return true;
}

bool HalClock::syncFromNTP() {
  if (WiFi.status() != WL_CONNECTED) {
    LOG_ERR("CLK", "WiFi not connected, cannot sync NTP");
    return false;
  }

  LOG_INF("CLK", "Starting NTP sync...");
  configTzTime("UTC0", "pool.ntp.org", "time.nist.gov");

  // Wait for SNTP sync to complete (up to 5 seconds)
  constexpr int maxAttempts = 50;
  for (int i = 0; i < maxAttempts; i++) {
    if (sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
      time_t now = time(nullptr);
      struct tm timeinfo;
      gmtime_r(&now, &timeinfo);

      LOG_INF("CLK", "NTP sync: system time set to %04d-%02d-%02d %02d:%02d:%02d UTC", timeinfo.tm_year + 1900,
              timeinfo.tm_mon + 1, timeinfo.tm_mday, timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);

      // Also update hardware RTC if present
      if (_available) {
        Rtc::DateTime dt;
        dt.year = static_cast<uint16_t>(timeinfo.tm_year + 1900);
        dt.month = static_cast<uint8_t>(timeinfo.tm_mon + 1);
        dt.day = static_cast<uint8_t>(timeinfo.tm_mday);
        dt.hour = static_cast<uint8_t>(timeinfo.tm_hour);
        dt.minute = static_cast<uint8_t>(timeinfo.tm_min);
        dt.second = static_cast<uint8_t>(timeinfo.tm_sec);
        dt.weekday = static_cast<uint8_t>(timeinfo.tm_wday);
        _sdkRtc.set(dt);
        _lastPollMs = 0;
        _cached = dt;
        _hasCachedTime = true;
      }
      return true;
    }
    delay(100);
  }

  LOG_ERR("CLK", "NTP sync timed out");
  return false;
}
