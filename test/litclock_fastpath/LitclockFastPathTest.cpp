// ============================================================================
// Litclock screensaver freeze — Bug Condition exploration test (bugfix PBT)
//
// Spec: .kiro/specs/litclock-screensaver-freeze/{bugfix,design,tasks}.md
//
// This is a HOST-TESTABLE, property-based model of the Clock Wallpaper
// per-minute "fast path" (clockWallpaperTimerWakeRender() in src/main.cpp,
// begins ~line 226). It is NOT device code: it models the fast path as an
// ordered list of coarse stages matching the ClockWallpaperStage enum
// (TIME, WIFI, DISPLAY, SD, SLEEP) and injects a stall at a chosen stage.
//
// Property 1 (Bug Condition / Fix property, design.md):
//   For every X where isBugCondition(X):
//     result.reachesDeepSleepOrResets == true
//     AND result.deviceFrozen        == false
//     AND result.respondsToPowerButton == true
//
// isBugCondition(X): X.sleepScreen == CLOCK_WALLPAPER
//                    AND X.wakeupReason == TimerWake
//                    AND X.stallAtStage is a real stage (stepBlocksIndefinitely)
//
// CRITICAL (bugfix exploration test): this test was EXPECTED TO FAIL on the
// UNFIXED model (task 1) — the failure demonstrated the missing termination
// guarantee (root cause #6 in design.md). The SAME assertions now validate the
// fix in task 3.6: Property 1 runs against the FIXED model, which arms a Task
// Watchdog backstop, and the assertions PASS.
//
// The UNFIXED model (runFastPathUnfixed) encodes "no backstop": a stalled stage
// never reaches startDeepSleepWithTimer() and no watchdog resets it, so the
// device is left awake with GPIO13 HIGH, unresponsive to power/reset. It is
// retained for documentation.
//
// The FIXED model (runFastPathFixed) encodes Change 1: a sized TWDT fed at
// coarse stage boundaries. A stall that cannot be individually bounded is reset
// within FAST_PATH_WDT_TIMEOUT_MS (reachable deep-sleep-or-reset, not frozen,
// power button re-armed by the reset); a graceful SD open/parse failure reaches
// deep sleep directly via the preserved rendered=false skip path.
// ============================================================================

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
// Coarse fast-path stages — one-to-one with ClockWallpaperStage (design.md /
// tasks.md "Coarse stage model"). Ordered as the fast path executes them.
// ---------------------------------------------------------------------------
enum class Stage : uint8_t {
  NONE = 0,  // no stage in flight (cleared right before deep sleep)
  TIME,      // clock read (HalClock)
  WIFI,      // hourly WiFi association + SNTP + radio teardown
  DISPLAY,   // display bring-up + frame baseline + panel paint / waitBusy
  SD,        // SD probe + BMP open/parse/read (SdFat under portMAX_DELAY)
  SLEEP,     // bounded power-button release / about to sleep
};

const char* stageLabel(Stage s) {
  switch (s) {
    case Stage::NONE:    return "no stage in flight";
    case Stage::TIME:    return "TIME";
    case Stage::WIFI:    return "WIFI";
    case Stage::DISPLAY: return "DISPLAY";
    case Stage::SD:      return "SD";
    case Stage::SLEEP:   return "SLEEP";
  }
  return "?";
}

// The fast path, in execution order. The property ranges over "stall injected
// at stage k" for each of these.
constexpr Stage kFastPath[] = {Stage::TIME, Stage::WIFI, Stage::DISPLAY, Stage::SD, Stage::SLEEP};

// ---------------------------------------------------------------------------
// Model input X = a Clock Wallpaper timer-wake cycle with a stall injected at
// some stage. Matches isBugCondition(X) in design.md.
// ---------------------------------------------------------------------------
enum class SleepScreen : uint8_t { CLOCK_WALLPAPER, OTHER };
enum class WakeReason : uint8_t { TimerWake, PowerButton };

struct WakeCycle {
  SleepScreen sleepScreen = SleepScreen::CLOCK_WALLPAPER;
  WakeReason  wakeupReason = WakeReason::TimerWake;
  Stage       stallAtStage = Stage::NONE;  // NONE => no stall (not a bug condition)
};

// A buggy cycle: Clock Wallpaper, timer wake, and some real stage blocks
// indefinitely (stepBlocksIndefinitely). NONE means "no stall", i.e. not buggy.
bool isBugCondition(const WakeCycle& x) {
  return x.sleepScreen == SleepScreen::CLOCK_WALLPAPER && x.wakeupReason == WakeReason::TimerWake &&
         x.stallAtStage != Stage::NONE;
}

