#include <gtest/gtest.h>

#include "src/activities/settings/ClockOffsetStep.h"

TEST(ClockOffsetStep, UpMovesHigherThroughZero) {
  EXPECT_EQ(clockoffset::step(-32, 4), -28);
  EXPECT_EQ(clockoffset::step(-4, 4), 0);
  EXPECT_EQ(clockoffset::step(0, 4), 4);
}

TEST(ClockOffsetStep, StopsAtLimitThenWraps) {
  EXPECT_EQ(clockoffset::step(55, 4), 56);
  EXPECT_EQ(clockoffset::step(56, 1), -48);
  EXPECT_EQ(clockoffset::step(-47, -4), -48);
  EXPECT_EQ(clockoffset::step(-48, -1), 56);
}
