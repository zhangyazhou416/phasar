# [L1] phasar_io — Codec registry, PSRFITS codec, and HDU extension handlers

add_library(phasar_io
    codec.cpp
    psrfits_hdu_handlers.cpp
    psrfits_codec.cpp
)
add_library(phasar::io ALIAS phasar_io)

target_include_directories(phasar_io
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(phasar_io
    PUBLIC
        phasar::core
    PRIVATE
        CFITSIO::cfitsio
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_io PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME io
)

install(TARGETS phasar_io
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