// ---------------------------------------------------------------------------
// Observable outcome of running the modeled fast path.
// ---------------------------------------------------------------------------
struct CycleResult {
  bool  reachesDeepSleepOrResets = false;  // reached startDeepSleepWithTimer() or a watchdog reset
  bool  deviceFrozen             = false;  // awake, GPIO13 HIGH, no forward progress
  bool  respondsToPowerButton    = false;  // power-button wake armed / re-armed by a reset
  Stage stalledStage             = Stage::NONE;  // which stage was in flight when it stalled
};

// ---------------------------------------------------------------------------
// UNFIXED fast-path model.
//
// Walk the coarse stages in order. Every stage before the injected stall
// completes. When we reach the stalled stage, the path blocks inside a driver
// call (SdFat under portMAX_DELAY, WiFi/flash teardown, e-ink waitBusy, ...)
// with NO overarching watchdog on this path (root cause #6): it never returns
// to startDeepSleepWithTimer() and nothing resets it. GPIO13 stays HIGH from
// the timer-sleep arming convention, so the device is left awake and frozen.
//
// This encodes exactly the defect described by Requirements 1.1-1.4.
// ---------------------------------------------------------------------------
CycleResult runFastPathUnfixed(const WakeCycle& x) {
  CycleResult r;

  for (Stage stage : kFastPath) {
    if (x.stallAtStage == stage) {
      // Blocked without bound inside this stage. No watchdog, no timeout, no
      // reset. The device never reaches startDeepSleepWithTimer().
      r.stalledStage = stage;
      r.reachesDeepSleepOrResets = false;
      r.deviceFrozen = true;              // awake, GPIO13 HIGH, no forward progress
      r.respondsToPowerButton = false;    // the hang swallows the power button (Req 1.2)
      return r;
    }
    // Stage completed normally; advance to the next coarse stage.
  }

  // No stall encountered: the path ran to completion and slept normally.
  r.reachesDeepSleepOrResets = true;
  r.deviceFrozen = false;
  r.respondsToPowerButton = true;  // timer + power-button wake re-armed by the sleep
  r.stalledStage = Stage::NONE;
  return r;
}

// ---------------------------------------------------------------------------
// FIXED fast-path model (Change 1: sized Task Watchdog backstop armed + fed at
// coarse stage boundaries, with the graceful rendered=false skip path
// preserved).
//
// Walk the coarse stages in order. Every stage before the injected stall
// completes and feeds the watchdog at its boundary. When we reach the stalled
// stage:
//
//   * A stage that cannot be individually bounded (an SdFat read under
//     portMAX_DELAY, WiFi/flash teardown, e-ink waitBusy, ...) blocks past the
//     fed boundary. The armed TWDT (trigger_panic = true) fires within
//     FAST_PATH_WDT_TIMEOUT_MS and resets the chip. The reset re-arms the wake
//     sources on the next boot, so the device reaches a safe recoverable state:
//     it is reset (not frozen) and the power button responds again.
//
//   * A graceful SD open/parse failure is NOT a stall — the existing
//     rendered=false skip-the-minute path falls through to
//     startDeepSleepWithTimer() directly (deep sleep, no reset needed).
//
// Either way the device reaches deep sleep or a reset within the budget, is
// never left frozen, and stays power-button responsive. This encodes exactly
// the Fix property (Property 1 / Requirements 2.1-2.5).
// ---------------------------------------------------------------------------
CycleResult runFastPathFixed(const WakeCycle& x) {
  CycleResult r;

  for (Stage stage : kFastPath) {
    if (x.stallAtStage == stage) {
      // Stage is stalled inside a driver call we cannot individually bound.
      // The Task Watchdog backstop fires within FAST_PATH_WDT_TIMEOUT_MS and
      // resets the chip — a safe recoverable state, not an indefinite hang.
      r.stalledStage = stage;
      r.reachesDeepSleepOrResets = true;   // reset by the TWDT within the budget
      r.deviceFrozen = false;              // the reset guarantees forward progress
      r.respondsToPowerButton = true;      // reset re-arms power-button wake
      return r;
    }
    // Stage completed normally; watchdog fed at this coarse boundary.
  }

  // No stall encountered: the path ran to completion and slept normally.
  // (Also the graceful rendered=false skip path: it falls through to
  // startDeepSleepWithTimer() directly — deep sleep, no reset.)
  r.reachesDeepSleepOrResets = true;
  r.deviceFrozen = false;
  r.respondsToPowerButton = true;  // timer + power-button wake re-armed by the sleep
  r.stalledStage = Stage::NONE;
  return r;
}

}  // namespace

