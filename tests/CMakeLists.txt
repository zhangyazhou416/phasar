include(Catch)

add_executable(phasar_unit_tests
    unit/test_mjd.cpp
    unit/test_aligned_buffer.cpp
    unit/test_extension.cpp
    unit/test_archive.cpp
    unit/test_log.cpp
    unit/test_psrfits.cpp
    unit/test_ops.cpp
    unit/test_profile_stats.cpp
    unit/test_dynamic_spectrum.cpp
    unit/test_archive_diff.cpp
    unit/test_spectral_power.cpp
    unit/test_frequency_offset.cpp
    unit/test_reception.cpp
    unit/test_period_offset.cpp
    unit/test_smooth.cpp
    unit/test_single_pulse.cpp
    unit/test_rfi.cpp
    unit/test_timing.cpp
    unit/test_timing_fit.cpp
    unit/test_jpl_ephemeris.cpp
    unit/test_predict.cpp
    unit/test_pol.cpp
    unit/test_calibrator.cpp
    golden/test_golden_pam.cpp
    golden/test_golden_toa.cpp
)

target_link_libraries(phasar_unit_tests
    PRIVATE
        phasar::timing
        phasar::pol
        phasar::rfi
        phasar::ops
        phasar::io
        phasar::core
        CFITSIO::cfitsio
        phasar_warnings
        Catch2::Catch2WithMain
)

# Tests exercise the internal PHASAR_LOG_* / PHASAR_THROW macros, which live
# in the source tree only (not installed) — grant the include path and the
# vendored spdlog headers they pull in.
target_include_directories(phasar_unit_tests
    PRIVATE
        ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(phasar_unit_tests PRIVATE $<BUILD_INTERFACE:phasar_internal_logging>)

# Vendored data files referenced by the tests (JPL SPK ephemeris).
target_compile_definitions(phasar_unit_tests PRIVATE
    PHASAR_EPHEMERIS_DIR="${CMAKE_SOURCE_DIR}/third_party/ephemeris"
)

if(PHASAR_WITH_PGPLOT)
    target_sources(phasar_unit_tests PRIVATE unit/test_plot.cpp)
    target_link_libraries(phasar_unit_tests PRIVATE phasar::plot)
endif()

catch_discover_tests(phasar_unit_tests DISCOVERY_MODE PRE_TEST)

# Python bindings smoke test (runs against the build tree via PYTHONPATH).
# Skipped under sanitizers: an ASan-instrumented extension module cannot be
# loaded by a plain (non-sanitized) Python interpreter. Also skipped when the
# interpreter lacks numpy — the smoke test exercises the zero-copy NumPy
# views, which cannot run without it.
if(PHASAR_BUILD_PYTHON AND NOT PHASAR_ENABLE_SANITIZERS)
    # The interpreter variable lives in the python/ subdirectory scope.
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    execute_process(
        COMMAND ${Python3_EXECUTABLE} -c "import numpy"
        RESULT_VARIABLE phasar_numpy_result
        OUTPUT_QUIET ERROR_QUIET
    )
    if(phasar_numpy_result EQUAL 0)
        add_test(
            NAME python_bindings
            COMMAND ${CMAKE_COMMAND} -E env
                PYTHONPATH=${CMAKE_SOURCE_DIR}/python:${CMAKE_BINARY_DIR}/python:$ENV{PYTHONPATH}
                ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/python/test_bindings.py
        )
    else()
        message(STATUS "numpy not available for ${Python3_EXECUTABLE} - skipping python_bindings test")
    endif()
endif()

# Integration test: full CLI pipeline chain. The build tree is passed
# explicitly so the script works for any -B directory (preset or CI layout).
if(NOT PHASAR_ENABLE_SANITIZERS)
    add_test(
        NAME integration_pipeline
        COMMAND ${CMAKE_SOURCE_DIR}/tests/integration/test_pipeline.sh
    )
    set_tests_properties(integration_pipeline PROPERTIES
        ENVIRONMENT "PHASAR_BUILD_DIR=${CMAKE_BINARY_DIR}"
    )
endif()
