# The merged HalClock (upstream 2.1.0's RTC cache plus the fork's forcePoll and
# getDateTime, which ON POINT reads for departures), compiled against host stubs.
add_executable(HalClockTest
  HalClockTest.cpp
  ${REPO_ROOT}/lib/hal/HalClock.cpp
)
target_include_directories(HalClockTest BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/stubs)
target_include_directories(HalClockTest PRIVATE ${REPO_ROOT}/lib/hal)
target_link_libraries(HalClockTest PRIVATE crosspoint_test_common GTest::gtest_main)
gtest_discover_tests(HalClockTest)
