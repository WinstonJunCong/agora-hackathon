# Host-only tests for the pure display state machine (no GSP, no IDF):
#   cmake -S components/app_pothole/test -B build-test && cmake --build build-test
#   ctest --test-dir build-test --output-on-failure
cmake_minimum_required(VERSION 3.20)
project(app_pothole_tests LANGUAGES C)

enable_testing()
add_executable(test_pothole_state test_pothole_state.c ../pothole_state.c)
target_include_directories(test_pothole_state PRIVATE ../include)
target_compile_options(test_pothole_state PRIVATE -Wall -Wextra -Werror)
add_test(NAME pothole_state COMMAND test_pothole_state)

add_executable(test_pothole_overlay test_pothole_overlay.c ../pothole_overlay.c)
target_include_directories(test_pothole_overlay PRIVATE ../include)
target_compile_options(test_pothole_overlay PRIVATE -Wall -Wextra -Werror)
add_test(NAME pothole_overlay COMMAND test_pothole_overlay)
