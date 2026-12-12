# [L2] phasar_rfi — TimeFrequencyMask, median/IQR, and 2D SumThreshold excision

add_library(phasar_rfi
    mask.cpp
    median_iqr.cpp
    sum_threshold.cpp
)
add_library(phasar::rfi ALIAS phasar_rfi)

target_include_directories(phasar_rfi
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(phasar_rfi
    PUBLIC
        phasar::core
    PRIVATE
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_rfi PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME rfi
)

install(TARGETS phasar_rfi
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
