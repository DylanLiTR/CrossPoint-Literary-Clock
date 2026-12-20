add_executable(LitclockPreservationTest
  LitclockPreservationTest.cpp
)

target_link_libraries(LitclockPreservationTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(LitclockPreservationTest)