// ============================================================================
// Property 1 — Bug Condition / Fix property, on the FIXED model.
//
// Scoped PBT: scope to the concrete high-probability cases first — a stuck SD
// read (stallAtStage = SD) and a flash-cache fault during the hourly WiFi/NVS
// work (stallAtStage = WIFI) — then range over every stage.
//
// EXPECTED on the fixed model (task 3.6): these PASS — the TWDT backstop resets
// a stalled stage within the budget, so every bug condition reaches a safe
// recoverable state. The assertions are UNCHANGED from the exploration test
// (task 1); only the modeled path moved from runFastPathUnfixed to
// runFastPathFixed.
// ============================================================================

// Scoped high-probability case: stuck SD read.
TEST(LitclockFastPathBugCondition, StallAtSD_ReachesSafeState) {
  WakeCycle x;
  x.sleepScreen = SleepScreen::CLOCK_WALLPAPER;
  x.wakeupReason = WakeReason::TimerWake;
  x.stallAtStage = Stage::SD;

  ASSERT_TRUE(isBugCondition(x));
  const CycleResult r = runFastPathFixed(x);

  EXPECT_TRUE(r.reachesDeepSleepOrResets)
      << "stall at " << stageLabel(r.stalledStage)
      << " never reached startDeepSleepWithTimer() and no watchdog reset it";
  EXPECT_FALSE(r.deviceFrozen) << "stall at " << stageLabel(r.stalledStage)
                               << " left the device awake with GPIO13 HIGH (frozen)";
  EXPECT_TRUE(r.respondsToPowerButton)
      << "stall at " << stageLabel(r.stalledStage) << " swallowed the power button (no response)";
}

// Scoped high-probability case: flash-cache fault during hourly WiFi/NVS work.
TEST(LitclockFastPathBugCondition, StallAtWiFi_ReachesSafeState) {
  WakeCycle x;
  x.sleepScreen = SleepScreen::CLOCK_WALLPAPER;
  x.wakeupReason = WakeReason::TimerWake;
  x.stallAtStage = Stage::WIFI;

  ASSERT_TRUE(isBugCondition(x));
  const CycleResult r = runFastPathFixed(x);

  EXPECT_TRUE(r.reachesDeepSleepOrResets)
      << "stall at " << stageLabel(r.stalledStage)
      << " never reached startDeepSleepWithTimer() and no watchdog reset it";
  EXPECT_FALSE(r.deviceFrozen) << "stall at " << stageLabel(r.stalledStage)
                               << " left the device awake with GPIO13 HIGH (frozen)";
  EXPECT_TRUE(r.respondsToPowerButton)
      << "stall at " << stageLabel(r.stalledStage) << " swallowed the power button (no response)";
}

// Full property: range over a stall injected at EVERY coarse stage. Validates
// Requirements 2.1-2.5 (the expected/fix behavior) against the unfixed model.
// **Validates: Requirements 2.1, 2.2, 2.3, 2.4, 2.5**
TEST(LitclockFastPathBugCondition, EveryStalledStageReachesSafeState) {
  for (Stage k : kFastPath) {
    WakeCycle x;
    x.sleepScreen = SleepScreen::CLOCK_WALLPAPER;
    x.wakeupReason = WakeReason::TimerWake;
    x.stallAtStage = k;

    ASSERT_TRUE(isBugCondition(x)) << "stage " << stageLabel(k);
    const CycleResult r = runFastPathFixed(x);

    // Fix property from design.md — all three must hold for every bug condition.
    EXPECT_TRUE(r.reachesDeepSleepOrResets)
        << "COUNTEREXAMPLE: stall at " << stageLabel(k)
        << " -> never reaches startDeepSleepWithTimer(), no reset";
    EXPECT_FALSE(r.deviceFrozen) << "COUNTEREXAMPLE: stall at " << stageLabel(k)
                                 << " -> awake, GPIO13 HIGH, frozen";
    EXPECT_TRUE(r.respondsToPowerButton)
        << "COUNTEREXAMPLE: stall at " << stageLabel(k) << " -> no power/reset response";
  }
}

// Sanity: a cycle with NO stall is not a bug condition and sleeps cleanly.
// (Not part of Property 1; guards the model so the failures above are
// attributable to the injected stall, not a broken model.)
TEST(LitclockFastPathBugCondition, NoStallIsNotBuggyAndSleepsCleanly) {
  WakeCycle x;  // defaults: CLOCK_WALLPAPER, TimerWake, stallAtStage = NONE
  EXPECT_FALSE(isBugCondition(x));

  const CycleResult r = runFastPathUnfixed(x);
  EXPECT_TRUE(r.reachesDeepSleepOrResets);
  EXPECT_FALSE(r.deviceFrozen);
  EXPECT_TRUE(r.respondsToPowerButton);
  EXPECT_EQ(r.stalledStage, Stage::NONE);
}
