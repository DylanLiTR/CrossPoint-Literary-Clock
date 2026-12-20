#include <gtest/gtest.h>

#include "hal/UsDst.h"

namespace {
constexpr int PACIFIC = -8 * 60;
}

TEST(UsDst, StartsSecondSundayOfMarch) {
  EXPECT_EQ(usdst::dstMinutes(2026, 3, 8, 10 * 60 - 1, PACIFIC), 0);
  EXPECT_EQ(usdst::dstMinutes(2026, 3, 8, 10 * 60, PACIFIC), 60);
  EXPECT_EQ(usdst::dstMinutes(2027, 3, 13, 23 * 60, PACIFIC), 0);
  EXPECT_EQ(usdst::dstMinutes(2027, 3, 14, 10 * 60, PACIFIC), 60);
}

TEST(UsDst, EndsFirstSundayOfNovember) {
  EXPECT_EQ(usdst::dstMinutes(2026, 11, 1, 9 * 60 - 1, PACIFIC), 60);
  EXPECT_EQ(usdst::dstMinutes(2026, 11, 1, 9 * 60, PACIFIC), 0);
  EXPECT_EQ(usdst::dstMinutes(2027, 11, 6, 23 * 60, PACIFIC), 60);
  EXPECT_EQ(usdst::dstMinutes(2027, 11, 7, 9 * 60, PACIFIC), 0);
}

TEST(UsDst, MidSummerAndWinter) {
  EXPECT_EQ(usdst::dstMinutes(2026, 7, 1, 0, PACIFIC), 60);
  EXPECT_EQ(usdst::dstMinutes(2026, 12, 19, 0, PACIFIC), 0);
}

TEST(UsDst, IgnoresOtherOffsets) {
  EXPECT_EQ(usdst::dstMinutes(2026, 7, 1, 0, 0), 0);
  EXPECT_EQ(usdst::dstMinutes(2026, 7, 1, 0, 60), 0);
  EXPECT_EQ(usdst::dstMinutes(2026, 7, 1, 0, -10 * 60), 0);
  EXPECT_EQ(usdst::dstMinutes(2026, 7, 1, 0, -3 * 60), 0);
}
