# [L3] phasar_pol — Coherence/Stokes conversion, Faraday correction, RM synthesis

add_library(phasar_pol
    calibrator.cpp
    stokes.cpp
    faraday.cpp
    reception.cpp
    flux_cal.cpp
)
add_library(phasar::pol ALIAS phasar_pol)

target_include_directories(phasar_pol
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(phasar_pol
    PUBLIC
        phasar::ops
        phasar::core
    PRIVATE
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_pol PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME pol
)

install(TARGETS phasar_pol
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
