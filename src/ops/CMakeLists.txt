# [L2] phasar_ops — Batched FFT, phase rotation, dedispersion, scrunching, pipeline

add_library(phasar_ops
    fft.cpp
    rotate.cpp
    dispersion.cpp
    scrunch.cpp
    baseline.cpp
    profile_stats.cpp
    dynamic_spectrum.cpp
    archive_diff.cpp
    spectral_power.cpp
    frequency_offset.cpp
    dm_search.cpp
    period_offset.cpp
    smooth.cpp
    single_pulse.cpp
    combine.cpp
    pipeline.cpp
)
add_library(phasar::ops ALIAS phasar_ops)

target_include_directories(phasar_ops
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(phasar_ops
    PUBLIC
        phasar::core
    PRIVATE
        $<BUILD_INTERFACE:phasar_json>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

if(PHASAR_WITH_FFTW3)
    target_compile_definitions(phasar_ops PRIVATE PHASAR_USE_FFTW3)
    target_link_libraries(phasar_ops PRIVATE PkgConfig::FFTW3F)
else()
    target_link_libraries(phasar_ops PRIVATE $<BUILD_INTERFACE:phasar_pocketfft>)
endif()

if(PHASAR_HAS_OPENMP)
    target_link_libraries(phasar_ops PRIVATE OpenMP::OpenMP_CXX)
endif()

set_target_properties(phasar_ops PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME ops
)

install(TARGETS phasar_ops
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
