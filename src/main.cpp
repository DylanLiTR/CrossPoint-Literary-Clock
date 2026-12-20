#include <Arduino.h>
#include <Bitmap.h>
#include <BoardConfig.h>
#include <ClockWallpaperStage.h>
#include <Epub.h>
#include <FontCacheManager.h>
#include <FontDecompressor.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalDisplay.h>
#include <HalGPIO.h>
#include <HalPowerManager.h>
#include <HalStorage.h>
#include <HalSystem.h>
#include <HalTiltSensor.h>
#include <I18n.h>
#include <Logging.h>
#include <SPI.h>
#include <WiFi.h>
#include <builtinFonts/all.h>
#include <esp_sleep.h>

#include <cstring>

#include "CrossPointSettings.h"
#include "CrossPointState.h"
#include "KOReaderCredentialStore.h"
#include "MappedInputManager.h"
#include "OpdsServerStore.h"
#include "RecentBooksStore.h"
#include "SdCardFontSystem.h"
#include "WifiCredentialStore.h"
#include "activities/Activity.h"
#include "activities/ActivityManager.h"
#include "activities/settings/SdFirmwareUpdateActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "images/LoadingIcon.h"
#include "util/ButtonNavigator.h"
#include "util/ScreenshotUtil.h"
#include "util/TaskWatchdog.h"

GfxRenderer renderer(display);
MappedInputManager mappedInputManager(gpio, renderer);
ActivityManager activityManager(renderer, mappedInputManager);
FontDecompressor fontDecompressor;
SdCardFontSystem sdFontSystem;
FontCacheManager fontCacheManager(renderer.getFontMap(), renderer.getSdCardFonts());
static unsigned long allowSleepAt = 0;
// A wake hold must never become an in-app power-button action.  Boot may continue
// while the button is held; swallow the one release that ends that wake gesture.
static bool wakePowerReleasePending = false;

// Fonts
EpdFont notoserif14RegularFont(&notoserif_14_regular);
EpdFont notoserif14BoldFont(&notoserif_14_bold);
EpdFont notoserif14ItalicFont(&notoserif_14_italic);
EpdFont notoserif14BoldItalicFont(&notoserif_14_bolditalic);
EpdFontFamily notoserif14FontFamily(&notoserif14RegularFont, &notoserif14BoldFont, &notoserif14ItalicFont,
                                    &notoserif14BoldItalicFont);
#ifndef OMIT_FONTS
EpdFont notoserif12RegularFont(&notoserif_12_regular);
EpdFont notoserif12BoldFont(&notoserif_12_bold);
EpdFont notoserif12ItalicFont(&notoserif_12_italic);
EpdFont notoserif12BoldItalicFont(&notoserif_12_bolditalic);
EpdFontFamily notoserif12FontFamily(&notoserif12RegularFont, &notoserif12BoldFont, &notoserif12ItalicFont,
                                    &notoserif12BoldItalicFont);
EpdFont notoserif16RegularFont(&notoserif_16_regular);
EpdFont notoserif16BoldFont(&notoserif_16_bold);
EpdFont notoserif16ItalicFont(&notoserif_16_italic);
EpdFont notoserif16BoldItalicFont(&notoserif_16_bolditalic);
EpdFontFamily notoserif16FontFamily(&notoserif16RegularFont, &notoserif16BoldFont, &notoserif16ItalicFont,
                                    &notoserif16BoldItalicFont);
EpdFont notoserif18RegularFont(&notoserif_18_regular);
EpdFont notoserif18BoldFont(&notoserif_18_bold);
EpdFont notoserif18ItalicFont(&notoserif_18_italic);
EpdFont notoserif18BoldItalicFont(&notoserif_18_bolditalic);
EpdFontFamily notoserif18FontFamily(&notoserif18RegularFont, &notoserif18BoldFont, &notoserif18ItalicFont,
                                    &notoserif18BoldItalicFont);

EpdFont notosans12RegularFont(&notosans_12_regular);
EpdFont notosans12BoldFont(&notosans_12_bold);
EpdFont notosans12ItalicFont(&notosans_12_italic);
EpdFont notosans12BoldItalicFont(&notosans_12_bolditalic);
EpdFontFamily notosans12FontFamily(&notosans12RegularFont, &notosans12BoldFont, &notosans12ItalicFont,
                                   &notosans12BoldItalicFont);
EpdFont notosans14RegularFont(&notosans_14_regular);
EpdFont notosans14BoldFont(&notosans_14_bold);
EpdFont notosans14ItalicFont(&notosans_14_italic);
EpdFont notosans14BoldItalicFont(&notosans_14_bolditalic);
EpdFontFamily notosans14FontFamily(&notosans14RegularFont, &notosans14BoldFont, &notosans14ItalicFont,
                                   &notosans14BoldItalicFont);
EpdFont notosans16RegularFont(&notosans_16_regular);
EpdFont notosans16BoldFont(&notosans_16_bold);
EpdFont notosans16ItalicFont(&notosans_16_italic);
EpdFont notosans16BoldItalicFont(&notosans_16_bolditalic);
EpdFontFamily notosans16FontFamily(&notosans16RegularFont, &notosans16BoldFont, &notosans16ItalicFont,
                                   &notosans16BoldItalicFont);
EpdFont notosans18RegularFont(&notosans_18_regular);
EpdFont notosans18BoldFont(&notosans_18_bold);
EpdFont notosans18ItalicFont(&notosans_18_italic);
EpdFont notosans18BoldItalicFont(&notosans_18_bolditalic);
EpdFontFamily notosans18FontFamily(&notosans18RegularFont, &notosans18BoldFont, &notosans18ItalicFont,
                                   &notosans18BoldItalicFont);

#endif  // OMIT_FONTS

EpdFont smallFont(&notosans_8_regular);
EpdFontFamily smallFontFamily(&smallFont);

EpdFont ui10RegularFont(&ubuntu_10_regular);
EpdFont ui10BoldFont(&ubuntu_10_bold);
EpdFontFamily ui10FontFamily(&ui10RegularFont, &ui10BoldFont);

