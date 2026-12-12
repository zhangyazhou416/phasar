# VendoredPGPLOT.cmake — Compiles offline third_party/pgplot (C11 rewrite)
# as an OBJECT library embedded cleanly into phasar_plot without polluting
# Phasar's install tree, CPack config, or system libpgplot/giza.

set(_PG_SRC_ROOT "${PHASAR_THIRD_PARTY_DIR}/pgplot")
set(_PG_BIN_ROOT "${CMAKE_BINARY_DIR}/_deps/pgplot")

file(READ "${_PG_SRC_ROOT}/VERSION" _PG_VER_RAW)
string(STRIP "${_PG_VER_RAW}" _PG_VERSION)

# Probe optional runtime drivers (each gracefully disables if absent).
set(_PG_WITH_X11 0)
set(_PG_WITH_SDL 0)
set(_PG_WITH_PNG 0)
set(_PG_WITH_WG  0)
set(PHASAR_PGPLOT_LINK_LIBS)
set(_PG_EXTRA_INCLUDES)

if(WIN32)
    set(_PG_WITH_WG 1)
endif()

find_package(PNG QUIET)
if(PNG_FOUND)
    set(_PG_WITH_PNG 1)
    list(APPEND _PG_EXTRA_INCLUDES ${PNG_INCLUDE_DIRS})
    list(APPEND PHASAR_PGPLOT_LINK_LIBS ${PNG_LIBRARIES})
endif()

find_package(SDL2 QUIET)
if(SDL2_FOUND)
    set(_PG_WITH_SDL 1)
    list(APPEND _PG_EXTRA_INCLUDES ${SDL2_INCLUDE_DIRS})
    list(APPEND PHASAR_PGPLOT_LINK_LIBS ${SDL2_LIBRARIES})
elseif(PkgConfig_FOUND)
    pkg_check_modules(_PG_SDL2 QUIET sdl2)
    if(_PG_SDL2_FOUND)
        set(_PG_WITH_SDL 1)
        list(APPEND _PG_EXTRA_INCLUDES ${_PG_SDL2_INCLUDE_DIRS})
        list(APPEND PHASAR_PGPLOT_LINK_LIBS ${_PG_SDL2_LIBRARIES})
    endif()
endif()

find_package(X11 QUIET)
if(X11_FOUND)
    set(_PG_WITH_X11 1)
    list(APPEND _PG_EXTRA_INCLUDES ${X11_INCLUDE_DIR})
    list(APPEND PHASAR_PGPLOT_LINK_LIBS ${X11_LIBRARIES})
endif()

find_package(Freetype QUIET)
set(_PG_HAVE_FREETYPE FALSE)
if(FREETYPE_FOUND)
    set(_PG_HAVE_FREETYPE TRUE)
    list(APPEND _PG_EXTRA_INCLUDES ${FREETYPE_INCLUDE_DIRS})
    list(APPEND PHASAR_PGPLOT_LINK_LIBS ${FREETYPE_LIBRARIES})
endif()

if(NOT WIN32)
    list(APPEND PHASAR_PGPLOT_LINK_LIBS m)
endif()

# Generate pgplot_config.h in a scoped function so PROJECT_VERSION isn't overwritten (CMake >= 3.18).
function(_phasar_configure_pgplot_header)
    set(PROJECT_VERSION "${_PG_VERSION}")
    set(PGPLOT_DATA_DIR "${CMAKE_INSTALL_FULL_DATADIR}/phasar/pgplot/")
    set(PGPLOT_WITH_X11 ${_PG_WITH_X11})
    set(PGPLOT_WITH_SDL ${_PG_WITH_SDL})
    set(PGPLOT_WITH_PNG ${_PG_WITH_PNG})
    set(PGPLOT_WITH_WG  ${_PG_WITH_WG})
    configure_file(
        "${_PG_SRC_ROOT}/cmake/pgplot_config.h.in"
        "${_PG_BIN_ROOT}/include/pgplot/pgplot_config.h"
        @ONLY
    )
endfunction()
_phasar_configure_pgplot_header()

