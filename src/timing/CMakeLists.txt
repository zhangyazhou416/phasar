# [L3] phasar_timing — Polyco/Chebyshev predictors, Fourier-domain TOA fitting, .tim output

add_library(phasar_timing
    polyco.cpp
    chebyshev.cpp
    predictor.cpp
    fourier_shift.cpp
    toa.cpp
    fit.cpp
    jpl_ephemeris.cpp
    tdb_series.cpp
    par.cpp
    predict.cpp
    mtm.cpp
)
add_library(phasar::timing ALIAS phasar_timing)

target_include_directories(phasar_timing
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(phasar_timing
    PUBLIC
        phasar::ops
        phasar::core
    PRIVATE
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_timing PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME timing
)

install(TARGETS phasar_timing
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)

# Planetary ephemeris data used by psrpredict.
install(FILES "${PROJECT_SOURCE_DIR}/third_party/ephemeris/de421.bsp"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/phasar/ephemeris"
    COMPONENT runtime
)