EpdFont ui12RegularFont(&ubuntu_12_regular);
EpdFont ui12BoldFont(&ubuntu_12_bold);
EpdFontFamily ui12FontFamily(&ui12RegularFont, &ui12BoldFont);

// measurement of power button press duration calibration value
unsigned long t1 = 0;
unsigned long t2 = 0;

// Definitions for SilentRestart.h. RTC_NOINIT survives ESP.restart() but not power loss.
RTC_NOINIT_ATTR uint32_t silentRebootMagic;
RTC_NOINIT_ATTR uint32_t silentRebootTarget;
constexpr uint32_t SILENT_REBOOT_MAGIC = 0xC1EAB007;
constexpr uint32_t SILENT_REBOOT_TARGET_HOME = 0;
constexpr uint32_t SILENT_REBOOT_TARGET_READER = 1;

// Clock-wallpaper state kept in RTC memory so per-minute wakes cost zero flash
// writes. RTC_NOINIT survives deep sleep (which is all we need — the exact
// variant last shown does not need to survive a hard power loss). A magic word
// validates the block on cold boot, where RTC_NOINIT is uninitialized garbage.
constexpr uint32_t CLOCK_WALLPAPER_RTC_MAGIC = 0xC10CC1A0;
RTC_NOINIT_ATTR uint32_t clockWallpaperRtcMagic;
RTC_NOINIT_ATTR uint8_t clockWallpaperCycleIndexRtc;
// Per-minute-slot variant-count cache (0 = "unknown, must rescan"). Keyed by the
// minute-of-day so a slot's count is only scanned from flash once per boot.
RTC_NOINIT_ATTR uint16_t clockWallpaperCachedSlot;  // minute-of-day (0-1439), 0xFFFF = none
RTC_NOINIT_ATTR uint8_t clockWallpaperCachedVariants;
// WiFi/NTP backoff: consecutive failed hourly sync attempts. After a few
// failures the sync is attempted less often to avoid burning the WiFi radio
// every hour when the saved AP is out of range.
RTC_NOINIT_ATTR uint8_t clockWallpaperNtpFailCount;
RTC_NOINIT_ATTR uint8_t clockWallpaperHoursSinceSync;
// One-byte breadcrumb: which fast-path stage is in flight. Guarded by the same
// magic word as the fields above so it is only read as meaningful once the block
// is initialized. Survives a TWDT panic reset, so /crash_report.txt can name the
// stalled stage (enum + extern declared in ClockWallpaperStage.h).
RTC_NOINIT_ATTR ClockWallpaperStage clockWallpaperStageRtc;

// Task Watchdog budget for the clock-wallpaper fast path. Must exceed the
// longest single fed stage (the X3 e-ink waitBusy 30 s cap) with margin; the
// WDT is fed between coarse stages, so it only needs to cover one stage, not
// their sum. constexpr keeps it flash-resident with zero DRAM cost.
static constexpr uint32_t FAST_PATH_WDT_TIMEOUT_MS = 45000;

// How the device is coming back to life, resolved once at boot. Both resume
// flows suppress the splash and leave the panel holding its pre-boot frame; a
// plain boot shows the splash. See setup() for the resolution.
enum class BootResume : uint8_t {
  Splash,          // cold boot, flash, panic, or plain reboot
  Silent,          // heap-defrag ESP.restart() (RTC flag; lost on power loss)
  SplashlessWake,  // wake from deep sleep with the splash suppressed by the SD flag
};

// Latched true once enterDeepSleep() commits to sleeping, before it tears down
// the current activity. WiFi activities call silentRestart() in onExit() to
// clear heap fragmentation on the way out, but deep sleep is a full chip reset
// on wake and already clears the heap, so rebooting here would just power the
// device back up against the user's sleep gesture. Never cleared:
// startDeepSleep() does not return, so a set latch only ends at the wakeup reset.
static bool deepSleepInProgress = false;

void silentRestart() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  silentRebootTarget = SILENT_REBOOT_TARGET_HOME;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=home)");
  // E-ink retains the previous frame until Home's first paint lands (~2-3s).
  // Without an overlay, users don't see the reboot and fire input through to
  // Home. Select on the default selectorIndex=0 then opens the most-recent
  // book, looking like a trampoline back to the reader they just exited.
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  delay(50);
  ESP.restart();
}

void silentRestartToReader() {
  if (deepSleepInProgress) return;  // sleeping supersedes the heap-defrag reboot
  silentRebootTarget = SILENT_REBOOT_TARGET_READER;
  silentRebootMagic = SILENT_REBOOT_MAGIC;
  LOG_DBG("MAIN", "Silent restart (target=reader)");
  GUI.drawPopup(renderer, tr(STR_LOADING_POPUP));
  delay(50);
  ESP.restart();
}

constexpr char SLEEP_FRAME_FILE[] = "/.crosspoint/sleep_frame.bin";

static void saveSleepFrameBuffer() {
  HalFile file;
  if (!Storage.openFileForWrite("SLP", SLEEP_FRAME_FILE, file)) return;
  file.write(renderer.getFrameBuffer(), renderer.getBufferSize());
  file.close();
}

static bool loadSleepFrameBuffer() {
  HalFile file;
  if (!Storage.openFileForRead("SLP", SLEEP_FRAME_FILE, file)) return false;
  const size_t bufferSize = display.getBufferSize();
  const size_t bytesRead = file.read(display.getFrameBuffer(), bufferSize);
  file.close();
  if (bytesRead != bufferSize) {
    Storage.remove(SLEEP_FRAME_FILE);
    return false;
  }
  Storage.remove(SLEEP_FRAME_FILE);
  return true;
}

// Initialize the clock-wallpaper RTC state block on cold boot (RTC_NOINIT holds
// garbage until the magic word is set). No-op once initialized, so it's cheap to
// call on every wake.
static void ensureClockWallpaperRtcState() {
  if (clockWallpaperRtcMagic == CLOCK_WALLPAPER_RTC_MAGIC) return;
  clockWallpaperRtcMagic = CLOCK_WALLPAPER_RTC_MAGIC;
  clockWallpaperCycleIndexRtc = 0;
  clockWallpaperCachedSlot = 0xFFFF;
  clockWallpaperCachedVariants = 0;
  clockWallpaperNtpFailCount = 0;
  clockWallpaperHoursSinceSync = 0;
  clockWallpaperStageRtc = ClockWallpaperStage::NONE;
}

