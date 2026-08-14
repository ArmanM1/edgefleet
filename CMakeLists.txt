cmake_minimum_required(VERSION 3.20)

project(edgefleet VERSION 0.1.0 LANGUAGES CXX)

option(EDGEFLEET_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(EDGEFLEET_ENABLE_TSAN "Enable ThreadSanitizer (run separately from ASan)" OFF)
option(EDGEFLEET_BUILD_TESTS "Build EdgeFleet tests" ON)

if(EDGEFLEET_ENABLE_SANITIZERS AND EDGEFLEET_ENABLE_TSAN)
  message(FATAL_ERROR "ASan/UBSan and TSan must be configured in separate builds")
endif()

add_library(edgefleet_core
  src/types.cpp
  src/planner.cpp
  src/event_log.cpp
  src/scenario.cpp
  src/engine.cpp
  src/replay.cpp
)

target_include_directories(edgefleet_core PUBLIC include)
target_compile_features(edgefleet_core PUBLIC cxx_std_20)
target_compile_definitions(edgefleet_core PUBLIC EDGEFLEET_VERSION="${PROJECT_VERSION}")

if(MSVC)
  target_compile_options(edgefleet_core PRIVATE /W4 /permissive-)
else()
  target_compile_options(edgefleet_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
endif()

if(EDGEFLEET_ENABLE_SANITIZERS AND NOT MSVC)
  target_compile_options(edgefleet_core PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(edgefleet_core PUBLIC -fsanitize=address,undefined)
endif()

if(EDGEFLEET_ENABLE_TSAN AND NOT MSVC)
  target_compile_options(edgefleet_core PUBLIC -fsanitize=thread -fno-omit-frame-pointer)
  target_link_options(edgefleet_core PUBLIC -fsanitize=thread)
endif()

add_executable(edgefleet app/main.cpp)
target_link_libraries(edgefleet PRIVATE edgefleet_core)

if(EDGEFLEET_BUILD_TESTS)
  enable_testing()
  add_executable(edgefleet_tests tests/test_main.cpp)
  target_link_libraries(edgefleet_tests PRIVATE edgefleet_core)
  add_test(NAME edgefleet_tests COMMAND edgefleet_tests)
endif()

install(TARGETS edgefleet RUNTIME DESTINATION bin)
