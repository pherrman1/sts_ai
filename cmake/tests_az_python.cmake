# Included from the root CMakeLists.txt (include(), so paths and CMAKE_CURRENT_* stay those of the root).
# CTest: Gen-2 (Amber self-play) Python tests without real self-play.

# Gen-2 (Amber self-play) Python tests that play no real self-play: fast trainer units, the dashboard, the
# native RunDriver on a fake net, the profile expander and the baseline builder. Label az-fast (see
# cmake/test_labels.cmake). A missing prerequisite exits 77, which CTest reports as skipped (SKIP_RETURN_CODE), not passed:
# without torch these modules error or skip every test.
set(STS_AZ_TORCH_PY_TESTS
    az_py_selfplay_replay:test_selfplay_replay
    az_py_selfplay_targets:test_selfplay_targets
    az_py_selfplay_report:test_selfplay_report
    az_py_selfplay_dashboard:test_selfplay_dashboard)
foreach(entry IN LISTS STS_AZ_TORCH_PY_TESTS)
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 name)
    list(GET parts 1 module)
    add_test(NAME ${name} COMMAND bash -c
        "python3 -c 'import torch' 2>/dev/null || { echo 'SKIP: torch missing'; exit 77; }; exec python3 ${CMAKE_SOURCE_DIR}/tests/${module}.py")
    set_tests_properties(${name} PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        SKIP_RETURN_CODE 77 LABELS "integration")
endforeach()
# The tests glob build/*/az_bench_native*.so (an optimized module first; tests/selfplay_testlib.py).
add_test(NAME az_py_run_driver COMMAND bash -c
    "ls build/*/az_bench_native*.so >/dev/null 2>&1 || { echo 'SKIP: az_bench_native not built'; exit 77; }; exec python3 ${CMAKE_SOURCE_DIR}/tests/test_az_run_driver_py.py")
set_tests_properties(az_py_run_driver PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    SKIP_RETURN_CODE 77 LABELS "integration")
# Frozen checkpoint / replay / manifest fixture (tests/fixtures/amber_compat_v1, tools/agent/make_compat_fixture.py):
# the current code still loads and reproduces it. No games. The script exits 77 without torch or az_bench_native.
add_test(NAME az_py_amber_compat COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_amber_compat.py)
set_tests_properties(az_py_amber_compat PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    SKIP_RETURN_CODE 77 LABELS "integration;needs-ml-python")
add_test(NAME az_py_sp_profile COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/test_sp_profile.py)
add_test(NAME az_py_baseline_build COMMAND python3 ${CMAKE_SOURCE_DIR}/tests/agent/test_baseline_build.py)
set_tests_properties(az_py_sp_profile az_py_baseline_build PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    LABELS "tooling")
