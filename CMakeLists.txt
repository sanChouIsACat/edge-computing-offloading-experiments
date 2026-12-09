cmake_minimum_required(VERSION 3.16)

project(nes_exps_offline LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_CXX_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FORTRAN OFF CACHE BOOL "" FORCE)
set(CSHARP OFF CACHE BOOL "" FORCE)
set(PYTHON_BUILD_SETUP OFF CACHE BOOL "" FORCE)
set(HIGHS_COVERAGE OFF CACHE BOOL "" FORCE)
set(ZLIB ON CACHE BOOL "" FORCE)
FetchContent_Declare(
  highs
  GIT_REPOSITORY https://github.com/ERGO-Code/HiGHS.git
  GIT_TAG v1.11.0
)
FetchContent_MakeAvailable(highs)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

add_library(offline_core
  src/core/Evaluation.cpp
  src/core/Legality.cpp
  src/core/Topology.cpp
  src/core/OperatorGraph.cpp
  src/algorithms/mgpa/MGPAPlacement.cpp
  src/algorithms/ilp/IlpPlacement.cpp
  src/algorithms/baselines/Baselines.cpp
)
target_include_directories(offline_core PUBLIC src)
target_include_directories(offline_core SYSTEM PRIVATE ${highs_SOURCE_DIR}/highs ${highs_BINARY_DIR})
target_link_libraries(offline_core PUBLIC highs::highs)
target_compile_options(offline_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(kernel
  src/kernel/main.cpp
  src/kernel/InstanceIO.cpp
)
target_link_libraries(kernel PRIVATE offline_core)
target_compile_options(kernel PRIVATE -Wall -Wextra -Wpedantic)

enable_testing()

add_executable(offline_tests
  tests/main.cpp
  tests/MGPAPlacementTest.cpp
  tests/EvaluationTest.cpp
  tests/IlpTest.cpp
  tests/BaselinesTest.cpp
)
target_link_libraries(offline_tests PRIVATE offline_core)
target_compile_options(offline_tests PRIVATE -Wall -Wextra -Wpedantic)

add_test(NAME offline_tests COMMAND offline_tests)
