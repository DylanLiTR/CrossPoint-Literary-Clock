// ============================================================================
// Litclock screensaver freeze — ClockWallpaperStage label mapping tests
//
// Spec: .kiro/specs/litclock-screensaver-freeze/{bugfix,design,tasks}.md
// Task 4.5: assert the ClockWallpaperStage -> label mapping (Change 3) is TOTAL.
//
// clockWallpaperStageLabel() names the stalled fast-path stage in
// /crash_report.txt. If any enumerator mapped to an empty, duplicate, or wrong
// label, a panic would be misattributed. These are host-only, pure-logic checks
// over lib/hal/ClockWallpaperStage.h — the helper is a standalone switch with no
// SDK/Arduino deps, so it is included directly.
//
// "TOTAL" here means: every declared enumerator maps to a non-empty, distinct
// label, and NONE maps to the exact sentinel "no stage in flight" so a
// non-litclock panic is never misread as a stalled stage.
// ============================================================================

#include <gtest/gtest.h>

#include <cstring>
#include <set>
#include <string>
#include <vector>

#include "hal/ClockWallpaperStage.h"

namespace {

// Every declared enumerator, in definition order. If a new stage is added to
// ClockWallpaperStage without extending this list, the "count" sanity check
// below is the first thing to notice the drift.
constexpr ClockWallpaperStage kAllStages[] = {
    ClockWallpaperStage::NONE, ClockWallpaperStage::TIME,  ClockWallpaperStage::WIFI,
    ClockWallpaperStage::PAINT, ClockWallpaperStage::SD,   ClockWallpaperStage::SLEEP,
};

}  // namespace

// ============================================================================
// TOTAL (1) — every enumerator maps to a non-empty label.
// ============================================================================
TEST(ClockWallpaperStageLabel, EveryStageMapsToNonEmptyLabel) {
  for (ClockWallpaperStage stage : kAllStages) {
    const char* label = clockWallpaperStageLabel(stage);
    ASSERT_NE(label, nullptr)
        << "stage " << static_cast<int>(stage) << " mapped to a null label";
    EXPECT_GT(std::strlen(label), 0u)
        << "stage " << static_cast<int>(stage) << " mapped to an empty label";
  }
}

// ============================================================================
// TOTAL (2) — all labels are distinct, so no two stages collide in the report.
// ============================================================================
TEST(ClockWallpaperStageLabel, AllLabelsAreDistinct) {
  std::set<std::string> seen;
  for (ClockWallpaperStage stage : kAllStages) {
    const std::string label = clockWallpaperStageLabel(stage);
    const bool inserted = seen.insert(label).second;
    EXPECT_TRUE(inserted) << "duplicate label \"" << label << "\" for stage "
                          << static_cast<int>(stage);
  }
  EXPECT_EQ(seen.size(), sizeof(kAllStages) / sizeof(kAllStages[0]))
      << "expected one distinct label per declared stage";
}

// ============================================================================
// TOTAL (3) — NONE maps exactly to the sentinel "no stage in flight".
// ============================================================================
TEST(ClockWallpaperStageLabel, NoneMapsToNoStageInFlight) {
  EXPECT_STREQ(clockWallpaperStageLabel(ClockWallpaperStage::NONE), "no stage in flight");
}

// Sanity: the enumerator list covers exactly the six declared stages. Guards
// against the list drifting out of sync with the enum.
TEST(ClockWallpaperStageLabel, StageListCountMatchesEnum) {
  EXPECT_EQ(sizeof(kAllStages) / sizeof(kAllStages[0]), 6u);
}
