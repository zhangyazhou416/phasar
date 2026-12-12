include(Catch)

add_executable(phasar_unit_tests
    unit/test_mjd.cpp
    unit/test_aligned_buffer.cpp
    unit/test_extension.cpp
    unit/test_archive.cpp
    unit/test_log.cpp
    unit/test_psrfits.cpp
    unit/test_ops.cpp
    unit/test_rfi.cpp
    golden/test_golden_pam.cpp
)

target_link_libraries(phasar_unit_tests
    PRIVATE
        phasar::rfi
        phasar::ops
        phasar::io
        phasar::core
        CFITSIO::cfitsio
        phasar_warnings
        Catch2::Catch2WithMain
)

if(PHASAR_WITH_PGPLOT)
    target_sources(phasar_unit_tests PRIVATE unit/test_plot.cpp)
    target_link_libraries(phasar_unit_tests PRIVATE phasar::plot)
endif()

catch_discover_tests(phasar_unit_tests DISCOVERY_MODE PRE_TEST)
