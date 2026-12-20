add_executable(ClockWallpaperStageLabelTest
  ClockWallpaperStageLabelTest.cpp
)

target_link_libraries(ClockWallpaperStageLabelTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ClockWallpaperStageLabelTest)
