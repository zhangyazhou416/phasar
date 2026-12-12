include(Catch)

add_executable(phasar_unit_tests
    unit/test_mjd.cpp
    unit/test_aligned_buffer.cpp
    unit/test_extension.cpp
    unit/test_archive.cpp
    unit/test_log.cpp
    unit/test_psrfits.cpp
)

target_link_libraries(phasar_unit_tests
    PRIVATE
        phasar::io
        phasar::core
        CFITSIO::cfitsio
        phasar_warnings
        Catch2::Catch2WithMain
)

catch_discover_tests(phasar_unit_tests)
