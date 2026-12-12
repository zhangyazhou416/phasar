# [L0] phasar_core — Pure C++17 data model, MJD, extensions, and spdlog logging

set(PHASAR_CORE_SOURCES
    log.cpp
    mjd.cpp
    archive.cpp
)

if(NOT PHASAR_SPDLOG_SYSTEM)
    list(APPEND PHASAR_CORE_SOURCES $<TARGET_OBJECTS:phasar_spdlog_objs>)
endif()

add_library(phasar_core ${PHASAR_CORE_SOURCES})
add_library(phasar::core ALIAS phasar_core)

target_include_directories(phasar_core
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(phasar_core
    PUBLIC
        Threads::Threads
    PRIVATE
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)
if(PHASAR_SPDLOG_SYSTEM)
    target_link_libraries(phasar_core PRIVATE spdlog::spdlog)
endif()

set_target_properties(phasar_core PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME core
)

install(TARGETS phasar_core
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