// Fast path for clock wallpaper timer wake: render the next minute's BMP and
// go back to deep sleep without initializing the full activity system, fonts, etc.
// Called early in setup() when the wakeup reason is TimerWake and clock wallpaper
// mode is active. Does not return (enters deep sleep at the end).
[[noreturn]] static void clockWallpaperTimerWakeRender() {
  ensureClockWallpaperRtcState();

  // Arm the Task Watchdog as a hardware backstop for driver-level stalls on this
  // path (SdFat under portMAX_DELAY, WiFi/flash teardown, e-ink waitBusy). It is
  // fed only at coarse stage boundaries below; FAST_PATH_WDT_TIMEOUT_MS exceeds
  // the longest single fed stage so a normal slow refresh never trips it. Arduino
  // already inits the TWDT at boot, so init may return ESP_ERR_INVALID_STATE —
  // reconfigure in that case. On any failure, proceed WITHOUT the backstop rather
  // than aborting (esp_task_wdt_reset below is a no-op when not subscribed).
  esp_task_wdt_config_t cfg{};
  cfg.timeout_ms = FAST_PATH_WDT_TIMEOUT_MS;
  cfg.idle_core_mask = 0;
  cfg.trigger_panic = true;
  esp_err_t err = esp_task_wdt_init(&cfg);
  if (err == ESP_ERR_INVALID_STATE) {
    err = esp_task_wdt_reconfigure(&cfg);
  }
  if (err != ESP_OK) {
    LOG_ERR("CLK", "TWDT init failed: %d", (int)err);
  } else {
    const esp_err_t addErr = esp_task_wdt_add(nullptr);
    if (addErr != ESP_OK) {
      LOG_ERR("CLK", "TWDT add failed: %d", (int)addErr);
    }
  }

  // Read current UTC time and apply timezone offset. Do this BEFORE powering up
  // the display so any hourly WiFi/NTP work happens with the panel controller off.
  clockWallpaperStageRtc = ClockWallpaperStage::TIME;
  uint8_t localHour = 0, localMinute = 0;
  const bool haveTime = halClock.getLocalTime(SETTINGS.clockUtcOffsetQ, SETTINGS.clockDstAuto, localHour, localMinute);

  // Without a valid clock the computed minute is meaningless (localHour/Minute
  // stayed 0), so it must NOT count as an hour boundary — otherwise every wake
  // would trigger the expensive WiFi/NTP attempt. A bootstrap sync is still
  // attempted below, gated by the same backoff counter so it isn't every wake.
  const bool isHourBoundary = haveTime && (localMinute == 0);
  const bool needsTimeBootstrap = !haveTime;

  // Coarse stage boundary: TIME read done, entering WIFI.
  clockWallpaperStageRtc = ClockWallpaperStage::WIFI;
  resetTaskWatchdogIfSubscribed();

  // On the hour: attempt an NTP sync to keep the clock accurate, while the display
  // is still powered off. A failed WiFi association is the single most expensive
  // thing in this path (~5s radio-on), so back off when the AP is unreachable:
  // sync every hour normally, but after repeated failures stretch the interval to
  // every 4h, then every 8h, so a device out of range doesn't burn the radio
  // hourly. Any success resets the backoff.
  if (isHourBoundary || needsTimeBootstrap) {
    clockWallpaperHoursSinceSync++;

    // Backoff interval (hours) as a function of consecutive failures.
    uint8_t syncIntervalHours = 1;
    if (clockWallpaperNtpFailCount >= 5) {
      syncIntervalHours = 8;
    } else if (clockWallpaperNtpFailCount >= 3) {
      syncIntervalHours = 4;
    }

    if (clockWallpaperHoursSinceSync >= syncIntervalHours) {
      WIFI_STORE.loadFromFile();
      const std::string ssid = WIFI_STORE.getLastConnectedSsid();
      bool synced = false;
      if (!ssid.empty()) {
        const auto cred = WIFI_STORE.findCredential(ssid);
        if (cred.has_value()) {
          WiFi.mode(WIFI_STA);
          WiFi.begin(ssid.c_str(), cred->password.c_str());
          const unsigned long t0 = millis();
          while (WiFi.status() != WL_CONNECTED && millis() - t0 < 5000) {
            delay(100);
          }
          if (WiFi.status() == WL_CONNECTED && halClock.syncFromNTP()) {
            synced = true;
            // Re-read time after sync; recompute the minute (hour render is robust
            // to the sync landing a second or two into the new minute).
            halClock.getLocalTime(SETTINGS.clockUtcOffsetQ, SETTINGS.clockDstAuto, localHour, localMinute);
          }
          WiFi.disconnect(true);
          WiFi.mode(WIFI_OFF);
        }
      }

      // Attempt made this hour: reset the hours counter regardless. On success
      // clear the failure streak; on failure grow it (capped) so the interval
      // widens.
      clockWallpaperHoursSinceSync = 0;
      if (synced) {
        clockWallpaperNtpFailCount = 0;
      } else if (clockWallpaperNtpFailCount < 255) {
        clockWallpaperNtpFailCount++;
      }
    }
  }

  // Coarse stage boundary: WIFI done, entering DISPLAY bring-up.
  clockWallpaperStageRtc = ClockWallpaperStage::PAINT;
  resetTaskWatchdogIfSubscribed();

  // Bring up the display and renderer minimally (no fonts, no activity manager).
  display.begin(true);  // seamless = true: no panel clear, no splash
  renderer.begin();

  // For non-hour updates: load the previous frame into the controller's "old"
  // plane so FAST_REFRESH only drives changed pixels (no full-screen flash).
  // On the hour, skip this — FULL_REFRESH clears ghosting regardless.
  if (!isHourBoundary && Storage.exists(SLEEP_FRAME_FILE)) {
    if (loadSleepFrameBuffer()) {
      // Seed the controller's baseline (RED RAM on SSD1677, DTM1 on UC8179)
      // with the just-loaded old frame before we overwrite the framebuffer.
      display.seedPreviousFrame();
    }
  } else {
    // Remove stale frame file on the hour (or if missing, no-op)
    Storage.remove(SLEEP_FRAME_FILE);
  }

  // Entering the SD stage: probe + BMP open/parse/read run under SdFat's
  // portMAX_DELAY mutex, so a hardware stall here is the highest-probability
  // unbounded point. The TWDT (fed at the paint boundary below) backstops it.
  clockWallpaperStageRtc = ClockWallpaperStage::SD;

  // Find the directory containing clock wallpaper BMPs. One probe of the base
  // file also tells us whether this slot has any wallpaper at all.
  const char* dir = "/.sleep-clock";
  char probe[64];
  snprintf(probe, sizeof(probe), "%s/%02d_%02d.bmp", dir, localHour, localMinute);
  bool baseExists = Storage.exists(probe);
  if (!baseExists) {
    dir = "/sleep-clock";
    snprintf(probe, sizeof(probe), "%s/%02d_%02d.bmp", dir, localHour, localMinute);
    baseExists = Storage.exists(probe);
  }

  char path[64];
  bool rendered = false;
  if (baseExists) {
    const uint16_t slot = static_cast<uint16_t>(localHour * 60 + localMinute);

    // Variant count for a given minute-slot never changes between wakes, so cache
    // it in RTC memory and only rescan flash when the slot changes (once per
    // minute-of-day per boot instead of every wake).
    uint8_t variantCount;
    if (clockWallpaperCachedSlot == slot && clockWallpaperCachedVariants > 0) {
      variantCount = clockWallpaperCachedVariants;
    } else {
      variantCount = 1;  // base file exists
      for (uint8_t n = 1; n < 255; n++) {
        snprintf(probe, sizeof(probe), "%s/%02d_%02d_%u.bmp", dir, localHour, localMinute, n);
        if (!Storage.exists(probe)) break;
        variantCount++;
      }
      clockWallpaperCachedSlot = slot;
      clockWallpaperCachedVariants = variantCount;
    }

    // Pick the variant using the RTC-resident cycle index (zero flash writes).
    const uint8_t pick = (variantCount > 1) ? (clockWallpaperCycleIndexRtc % variantCount) : 0;
    if (variantCount > 1) clockWallpaperCycleIndexRtc++;

    if (pick == 0) {
      snprintf(path, sizeof(path), "%s/%02d_%02d.bmp", dir, localHour, localMinute);
    } else {
      snprintf(path, sizeof(path), "%s/%02d_%02d_%u.bmp", dir, localHour, localMinute, pick);
    }

    HalFile file;
    if (Storage.openFileForRead("SLP", path, file)) {
      Bitmap bitmap(file, true);
      if (bitmap.parseHeaders() == BmpReaderError::Ok) {
        // Coarse stage boundary: SD open/parse done, entering the panel paint.
        clockWallpaperStageRtc = ClockWallpaperStage::PAINT;
        resetTaskWatchdogIfSubscribed();
        renderer.clearScreen();
        renderer.drawBitmap(bitmap, 0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
        // On the hour: HALF_REFRESH (the OEM single-pass 0xD7 clean) clears ghosting
        // with ONE flash, unlike FULL_REFRESH's 0xF7 OTP waveform (~3 inversions).
        // On minutes: flash-free differential FAST.
        const auto refreshMode = isHourBoundary ? HalDisplay::HALF_REFRESH : HalDisplay::FAST_REFRESH;
        renderer.displayBuffer(refreshMode);
        rendered = true;
      }
      file.close();
    }
  }

  // Save the current frame for the next wake cycle's differential update
  if (rendered) {
    saveSleepFrameBuffer();
  }

  // Compute seconds until next minute and go back to sleep
  uint8_t second = 0;
  uint32_t sleepSeconds = 60;
  if (halClock.getSecond(second)) {
    sleepSeconds = (second < 60) ? static_cast<uint32_t>(60 - second) : 60;
  }

  // Coarse stage boundary: entering SLEEP. No esp_task_wdt_delete() — deep sleep
  // is a full chip reset on wake and tears the TWDT subscription down with it.
  clockWallpaperStageRtc = ClockWallpaperStage::SLEEP;
  resetTaskWatchdogIfSubscribed();

  display.deepSleep();
  // Clear the breadcrumb: a clean cycle always leaves NONE, so any non-NONE value
  // surviving into a crash report means the device was mid-stage when it reset.
  clockWallpaperStageRtc = ClockWallpaperStage::NONE;
  powerManager.startDeepSleepWithTimer(gpio, sleepSeconds);
}

// Enter deep sleep mode
void enterDeepSleep(bool fromTimeout = false) {
  HalPowerManager::Lock powerLock;  // Ensure we are at normal CPU frequency for sleep preparation
  APP_STATE.lastSleepFromReader = activityManager.isReaderActivity();

  const bool isQuickResumeSleep =
      SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::QUICK_RESUME ||
      (fromTimeout &&
       SETTINGS.quickResumeSleepScreen == CrossPointSettings::QUICK_RESUME_SLEEP_SCREEN::QUICK_RESUME_AFTER_TIMEOUT);
  // Only Quick Resume and clock wallpaper persist a SLEEP_FRAME_FILE the wake
  // path can restore as the controller's differential baseline. For those, skip
  // the boot splash and keep the retained frame on-panel. Every other sleep mode
  // leaves no restorable frame, so it must take the splash path on wake, which
  // clears the panel (HalDisplay::begin -> requestResync); skipping it would
  // ghost the sleep screen through the first FAST_REFRESH paint.
  const bool retainsSleepFrame =
      isQuickResumeSleep || SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CLOCK_WALLPAPER;
  APP_STATE.showBootScreen = !retainsSleepFrame;

  APP_STATE.saveToFile();

  // Commit to sleeping before goToSleep() runs the outgoing activity's onExit():
  // a WiFi activity would otherwise silentRestart() here and reboot instead.
  deepSleepInProgress = true;
  activityManager.goToSleep(fromTimeout);

  if (isQuickResumeSleep) {
    saveSleepFrameBuffer();
  } else if (Storage.exists(SLEEP_FRAME_FILE)) {
    // A stale Quick Resume frame must not replace the selected sleep screen during wake.
    Storage.remove(SLEEP_FRAME_FILE);
  }

  // Tear down WiFi so the modem power domain isn't held alive across deep sleep.
  // Wake from deep sleep is effectively a chip reset, so no state needs to survive.
  if (WiFi.getMode() != WIFI_MODE_NULL) {
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }

  halTiltSensor.deepSleep();
  display.deepSleep();
  LOG_DBG("MAIN", "Entering deep sleep");

  // Clock wallpaper mode: sleep until the next minute boundary, then wake to
  // update the display. Both timer and power-button wake are armed so the user
  // can still wake the device normally. Save the framebuffer so the next wake
  // can seed the controller's "old" plane for a flash-free differential update.
  if (SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CLOCK_WALLPAPER) {
    saveSleepFrameBuffer();
    uint8_t second = 0;
    uint32_t sleepSeconds = 60;
    if (halClock.isAvailable() && halClock.getSecond(second)) {
      sleepSeconds = (second < 60) ? static_cast<uint32_t>(60 - second) : 60;
    }
    powerManager.startDeepSleepWithTimer(gpio, sleepSeconds);
  }

  powerManager.startDeepSleep(gpio);
}

void setupDisplayAndFonts(bool seamless = false) {
  display.begin(seamless);
  renderer.begin();
  activityManager.begin();
  LOG_DBG("MAIN", "Display initialized");

  // Initialize font decompressor for compressed reader fonts
  if (!fontDecompressor.init()) {
    LOG_ERR("MAIN", "Font decompressor init failed");
  }
  fontCacheManager.setFontDecompressor(&fontDecompressor);
  renderer.setFontCacheManager(&fontCacheManager);
  renderer.insertFont(NOTOSERIF_14_FONT_ID, notoserif14FontFamily);
#ifndef OMIT_FONTS
  renderer.insertFont(NOTOSERIF_12_FONT_ID, notoserif12FontFamily);
  renderer.insertFont(NOTOSERIF_16_FONT_ID, notoserif16FontFamily);
  renderer.insertFont(NOTOSERIF_18_FONT_ID, notoserif18FontFamily);

  renderer.insertFont(NOTOSANS_12_FONT_ID, notosans12FontFamily);
  renderer.insertFont(NOTOSANS_14_FONT_ID, notosans14FontFamily);
  renderer.insertFont(NOTOSANS_16_FONT_ID, notosans16FontFamily);
  renderer.insertFont(NOTOSANS_18_FONT_ID, notosans18FontFamily);
#endif  // OMIT_FONTS
  renderer.insertFont(UI_10_FONT_ID, ui10FontFamily);
  renderer.insertFont(UI_12_FONT_ID, ui12FontFamily);
  renderer.insertFont(SMALL_FONT_ID, smallFontFamily);

  // Discover and load SD card fonts
  sdFontSystem.begin(renderer);

  LOG_DBG("MAIN", "Fonts setup");
}

void setup() {
  BoardConfig::holdPowerRails();

  t1 = millis();

  // Detect a clock-wallpaper timer wake before anything else. On a timer wake
  // there is no USB host to enumerate, so skip the 250 ms serial-settle stall —
  // it would otherwise burn ~250 ms of awake time on every minute-wake cycle.
  const bool isTimerWakeBoot = (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER);

#ifdef ENABLE_SERIAL_LOG
  // Earliest possible Serial setup. The 250 ms stall before begin() lets the
  // USB Serial/JTAG peripheral finish power-on and lets the host complete USB
  // enumeration before we touch the CDC state — otherwise cold boot races
  // and the host has to be physically replugged for logs to flow. Warm reboot
  // worked without the delay because USB was already enumerated.
  if (!isTimerWakeBoot) {
    delay(250);
    Serial.begin(115200);
#if LOG_SERIAL_HAS_TX_TIMEOUT
    logSerial.setTxTimeoutMs(1);  // This is a load-bearing 1. Do not modify.
#endif
  }
#endif

  HalSystem::begin();
  // checkPanic() clears the watchdog capture marker after a successful SD
  // dump, so retain the boot classification for the later activity route.
  const bool rebootedFromPanic = HalSystem::isRebootFromPanic();

  // Read-and-clear so a panic later in setup() doesn't loop into silent reboot.
  // Bound the target range too — RTC_NOINIT memory is uninitialized on cold boot.
  const bool isSilentReboot = (silentRebootMagic == SILENT_REBOOT_MAGIC);
  const uint32_t snapshotTarget =
      (isSilentReboot && silentRebootTarget <= SILENT_REBOOT_TARGET_READER) ? silentRebootTarget : 0;
  silentRebootMagic = 0;
  silentRebootTarget = 0;

  gpio.begin();
  powerManager.begin();
  halClock.begin();
  // Tilt sensor is only used for page-turn gestures while reading; skip its I2C
  // bring-up on a clock-wallpaper timer wake to shave wake time.
  if (!isTimerWakeBoot) {
    halTiltSensor.begin();
  }

  // First of two USB samples (second below, before display bring-up): the SOF
  // verdict needs two samples a frame apart, and it must be settled before the
  // first refresh — the boot paint's light-sleep slices would otherwise kill a
  // live CDC link whenever the charge-based check reads false (full battery,
  // data-only cable). See HalGPIO::pollUsbState().
  // Skip on a timer wake: no USB host to protect, and the fast path never
  // slice-sleeps a refresh.
  if (!isTimerWakeBoot) {
    gpio.pollUsbState();
  }

  // Light-sleep through the render task's e-ink BUSY wait (0.3-2 s of pure pin
  // polling) in short slices, waking exactly on the BUSY pin's completion level
  // (falls back to plain polling when WiFi/USB blocks light sleep)
  display.setBusyWaitSliceHook(
      [](int8_t busyPin, uint8_t busyLevel) { return powerManager.onEinkBusyWaitSlice(busyPin, busyLevel); });

  LOG_INF("MAIN", "Hardware detect: %s", gpio.deviceIsX3() ? "X3" : "X4");

  // SD Card Initialization
  // We need 6 open files concurrently when parsing a new chapter
  if (!Storage.begin()) {
    LOG_ERR("MAIN", "SD card initialization failed");
    gpio.pollUsbState();  // settle the USB verdict before the error paint (see above)
    setupDisplayAndFonts(isSilentReboot);
    activityManager.goToFullScreenMessage("SD card error", EpdFontFamily::BOLD);
    return;
  }

  HalSystem::checkPanic();

  SETTINGS.loadFromFile();

  // Clock wallpaper timer wake: take the fast path IMMEDIATELY after SETTINGS
  // loads, before the other config-file reads (RECENT_BOOKS, KOREADER_STORE,
  // OPDS_STORE, UITheme, APP_STATE). Every one of those is an SD read that costs
  // energy on a wake that just needs to paint one BMP. The fast path only needs
  // SETTINGS (sleep mode + timezone) and Storage, both ready here.
  const auto wakeupReason = gpio.getWakeupReason();
  if (wakeupReason == HalGPIO::WakeupReason::TimerWake &&
      SETTINGS.sleepScreen == CrossPointSettings::SLEEP_SCREEN_MODE::CLOCK_WALLPAPER) {
    clockWallpaperTimerWakeRender();  // does not return
  }

  APP_STATE.loadFromFile();
  RECENT_BOOKS.loadFromFile();
  I18N.setLanguage(static_cast<Language>(SETTINGS.language));
  KOREADER_STORE.loadFromFile();
  OPDS_STORE.loadFromFile();
  UITheme::getInstance().reload();
  ButtonNavigator::setMappedInputManager(mappedInputManager);

  switch (wakeupReason) {
    case HalGPIO::WakeupReason::PowerButton:
      LOG_DBG("MAIN", "Verifying power button press duration");
      if (!gpio.verifyPowerButtonWakeup(SETTINGS.getPowerButtonDuration(),
                                        SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP)) {
        powerManager.startDeepSleep(gpio);
      }
      wakePowerReleasePending = true;
      break;
    case HalGPIO::WakeupReason::AfterUSBPower:
      // If USB power caused a cold boot, go back to sleep
      LOG_DBG("MAIN", "Wakeup reason: After USB Power");
      powerManager.startDeepSleep(gpio);
      break;
    case HalGPIO::WakeupReason::AfterFlash:
      // After flashing, just proceed to boot
    case HalGPIO::WakeupReason::Other:
    default:
      break;
  }

  // Recovery firmware mode: hold left side button (BTN_UP) together with the power button at
  // boot to skip directly to the SD-card firmware update screen. Useful on devices where USB
  // flashing has been locked down (e.g. recent X3 firmware).
  bool recoveryFirmwareMode = false;
  if (wakeupReason == HalGPIO::WakeupReason::PowerButton) {
    // Refresh the cached button state a few times — isPressed() needs ~half a second to settle
    // after boot per the HalGPIO contract. Use a millis-based deadline so we always wait the full
    // settle window even if the loop body takes longer than expected on slow boots.
    const unsigned long settleStart = millis();
    while (millis() - settleStart < 500) {
      gpio.update();
      delay(10);
    }
    if (gpio.isPressed(HalGPIO::BTN_UP)) {
      recoveryFirmwareMode = true;
      LOG_INF("MAIN", "Recovery firmware mode (UP + POWER held at boot)");
    }
  }

  // First serial output only here to avoid timing inconsistencies for power button press duration verification
  LOG_DBG("MAIN", "Starting CrossPoint version " CROSSPOINT_VERSION);

  // Resolve the single boot-presentation decision. Skipping the splash also
  // skips the panel-clearing pass and the X3 initial-full-sync arming (see
  // HalDisplay::begin), so the first paint is FAST_REFRESH (~500ms) over the
  // retained frame and input dispatches against a visible UI.
  // Only a verified deep-sleep wake may use the one-shot persisted flag.
  // Otherwise a stale flag could suppress the splash on a cold boot.
  const bool isSleepWake = wakeupReason == HalGPIO::WakeupReason::PowerButton;
  const BootResume resume = isSilentReboot                             ? BootResume::Silent
                            : isSleepWake && !APP_STATE.showBootScreen ? BootResume::SplashlessWake
                                                                       : BootResume::Splash;
  bool allowFastInitialReaderRefresh = false;

  // Second USB sample (first one right after powerManager.begin()): settles the
  // SOF host-link verdict before the first refresh can slice-sleep.
  gpio.pollUsbState();

  setupDisplayAndFonts(resume != BootResume::Splash);

  switch (resume) {
    case BootResume::Silent:
      // Splash skipped: the routing block below picks the target activity; the
      // panel keeps showing the pre-reboot popup until that first paint lands.
      break;
    case BootResume::SplashlessWake:
      // One-shot flag: re-arm the splash for the next ordinary boot. Save
      // before any painting so a hang in the blocking paint path can't strand
      // us in a splashless-with-no-frame loop on the next boot.
      APP_STATE.showBootScreen = true;
      APP_STATE.saveToFile();
      if (Storage.exists(SLEEP_FRAME_FILE) && loadSleepFrameBuffer()) {
        const bool useDifferentialRefresh = gpio.deviceIsX3();
        if (useDifferentialRefresh) {
          // begin() clears the X3 controller RAM, so restore the saved frame as
          // the baseline before replacing the moon with the loading icon.
          renderer.cleanupGrayscaleWithFrameBuffer();
        }

        const auto pageHeight = renderer.getScreenHeight();
        renderer.drawImage(LoadingIcon, 0, pageHeight - LOADINGICON_HEIGHT, LOADINGICON_WIDTH, LOADINGICON_HEIGHT);
        if (useDifferentialRefresh) {
          renderer.displayGrayscaleBase(HalDisplay::FAST_REFRESH);
          allowFastInitialReaderRefresh = true;
        } else {
          renderer.displayBuffer(HalDisplay::HALF_REFRESH);
        }
      } else {
        // No restorable frame (e.g. a stale one-shot flag, or the file was lost):
        // fall back to the splash, which clears the panel instead of leaving the
        // controller's unseeded baseline to ghost through the first paint.
        activityManager.goToBoot();
      }
      break;
    case BootResume::Splash:
      activityManager.goToBoot();
      break;
  }

  // Output polarity is resolved per render by ActivityManager (night mode
  // inverts only the reading surfaces), so nothing to restore here.

  if (recoveryFirmwareMode) {
    // Skip normal home/reader routing: jump straight into the SD firmware picker.
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true));
  } else if (rebootedFromPanic) {
    // If we rebooted from a panic, go to crash report screen to show the panic info
    activityManager.goToCrashReport();
  } else if (resume == BootResume::Silent && snapshotTarget == SILENT_REBOOT_TARGET_READER &&
             !APP_STATE.openEpubPath.empty()) {
    activityManager.goToReader(APP_STATE.openEpubPath);
  } else if (resume == BootResume::Silent) {
    // target == home (or reader with no open book): land on home — don't fall
    // through to the sleep-wake "resume reader" logic, which fires on stale
    // openEpubPath + lastSleepFromReader from a prior session.
    activityManager.goHome();
  } else if (APP_STATE.openEpubPath.empty() || !APP_STATE.lastSleepFromReader ||
             mappedInputManager.isPressed(MappedInputManager::Button::Back) || APP_STATE.readerActivityLoadCount > 0) {
    // Boot to home screen if no book is open, last sleep was not from reader, back button is held, or reader activity
    // crashed (indicated by readerActivityLoadCount > 0)
    activityManager.goHome();
  } else {
    // Clear app state to avoid getting into a boot loop if the epub doesn't load
    const auto path = APP_STATE.openEpubPath;
    APP_STATE.openEpubPath = "";
    APP_STATE.readerActivityLoadCount++;
    APP_STATE.saveToFile();
    activityManager.goToReader(path, allowFastInitialReaderRefresh);
  }

  if (resume == BootResume::Silent) {
    // Block until the first paint physically completes. refreshDisplay()
    // waits on the panel BUSY pin so when this returns the user can see the
    // new activity. Without the wait, an edge captured by gpio.update()
    // during boot dispatches against an invisible Home and the default
    // selectorIndex=0 opens the most-recent book.
    activityManager.requestUpdateAndWait();
    // Absorb any button held at this point into currentState as a non-edge:
    // two gpio.update() calls separated by > InputManager's 5ms debounce
    // transition the held bit through lastDebounceTime into currentState
    // without setting pressedEvents, so the first loop()'s own gpio.update()
    // sees state == currentState and emits nothing.
    gpio.update();
    delay(10);
    gpio.update();
  }

  allowSleepAt = millis() + 2000;
}

