add_executable(PdaHomeTest
  PdaHomeTest.cpp
)

target_include_directories(PdaHomeTest PRIVATE
  ${REPO_ROOT}/src
)

target_compile_definitions(PdaHomeTest PRIVATE
  PDA_ICON_REFERENCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/reference"
)

target_link_libraries(PdaHomeTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(PdaHomeTest)
