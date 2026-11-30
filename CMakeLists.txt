cmake_minimum_required(VERSION 3.19)
project(
        sts_lightspeed
        VERSION 0.1
        DESCRIPTION "High Performance, rng accurate implementation of Slay the Spire with tools for tree search and ml."
        LANGUAGES CXX)

find_package(OpenSSL QUIET COMPONENTS Crypto)
if(NOT OpenSSL_FOUND)
    message(STATUS "OpenSSL Crypto not found; non-CTM targets remain available, CTM runtime targets require OpenSSL")
endif()
function(link_ctm_crypto target)
    if(OpenSSL_FOUND)
        target_link_libraries(${target} PRIVATE OpenSSL::Crypto)
    endif()
endfunction()

enable_testing()

file (GLOB_RECURSE sts_lightspeed_SOURCES CONFIGURE_DEPENDS "src/*.cpp")

set(CMAKE_CXX_STANDARD 20)
add_compile_options(
    -Wno-shift-count-overflow
    -fopenmp
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:Release>:-flto>)
add_link_options(
    -fopenmp
    $<$<CONFIG:Release>:-flto>)

# The policy MLP (Silver prior playouts take its argmax) and its exactness test
# must not fuse a*b+c into an FMA, or play changes on a build with FMA enabled
# (e.g. -march=native); the presets already pass -mno-fma or have no FMA.
set_source_files_properties(src/sim/search/CombatValueNet.cpp tests/policy_mlp_exact_test.cpp
    PROPERTIES COMPILE_OPTIONS -ffp-contract=off)

include(cmake/GccPgo.cmake)

add_subdirectory(json)

# Targets, then CTest registrations in their original order, then the label lists (cmake/test_labels.cmake
# must stay last).
include(cmake/targets_core.cmake)
include(cmake/targets_python_modules.cmake)
include(cmake/targets_az_bench.cmake)
include(cmake/targets_engine_regressions.cmake)
include(cmake/targets_one_combat.cmake)
include(cmake/targets_unit_test.cmake)
include(cmake/tests_core_search.cmake)
include(cmake/tests_az_amber.cmake)
include(cmake/tests_engine_regressions.cmake)
include(cmake/tests_one_combat.cmake)
include(cmake/tests_unit_tooling.cmake)
include(cmake/tests_research_repro.cmake)
include(cmake/tests_unit_ctm_selftests.cmake)
include(cmake/tests_ooc_ctm_integration.cmake)
include(cmake/tests_az_python.cmake)
include(cmake/test_labels.cmake)
