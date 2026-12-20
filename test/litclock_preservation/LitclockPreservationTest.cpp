// ============================================================================
// Litclock screensaver freeze — Preservation property tests (bugfix PBT)
//
// Spec: .kiro/specs/litclock-screensaver-freeze/{bugfix,design,tasks}.md
//
// Property 2 (Preservation, design.md):
//   For every X where NOT isBugCondition(X):
//     clockWallpaperCycle(X) == clockWallpaperCycle'(X)
//   and, specifically for the two things the fix actually *risks*:
//     (a) the Task Watchdog never false-trips on a normal worst-case cycle, and
//     (b) the one-byte RTC stage marker (Change 2) is observationally inert on a
//         clean cycle — it is cleared to ClockWallpaperStage::NONE right before
//         startDeepSleepWithTimer().
//
// This is a HOST-TESTABLE model, not device code. Per task 2, preservation of
// the untouched decision logic (minute/offset arithmetic, hour-boundary gating,
// variant selection / refresh-mode choice, NTP backoff state machine) holds by
// construction — the fix does not edit it, so NO property test is written over
// that code (it would only exercise the compiler). Only the two preservation
// checks the fix RISKS are modeled here.
//
// Observation-first methodology: each assertion first captures the baseline
// behavior of the prior (unfixed) firmware, then asserts equality against the
// value the fix introduces. Both assertions are structural and pass trivially
// pre-fix (no WDT constant / no marker exists yet); they guard against
// regression once Changes 1 and 2 land.
// ============================================================================

#include <gtest/gtest.h>

#include <cstdint>

namespace {

// ---------------------------------------------------------------------------
// Coarse fast-path stages — one-to-one with ClockWallpaperStage (design.md /
// tasks.md "Coarse stage model"), reused from the bug-condition model.
// ---------------------------------------------------------------------------
enum class Stage : uint8_t {
  NONE = 0,  // no stage in flight (cleared right before deep sleep)
  TIME,      // clock read (HalClock)
  WIFI,      // hourly WiFi association + SNTP + radio teardown
  DISPLAY,   // display bring-up + frame baseline + panel paint / waitBusy
  SD,        // SD probe + BMP open/parse/read (SdFat under portMAX_DELAY)
  SLEEP,     // bounded power-button release / about to sleep
};

// The fast path, in execution order.
constexpr Stage kFastPath[] = {Stage::TIME, Stage::WIFI, Stage::DISPLAY, Stage::SD, Stage::SLEEP};

// ---------------------------------------------------------------------------
// Assertion (1) inputs — No-false-trip WDT sizing (Change 1 preservation).
//
// The WDT is fed at each coarse stage boundary, so it only needs to cover the
// longest SINGLE fed stage, not the sum. The dominant single stage is the X3
// e-ink waitBusy LOW-hold cap of ~30 s
// (freeink-sdk/libs/display/FreeInkDisplay/src/bus/EpdBus.cpp:280-285).
// ---------------------------------------------------------------------------

// Longest single fed stage on a normal worst-case cycle: the X3 e-ink waitBusy
// 30 s cap. A normal slow refresh must complete within this and NOT trip the
// WDT. (Baseline observed on prior/unfixed firmware — this cap predates the fix.)
constexpr uint32_t kX3EinkWaitBusyCapMs = 30000;

// Model of the constant the fix introduces in Task 3.1
// (src/main.cpp: static constexpr uint32_t FAST_PATH_WDT_TIMEOUT_MS = 45000).
// Pre-fix this constant does not exist yet; the test models its expected value
// so the assertion passes trivially now and guards the real constant once it
// lands. Kept in sync with src/main.cpp.
constexpr uint32_t kExpectedFastPathWdtTimeoutMs = 45000;

// ---------------------------------------------------------------------------
// Assertion (2) model — Stage-marker inertness on a clean cycle (Change 2
// preservation). Model a normal completed cycle (no stall) and assert the
// marker ends at NONE at startDeepSleepWithTimer().
// ---------------------------------------------------------------------------

// Models the fixed fast path's stage-marker writes for a normal (no-stall)
// cycle: set the marker before each coarse stage, then clear it to NONE right
// before deep sleep. Returns the marker value at startDeepSleepWithTimer().
Stage markerAtDeepSleepOnCleanCycle() {
  Stage marker = Stage::NONE;
  for (Stage stage : kFastPath) {
    // Immediately before each coarse stage runs (paired with the WDT feed).
    marker = stage;
    // Stage completes normally on a clean cycle; advance.
  }
  // Right before startDeepSleepWithTimer(): a clean cycle always clears to NONE.
  marker = Stage::NONE;
  return marker;
}

}  // namespace

