add_executable(LitclockFastPathTest
  LitclockFastPathTest.cpp
)

target_link_libraries(LitclockFastPathTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(LitclockFastPathTest)
