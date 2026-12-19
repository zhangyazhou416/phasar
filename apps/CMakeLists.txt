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
phasar_add_app(psrstat   phasar::ops phasar::io)
phasar_add_app(psrflux   phasar::pol phasar::io)
phasar_add_app(psrdiff   phasar::ops phasar::io)
phasar_add_app(psrsp    phasar::pol phasar::io)
phasar_add_app(psrdnu   phasar::pol phasar::io)
phasar_add_app(psrreslice phasar::ops phasar::io)
phasar_add_app(psrpac    phasar::pol phasar::io phasar_json)
phasar_add_app(psrsh     phasar::rfi phasar::pol phasar::io)
phasar_add_app(psrsmooth phasar::pol phasar::io)
phasar_add_app(psrmerge   phasar::ops phasar::io)
phasar_add_app(psrcal    phasar::pol phasar::io)
phasar_add_app(psrdm     phasar::pol phasar::ops phasar::io)
phasar_add_app(psrspa    phasar::ops phasar::io)
phasar_add_app(psrpca    phasar::ops phasar::io)
phasar_add_app(psrsplit   phasar::ops phasar::io)
phasar_add_app(psrzap     phasar::rfi phasar::io)
phasar_add_app(psrover    phasar::io)
phasar_add_app(psrfix_single phasar::ops phasar::io)
phasar_add_app(psrcull    phasar::pol phasar::ops phasar::io)
phasar_add_app(psrzap_periodic phasar::io)
phasar_add_app(psrdiffdelay phasar::pol phasar::ops phasar::io)
phasar_add_app(psrpol     phasar::pol phasar::io)
phasar_add_app(psr4th     phasar::pol phasar::io)
phasar_add_app(psrstability phasar::pol phasar::ops phasar::io)
phasar_add_app(psrwhite   phasar::ops phasar::io)
phasar_add_app(psrmodel   phasar::pol phasar::io)
phasar_add_app(psrwt      phasar::pol phasar::ops phasar::io)
phasar_add_app(psrrm      phasar::pol phasar::io)
phasar_add_app(psrtoa     phasar::timing phasar::io)
phasar_add_app(psrfit     phasar::timing phasar::io)
phasar_add_app(psrpredict phasar::timing phasar::io)
target_compile_definitions(psrpredict PRIVATE
    PHASAR_DEFAULT_EPHEMERIS="${PROJECT_SOURCE_DIR}/third_party/ephemeris/de421.bsp"
)

# psrgui — Dear ImGui + ImPlot interactive workbench (special: links GUI libs)
if(PHASAR_WITH_GUI)
    add_executable(psrgui psrgui.cpp $<TARGET_OBJECTS:phasar_gui_objs>)
    set_target_properties(psrgui PROPERTIES
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON
    )
    target_compile_definitions(psrgui PRIVATE
        PHASAR_VERSION_STRING="${PROJECT_VERSION}"
    )
    target_include_directories(psrgui PRIVATE
        ${PROJECT_SOURCE_DIR}/src
        ${PHASAR_GUI_INCLUDE_DIRS}
    )
    target_link_libraries(psrgui PRIVATE
        phasar::rfi phasar::ops phasar::io phasar::core
        ${PHASAR_GUI_LINK_LIBS} ${OPENGL_LIBRARIES}
        $<BUILD_INTERFACE:phasar_cli11>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
    )
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(psrgui PRIVATE -Wno-array-bounds -Wno-stringop-overread)
    endif()
    install(TARGETS psrgui
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
    )
endif()

if(PHASAR_WITH_PGPLOT)
    phasar_add_app(psrplot phasar::plot phasar::io)
    phasar_add_app(psrpazi phasar::plot phasar::io)
endif()
