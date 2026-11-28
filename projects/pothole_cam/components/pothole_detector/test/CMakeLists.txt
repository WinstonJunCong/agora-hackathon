# Host test: cmake -S components/pothole_detector/test -B build-test-detector && cmake --build build-test-detector && ctest --test-dir build-test-detector
cmake_minimum_required(VERSION 3.20)
project(pothole_detector_tests LANGUAGES C)
enable_testing()
add_executable(test_roboflow_parse test_roboflow_parse.c ../roboflow_parse.c)
target_include_directories(test_roboflow_parse PRIVATE ../include ../../app_pothole/include)
target_compile_options(test_roboflow_parse PRIVATE -Wall -Wextra -Werror)
add_test(NAME roboflow_parse COMMAND test_roboflow_parse)
