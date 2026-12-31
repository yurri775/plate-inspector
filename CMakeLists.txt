cmake_minimum_required(VERSION 3.20)
project(plate_inspector VERSION 0.2.0 LANGUAGES CXX)

find_package(Threads REQUIRED)
add_executable(inspect src/main.cpp src/video.cpp)
target_link_libraries(inspect PRIVATE Threads::Threads)
target_compile_features(inspect PRIVATE cxx_std_20)
set_target_properties(inspect PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
  target_compile_options(inspect PRIVATE /W4 /permissive-)
else()
  target_compile_options(inspect PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME inspection_cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_demo.py"
      "$<TARGET_FILE:inspect>" "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME video_cli
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_video.py"
      "$<TARGET_FILE:inspect>" "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
