#pragma once

#include <cstdint>

// One-byte breadcrumb naming the clock-wallpaper fast-path stage in flight. The
// marker lives in RTC_NOINIT (defined in src/main.cpp alongside the other
// clockWallpaper* RTC fields) so it survives both deep sleep and a TWDT panic
// reset, letting getPanicInfo() name the stalled stage in /crash_report.txt.
// Declared here so both src/main.cpp (which writes it) and lib/hal/HalSystem.cpp
// (which reads it) share one definition.
enum class ClockWallpaperStage : uint8_t {
  NONE = 0,  // cleared right before deep sleep — no stage in flight
  TIME,      // clock read
  WIFI,      // hourly WiFi association + SNTP + radio teardown
  PAINT,     // display bring-up + frame baseline + panel paint / waitBusy
  SD,        // SD probe + BMP open/parse/read (SdFat under portMAX_DELAY)
  SLEEP,     // bounded power-button release / about to sleep
};

// Defined with RTC_NOINIT_ATTR in src/main.cpp; the section placement comes from
// that definition, so the extern declaration carries no attribute. Only
// meaningful when clockWallpaperRtcMagic == CLOCK_WALLPAPER_RTC_MAGIC
// (RTC_NOINIT is garbage on cold boot).
extern ClockWallpaperStage clockWallpaperStageRtc;

// Maps a stage breadcrumb to a short diagnostic label for the crash report.
// Not user-facing UI (no tr()); a pure switch with no SDK/Arduino deps, so it is
// host-compilable and unit-testable. NONE reports "no stage in flight" so a
// non-litclock panic is not misattributed; the default covers RTC_NOINIT garbage
// read without a valid magic word.
inline const char* clockWallpaperStageLabel(ClockWallpaperStage stage) {
  switch (stage) {
    case ClockWallpaperStage::NONE:
      return "no stage in flight";
    case ClockWallpaperStage::TIME:
      return "TIME (clock read)";
    case ClockWallpaperStage::WIFI:
      return "WIFI (association + SNTP + radio teardown)";
    case ClockWallpaperStage::PAINT:
      return "DISPLAY (bring-up + paint / waitBusy)";
    case ClockWallpaperStage::SD:
      return "SD (probe + BMP open/parse/read)";
    case ClockWallpaperStage::SLEEP:
      return "SLEEP (power-button release / about to sleep)";
  }
  return "unknown stage";
}