# Build pgpack tool to generate embedded Hershey font C table
add_executable(phasar_pgpack "${_PG_SRC_ROOT}/src/font/pgpack.c")
set_target_properties(phasar_pgpack PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

set(_PG_FONT_TXT  "${_PG_SRC_ROOT}/src/font/grfont.txt")
set(_PG_FONT_DAT  "${_PG_BIN_ROOT}/font/grfont.dat")
set(_PG_FONT_GENC "${_PG_BIN_ROOT}/font/grfont_data.c")

add_custom_command(
    OUTPUT "${_PG_FONT_DAT}" "${_PG_FONT_GENC}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_PG_BIN_ROOT}/font"
    COMMAND $<TARGET_FILE:phasar_pgpack> "${_PG_FONT_TXT}" "${_PG_FONT_DAT}" "${_PG_FONT_GENC}"
    DEPENDS phasar_pgpack "${_PG_FONT_TXT}"
    COMMENT "Packing vendored PGPLOT Hershey font table"
    VERBATIM
)
set_source_files_properties("${_PG_FONT_GENC}" PROPERTIES GENERATED TRUE)

set(_PG_SRC_REL
    pgstr.c pgsys.c pgstate.c
    font/pgfont.c
    grpckg/grinit.c grpckg/grexec.c grpckg/grpars.c grpckg/grdtyp.c
    grpckg/gropen.c grpckg/grslct.c grpckg/grclos.c grpckg/grterm.c
    grpckg/grbpic.c grpckg/grcurs.c grpckg/grepic.c grpckg/grpage.c
    grpckg/gretxt.c grpckg/grprom.c grpckg/grqcap.c grpckg/grarea.c
    grpckg/grsetc.c grpckg/grchsz.c grpckg/grsize.c grpckg/grtrn0.c
    grpckg/grtran.c grpckg/grqtyp.c grpckg/grqcol.c grpckg/grsci.c
    grpckg/grqci.c grpckg/grslw.c grpckg/grqlw.c grpckg/grsls.c
    grpckg/grqls.c grpckg/grsfnt.c grpckg/grqfnt.c grpckg/grscr.c
    grpckg/grsets.c grpckg/grfao.c grpckg/grskpb.c grpckg/grqdev.c
    grpckg/grscrl.c grpckg/grxrgb.c grpckg/grqcr.c grpckg/grimg.c
    sys/gruser.c sys/grdate.c sys/grgcom.c sys/grtter.c
    pg/pginit.c pg/pgnoto.c pg/pgopen.c pg/pgbeg.c pg/pgend.c
    pg/pgclos.c pg/pgslct.c pg/pgask.c pg/pgbbuf.c pg/pgebuf.c
    pg/pgupdt.c pg/pgpage.c pg/pgpanl.c pg/pgpap.c pg/pgsubp.c
    pg/pgsvp.c pg/pgvsiz.c pg/pgvstd.c pg/pgswin.c pg/pgvw.c
    pg/pgsch.c pg/pgset1.c pg/pgscrn.c pg/pgqset1.c pg/pgqvp.c
    pg/pgqinf.c pg/pgqdt.c
    grpckg/grmova.c grpckg/grlina.c grpckg/grmovr.c grpckg/grlinr.c
    grpckg/grlin0.c grpckg/grlin1.c grpckg/grlin2.c grpckg/grlin3.c
    grpckg/grclip.c grpckg/grclpl.c grpckg/grtxy0.c grpckg/grvct0.c
    grpckg/grvect.c grpckg/grfa.c grpckg/grpocl.c grpckg/grdot0.c
    grpckg/grdot1.c grpckg/grrec0.c grpckg/grrect.c grpckg/grmker.c
    grpckg/grsyxd.c grpckg/grsymk.c grpckg/grsymk_data.c grpckg/grsyds.c
    grpckg/grtext.c grpckg/grlen.c grpckg/grqtxt.c
    pg/pgdraw1.c pg/pgpoly.c pg/pghtch.c pg/pgrect.c pg/pgeras.c
    pg/pgtext1.c pg/pgnumb.c pg/pgqcs.c pg/pglen.c pg/pgtbox.c
    pg/pgcont.c pg/pgaxis.c pg/pgcons.c pg/pgcl.c pg/pgimage.c
    pg/pgqtxt.c pg/pgmisc3.c pg/pgmsg.c pg/pgenv.c pg/pgbox.c
    pg/pgbox1.c pg/pgerr.c pg/pghist.c pg/pghi2d.c pg/pgmisc2.c
    cpg/cpgplot.c
    drivers/null/nuldriv.c
    drivers/ps/psdriv.c
    drivers/png/pndriv.c
    drivers/sdl/sdldriv.c
    drivers/pdf/pdfdriv.c
    drivers/xw/xwdriv.c
    drivers/ppm/ppdriv.c
    drivers/gif/gidriv.c
    drivers/latex/lxdriv.c
    drivers/cgm/cgdriv.c
    drivers/win/wgdriv.c
    drivers/registry.c
)

set(_PG_SOURCES "${_PG_FONT_GENC}")
foreach(_f IN LISTS _PG_SRC_REL)
    list(APPEND _PG_SOURCES "${_PG_SRC_ROOT}/src/${_f}")
endforeach()
if(_PG_HAVE_FREETYPE)
    list(APPEND _PG_SOURCES "${_PG_SRC_ROOT}/src/drivers/text_ft.c")
endif()

add_library(phasar_pgplot_objs OBJECT ${_PG_SOURCES})
set_target_properties(phasar_pgplot_objs PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(phasar_pgplot_objs
    PUBLIC
        $<BUILD_INTERFACE:${_PG_SRC_ROOT}/include>
        $<BUILD_INTERFACE:${_PG_BIN_ROOT}/include>
    PRIVATE
        "${_PG_SRC_ROOT}/src"
        "${_PG_SRC_ROOT}/include/pgplot"
        ${_PG_EXTRA_INCLUDES}
)

if(_PG_HAVE_FREETYPE)
    target_compile_definitions(phasar_pgplot_objs PRIVATE PN_HAVE_FREETYPE)
endif()

if(NOT MSVC)
    target_compile_options(phasar_pgplot_objs PRIVATE -Wno-unused-parameter)
endif()

set(PHASAR_PGPLOT_INCLUDE_DIRS
    "${_PG_SRC_ROOT}/include"
    "${_PG_SRC_ROOT}/include/pgplot"
    "${_PG_BIN_ROOT}/include"
)

message(STATUS
    "Phasar: vendored C11 PGPLOT ${_PG_VERSION} enabled "
    "(SDL=${_PG_WITH_SDL} PNG=${_PG_WITH_PNG} X11=${_PG_WITH_X11} FreeType=${_PG_HAVE_FREETYPE})")
