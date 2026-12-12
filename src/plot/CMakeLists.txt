# [L4] phasar_plot — Publication & interactive plotting backed by vendored C11 PGPLOT

add_library(phasar_plot
    pg.cpp
    pgplot_canvas.cpp
    plotter.cpp
    $<TARGET_OBJECTS:phasar_pgplot_objs>
)
add_library(phasar::plot ALIAS phasar_plot)

target_include_directories(phasar_plot
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
        ${PHASAR_PGPLOT_INCLUDE_DIRS}
)

target_link_libraries(phasar_plot
    PUBLIC
        phasar::ops
        phasar::core
    PRIVATE
        ${PHASAR_PGPLOT_LINK_LIBS}
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_plot PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME plot
)

install(TARGETS phasar_plot
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)

install(FILES "${PROJECT_SOURCE_DIR}/third_party/pgplot/data/rgb.txt"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/phasar/pgplot"
    COMPONENT runtime
)
