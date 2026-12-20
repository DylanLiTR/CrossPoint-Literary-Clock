#pragma once

#include <Arduino.h>
#include <Rtc.h>

class HalClock;
extern HalClock halClock;  // Singleton

class HalClock {
  bool _available = false;
  mutable Rtc _sdkRtc;
  mutable Rtc::DateTime _cached;
  mutable bool _hasCachedTime = false;
  mutable unsigned long _lastPollMs = 0;

  static constexpr unsigned long CLOCK_POLL_MS = 10000;  // 10 seconds

  bool readUtc(Rtc::DateTime& dt) const;

 public:
  // Call after BoardConfig has selected the active device.
  void begin();

  // True if an RTC is present on this device
  bool isAvailable() const { return _available; }

  // Get current hour (0-23) and minute (0-59).
  // Returns false if RTC is not available.
  bool getTime(uint8_t& hour, uint8_t& minute) const;

  // Biased quarter-hour offset in effect now: the standard offset, plus US daylight saving if dstAuto.
  uint8_t effectiveOffsetQ(uint8_t standardOffsetQ, bool dstAuto) const;

  // Local hour and minute for a standard offset.
  bool getLocalTime(uint8_t standardOffsetQ, bool dstAuto, uint8_t& hour, uint8_t& minute) const;

  // Writes "UTC-8:00" for a biased quarter-hour offset.
  static void formatUtcOffset(char* buf, size_t bufSize, uint8_t offsetQ);

  // Get current second (0-59) directly from the RTC (no caching).
  // Returns false if RTC is not available.
  bool getSecond(uint8_t& second) const;

  // Format time into a caller-provided buffer.
  // 24h mode produces "HH:MM" (needs >=6 bytes); 12h mode produces "H:MM AM"/"HH:MM PM" (needs >=9 bytes).
  // utcOffsetQuarterHoursBiased: biased quarter-hour offset (48 = UTC+0, 0 = UTC-12, 104 = UTC+14).
  // use12Hour: when true, format as 12-hour clock with AM/PM suffix.
  // Returns false if RTC is not available.
  bool formatTime(char* buf, size_t bufSize, uint8_t utcOffsetQuarterHoursBiased, bool dstAuto, bool use12Hour) const;

  // Sync the RTC from an NTP server. Requires WiFi to be connected.
  // Blocks for up to ~5s while waiting for SNTP response.
  // Returns true if the RTC was successfully updated.
  //
  // Debouncing (skip if already synced once) is enforced by the caller, not here,
  // so the HAL stays free of any app-layer settings dependency.
  bool syncFromNTP();
};
