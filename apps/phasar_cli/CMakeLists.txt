# [L4] phasar_cli — Unified command-line interface

add_executable(phasar_cli
    main.cpp
    cmd_inspect.cpp
    cmd_edit.cpp
    cmd_process.cpp
    cmd_merge_split.cpp
    cmd_zap.cpp
)

set_target_properties(phasar_cli PROPERTIES OUTPUT_NAME phasar)

target_compile_definitions(phasar_cli PRIVATE
    PHASAR_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(phasar_cli
    PRIVATE
        phasar::rfi
        phasar::ops
        phasar::io
        phasar::core
        $<BUILD_INTERFACE:phasar_cli11>
        $<BUILD_INTERFACE:phasar_json>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

if(PHASAR_WITH_PGPLOT)
    target_sources(phasar_cli PRIVATE cmd_plot.cpp)
    target_compile_definitions(phasar_cli PRIVATE PHASAR_HAS_PGPLOT=1)
    target_link_libraries(phasar_cli PRIVATE phasar::plot)
endif()

install(TARGETS phasar_cli
    EXPORT phasarTargets
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)
