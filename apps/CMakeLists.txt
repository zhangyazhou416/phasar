# [L4] Standalone Phasar CLI executables (source filename == executable name)

function(phasar_add_app NAME)
    add_executable(${NAME} ${NAME}.cpp)
    target_compile_definitions(${NAME} PRIVATE
        PHASAR_VERSION_STRING="${PROJECT_VERSION}"
    )
    target_link_libraries(${NAME}
        PRIVATE
            ${ARGN}
            phasar::core
            $<BUILD_INTERFACE:phasar_cli11>
            $<BUILD_INTERFACE:phasar_warnings>
            $<BUILD_INTERFACE:phasar_internal_logging>
    )
    install(TARGETS ${NAME}
        EXPORT phasarTargets
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
    )
endfunction()

phasar_add_app(psrinspect phasar::io $<BUILD_INTERFACE:phasar_json>)
phasar_add_app(psredit    phasar::io)
phasar_add_app(psrprocess phasar::ops phasar::io)
phasar_add_app(psrmerge   phasar::ops phasar::io)
phasar_add_app(psrcal    phasar::pol phasar::io)
phasar_add_app(psrdm     phasar::ops phasar::io)
phasar_add_app(psrsplit   phasar::ops phasar::io)
phasar_add_app(psrzap     phasar::rfi phasar::io)
phasar_add_app(psrrm      phasar::pol phasar::io)
phasar_add_app(psrtoa     phasar::timing phasar::io)

if(PHASAR_WITH_PGPLOT)
    phasar_add_app(psrplot phasar::plot phasar::io)
endif()