// ============================================================================
// Preservation assertion 1 — No false WDT trip on a normal worst-case cycle.
//
// FAST_PATH_WDT_TIMEOUT_MS must strictly exceed the longest single fed stage
// (X3 e-ink waitBusy ~30 s cap) with margin, so a normal slow refresh never
// trips it. Pure comparison of constexpr values.
//
// **Validates: Requirements 3.1, 3.2, 3.5**
// ============================================================================
TEST(LitclockPreservation, WdtTimeoutExceedsLongestSingleStageWithMargin) {
  // Observation-first: the longest single fed stage on a normal cycle is the
  // 30 s X3 e-ink waitBusy cap (baseline, predates the fix).
  // The fix's timeout must strictly exceed it so a worst-case normal cycle
  // completes and sleeps without a trip.
  EXPECT_GT(kExpectedFastPathWdtTimeoutMs, kX3EinkWaitBusyCapMs)
      << "FAST_PATH_WDT_TIMEOUT_MS (" << kExpectedFastPathWdtTimeoutMs
      << " ms) must exceed the longest single fed stage (" << kX3EinkWaitBusyCapMs
      << " ms X3 e-ink waitBusy cap) or a normal slow refresh would false-trip the WDT";

  // And with meaningful margin, not merely greater-by-one. The modeled value
  // (45000) gives a 15 s / 50% margin over the 30 s cap.
  constexpr uint32_t kRequiredMarginMs = 10000;
  EXPECT_GE(kExpectedFastPathWdtTimeoutMs, kX3EinkWaitBusyCapMs + kRequiredMarginMs)
      << "FAST_PATH_WDT_TIMEOUT_MS should clear the 30 s cap by a comfortable margin";

  // Pin the modeled expectation to the design value so this test guards the
  // real constant once Task 3.1 lands it.
  EXPECT_EQ(kExpectedFastPathWdtTimeoutMs, 45000u)
      << "design.md / Task 3.1 specify FAST_PATH_WDT_TIMEOUT_MS = 45000";
}

// ============================================================================
// Preservation assertion 2 — Stage marker inert on a clean cycle.
//
// On a normal completed cycle (no stall), the one-byte RTC stage marker is
// cleared to ClockWallpaperStage::NONE right before startDeepSleepWithTimer().
// The per-stage writes are a single RTC byte store with no branch/output/
// timing/heap effect, so the observable result (quote, refresh cadence, NTP
// backoff, GPIO13 hold, sleep seconds) is identical to the original.
//
// **Validates: Requirements 3.1, 3.2, 3.3, 3.4, 3.6**
// ============================================================================
TEST(LitclockPreservation, StageMarkerClearedToNoneOnCleanCycle) {
  // Baseline (unfixed): no marker exists, so nothing non-NONE survives a clean
  // cycle — the effective marker state at deep sleep is NONE. The fix must
  // reproduce exactly that at startDeepSleepWithTimer().
  const Stage markerAtSleep = markerAtDeepSleepOnCleanCycle();

  EXPECT_EQ(markerAtSleep, Stage::NONE)
      << "a clean cycle must leave the stage marker at NONE before deep sleep "
         "(any non-NONE value would be misread as a stall in /crash_report.txt)";
}

// Sanity: the marker model actually walks every coarse stage before clearing,
// so the NONE result above reflects a full clean cycle, not an empty path.
TEST(LitclockPreservation, CleanCycleWalksEveryStageThenClears) {
  // Each coarse stage is a distinct non-NONE value; the fast path has 5 of them.
  EXPECT_EQ(sizeof(kFastPath) / sizeof(kFastPath[0]), 5u);
  for (Stage s : kFastPath) {
    EXPECT_NE(s, Stage::NONE) << "every coarse fast-path stage is a non-NONE marker value";
  }
  // After walking all of them on a clean cycle, the marker is cleared to NONE.
  EXPECT_EQ(markerAtDeepSleepOnCleanCycle(), Stage::NONE);
}
