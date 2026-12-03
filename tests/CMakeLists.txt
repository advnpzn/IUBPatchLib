include(FetchContent)

FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.14.0
)

set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(iubpatch_tests
  test_main.cc
  test_ips.cc
  test_ups.cc
  test_bps.cc
  test_io.cc
  test_errors.cc
  test_apply.cc
  test_conformance.cc
)

target_link_libraries(iubpatch_tests 
  PRIVATE 
    iubpatch::iubpatch
    GTest::gtest
    GTest::gtest_main
)

include(GoogleTest)
gtest_discover_tests(iubpatch_tests DISCOVERY_MODE PRE_TEST)

target_compile_definitions(iubpatch_tests PRIVATE IUB_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures.txt")
if(TARGET iubpatch-cli)
  add_test(NAME CLI.RoundTrip COMMAND ${CMAKE_COMMAND} -DCLI=$<TARGET_FILE:iubpatch-cli>
           -P ${CMAKE_CURRENT_SOURCE_DIR}/test_cli.cmake)
endif()