// delay() counts ticks, and the tick stops while onEinkBusyWaitSlice() light-sleeps
// the chip (millis() is RTC-corrected on wake; the tick is not). A delay(10) mid-refresh
// would stretch to ~210 ms and starve button sampling. millis() stays honest.
static void delayWallClock(const unsigned long ms) {
  const unsigned long deadline = millis() + ms;
  while (static_cast<long>(millis() - deadline) < 0) {
    vTaskDelay(1);
  }
}

void loop() {
  static unsigned long maxLoopDuration = 0;
  const unsigned long loopStartTime = millis();
  static unsigned long lastMemPrint = 0;

  gpio.setSharedConfirmPowerShortPressEmitsPower(SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::SLEEP);
  gpio.update();
  halTiltSensor.update(SETTINGS.tiltPageTurn, SETTINGS.orientation, activityManager.isReaderActivity());

  renderer.setFadingFix(SETTINGS.fadingFix);

  if (Serial && millis() - lastMemPrint >= 10000) {
    LOG_INF("MEM", "Free: %d bytes, Total: %d bytes, Min Free: %d bytes, MaxAlloc: %d bytes", ESP.getFreeHeap(),
            ESP.getHeapSize(), ESP.getMinFreeHeap(), ESP.getMaxAllocHeap());
    lastMemPrint = millis();
  }

  // Handle incoming serial commands,
  // nb: we use logSerial from logging to avoid deprecation warnings
  if (logSerial.available() > 0) {
    String line = logSerial.readStringUntil('\n');
    if (line.startsWith("CMD:")) {
      String cmd = line.substring(4);
      cmd.trim();
      bool handled = true;
      if (cmd == "SCREENSHOT") {
        const uint32_t bufferSize = display.getBufferSize();
        logSerial.printf("SCREENSHOT_START:%d\n", bufferSize);
        uint8_t* buf = display.getFrameBuffer();
        logSerial.write(buf, bufferSize);
        logSerial.printf("SCREENSHOT_END\n");
      } else {
        handled = false;
      }
      // Raw print, not LOG_*: debugging_monitor.py keys on this ack to report
      // command success, so it must survive LOG_LEVEL=0 builds. Commands
      // compiled out of this build report unknown.
      logSerial.printf(handled ? "CMDACK:%s\n" : "CMDERR:unknown:%s\n", cmd.c_str());
    }
  }

  // Check for any user activity (button press or release) or active background work
  static unsigned long lastActivityTime = millis();
  if (gpio.wasAnyPressed() || gpio.wasAnyReleased() || gpio.wasTouchActivity() || halTiltSensor.hadActivity() ||
      activityManager.preventAutoSleep()) {
    lastActivityTime = millis();         // Reset inactivity timer
    powerManager.setPowerSaving(false);  // Restore normal CPU frequency on user activity
  }

  // Let wake continue as soon as its hold has been verified. The release can
  // arrive after setup, so consume that one input frame rather than making it
  // a page turn, refresh, or other short power-button action.
  if (wakePowerReleasePending && !gpio.isPressed(HalGPIO::BTN_POWER)) {
    wakePowerReleasePending = false;
    return;
  }

  static bool screenshotButtonsReleased = true;
  static bool screenshotComboActive = false;
  if (gpio.isPressed(HalGPIO::BTN_POWER) && gpio.isPressed(HalGPIO::BTN_DOWN)) {
    screenshotComboActive = true;
    if (screenshotButtonsReleased) {
      screenshotButtonsReleased = false;
      {
        RenderLock lock;
        ScreenshotUtil::takeScreenshot(renderer);
      }
    }
    return;
  }
  if (screenshotComboActive) {
    if (gpio.isPressed(HalGPIO::BTN_POWER)) return;
    if (gpio.wasReleased(HalGPIO::BTN_POWER)) {
      screenshotButtonsReleased = true;
      screenshotComboActive = false;
      return;
    }
    screenshotButtonsReleased = true;
    screenshotComboActive = false;
  }

  const unsigned long sleepTimeoutMs = SETTINGS.getSleepTimeoutMs();
  if (sleepTimeoutMs > 0 && millis() - lastActivityTime >= sleepTimeoutMs) {
    LOG_DBG("SLP", "Auto-sleep triggered after %lu ms of inactivity", sleepTimeoutMs);
    enterDeepSleep(true);
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  // A hold that woke the device must be released before it can count as a new
  // in-app long press. Otherwise a user who keeps holding after wake would put
  // the device straight back to sleep once allowSleepAt expires.
  static bool powerReleasedSinceWake = false;
  if (!gpio.isPressed(HalGPIO::BTN_POWER)) powerReleasedSinceWake = true;

  if (powerReleasedSinceWake && millis() >= allowSleepAt && gpio.isPressed(HalGPIO::BTN_POWER) &&
      gpio.getPowerButtonHeldTime() > SETTINGS.getPowerButtonDuration()) {
    // If the screenshot combination is potentially being pressed, don't sleep
    if (gpio.isPressed(HalGPIO::BTN_DOWN)) {
      return;
    }
    enterDeepSleep();
    // This should never be hit as `enterDeepSleep` calls esp_deep_sleep_start
    return;
  }

  // Refresh screen when power button is short-pressed with FORCE_REFRESH setting.
  if (SETTINGS.shortPwrBtn == CrossPointSettings::SHORT_PWRBTN::FORCE_REFRESH &&
      mappedInputManager.wasReleased(MappedInputManager::Button::Power)) {
    LOG_DBG("MAIN", "Manual screen refresh triggered");
    if (!activityManager.handleForcedRefresh()) {
      RenderLock lock;
      renderer.displayBuffer(HalDisplay::HALF_REFRESH);
    }
  }

  // Refresh the battery icon when USB is plugged or unplugged.
  // Placed after sleep guards so we never queue a render that won't be processed.
  if (gpio.wasUsbStateChanged()) {
    activityManager.requestUpdate();
  }

  const unsigned long activityStartTime = millis();
  activityManager.loop();
  const unsigned long activityDuration = millis() - activityStartTime;

  // Body complete: releases the slice hook's yield (see onEinkBusyWaitSlice).
  powerManager.noteMainLoopIteration();

  const unsigned long loopDuration = millis() - loopStartTime;
  if (loopDuration > maxLoopDuration) {
    maxLoopDuration = loopDuration;
    if (maxLoopDuration > 50) {
      LOG_DBG("LOOP", "New max loop duration: %lu ms (activity: %lu ms)", maxLoopDuration, activityDuration);
    }
  }

  // Add delay at the end of the loop to prevent tight spinning
  // When an activity requests skip loop delay (e.g., webserver running), use yield() for faster response
  // Otherwise, use longer delay to save power
  if (activityManager.skipLoopDelay()) {
    powerManager.setPowerSaving(false);  // Make sure we're at full performance when skipLoopDelay is requested
    yield();                             // Give FreeRTOS a chance to run tasks, but return immediately
  } else {
    const unsigned long idleMs = millis() - lastActivityTime;
    if (idleMs >= HalPowerManager::IDLE_LIGHT_SLEEP_MS) {
      // Idle: light-sleep between input polls instead of busy-delaying (same poll cadence).
      // Race-to-sleep: run the brief wake windows at normal clock, not LOW_POWER_FREQ.
      // The board's sleep-floor current is paid per-millisecond regardless of CPU
      // speed, so finishing the per-wake work ~16x faster and returning to sleep
      // costs less charge than stretching the window at 10 MHz (measured at 10 MHz:
      // 8.8 mA for 4.5 ms per wake). The downclock below only serves the pre-sleep
      // 100 Hz delay-poll phase. The lightSleep()-rejected fallback delay() then
      // also runs at normal clock, but that only happens when USB (externally
      // powered), WiFi, or a render Lock (full speed wanted anyway) is active.
      powerManager.setPowerSaving(false);
      if (gpio.isDebouncePending()) {
        // A raw button-state change is mid-debounce: commitment needs a second
        // matching sample, so poll again quickly instead of sleeping a slice —
        // a tap shorter than the 50 ms cadence would otherwise land in a single
        // sample and be dropped, and every press would commit a slice late.
        delayWallClock(10);
      } else if (!powerManager.lightSleep(gpio)) {
        // Light sleep declined = a render Lock, USB, or WiFi is active — the
        // chip is at full clock anyway, so poll at 100 Hz. A 50 ms cadence
        // here dropped sub-slice power taps (a press needs two samples >=5 ms
        // apart to commit), which made short-press sleep flaky during renders
        // — exactly when a render Lock forces this fallback.
        delayWallClock(10);
      }
    } else {
      // Response window after recent input: keep 100 Hz polling for snappy interaction,
      // but downclock once rapid-input bursts have settled — renders re-raise the clock
      // via HalPowerManager::Lock, so full speed only serves loop bookkeeping here
      if (idleMs >= HalPowerManager::IDLE_DOWNCLOCK_MS) {
        powerManager.setPowerSaving(true);
      }
      delayWallClock(10);
    }
  }
}
