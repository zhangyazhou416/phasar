# src/ -- core library objects (state/util/font layers; grows each phase).

# Font data generation (fonts/pgpack -> embedded C source + grfont.dat).
add_executable(pgpack font/pgpack.c)
set(PGPLOT_FONT_TXT "${CMAKE_CURRENT_SOURCE_DIR}/font/grfont.txt")
set(PGPLOT_FONT_DAT "${CMAKE_CURRENT_BINARY_DIR}/font/grfont.dat")
set(PGPLOT_FONT_GENC "${CMAKE_CURRENT_BINARY_DIR}/font/grfont_data.c")
add_custom_command(
  OUTPUT "${PGPLOT_FONT_DAT}" "${PGPLOT_FONT_GENC}"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "${CMAKE_CURRENT_BINARY_DIR}/font"
  COMMAND ${CMAKE_C_CROSSCOMPILING_EMULATOR}
          pgpack "${PGPLOT_FONT_TXT}" "${PGPLOT_FONT_DAT}" "${PGPLOT_FONT_GENC}"
  DEPENDS pgpack "${PGPLOT_FONT_TXT}"
  COMMENT "Packing Hershey font data"
  VERBATIM)
add_custom_target(pgplot_font_data DEPENDS "${PGPLOT_FONT_DAT}"
                                           "${PGPLOT_FONT_GENC}")
install(FILES "${PGPLOT_FONT_DAT}"
        DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/pgplot"
        COMPONENT runtime)
# Legacy location (pgplot5's PGPLOT_DIR).
install(FILES "${PGPLOT_FONT_DAT}"
        DESTINATION "lib/pgplot5"
        COMPONENT runtime)

set_source_files_properties("${PGPLOT_FONT_GENC}" PROPERTIES GENERATED TRUE)

set(PGPLOT_CORE_SOURCES
  pgstr.c
  pgsys.c
  pgstate.c
  font/pgfont.c
  "${PGPLOT_FONT_GENC}"
  grpckg/grinit.c
  grpckg/grexec.c
  grpckg/grpars.c
  grpckg/grdtyp.c
  grpckg/gropen.c
  grpckg/grslct.c
  grpckg/grclos.c
  grpckg/grterm.c
  grpckg/grbpic.c
  grpckg/grcurs.c
  grpckg/grepic.c
  grpckg/grpage.c
  grpckg/gretxt.c
  grpckg/grprom.c
  grpckg/grqcap.c
  grpckg/grarea.c
  grpckg/grsetc.c
  grpckg/grchsz.c
  grpckg/grsize.c
  grpckg/grtrn0.c
  grpckg/grtran.c
  grpckg/grqtyp.c
  grpckg/grqcol.c
  grpckg/grsci.c
  grpckg/grqci.c
  grpckg/grslw.c
  grpckg/grqlw.c
  grpckg/grsls.c
  grpckg/grqls.c
  grpckg/grsfnt.c
  grpckg/grqfnt.c
  grpckg/grscr.c
  grpckg/grsets.c
  grpckg/grfao.c
  grpckg/grskpb.c
  grpckg/grqdev.c
  grpckg/grscrl.c
  grpckg/grxrgb.c
  grpckg/grqcr.c
  grpckg/grimg.c
  sys/gruser.c
  sys/grdate.c
  sys/grgcom.c
  sys/grtter.c
  pg/pginit.c
  pg/pgnoto.c
  pg/pgopen.c
  pg/pgbeg.c
  pg/pgend.c
  pg/pgclos.c
  pg/pgslct.c
  pg/pgask.c
  pg/pgbbuf.c
  pg/pgebuf.c
  pg/pgupdt.c
  pg/pgpage.c
  pg/pgpanl.c
  pg/pgpap.c
  pg/pgsubp.c
  pg/pgsvp.c
  pg/pgvsiz.c
  pg/pgvstd.c
  pg/pgswin.c
  pg/pgvw.c
  pg/pgsch.c
  pg/pgset1.c
  pg/pgscrn.c
  pg/pgqset1.c
  pg/pgqvp.c
  pg/pgqinf.c
  pg/pgqdt.c
  grpckg/grmova.c
  grpckg/grlina.c
  grpckg/grmovr.c
  grpckg/grlinr.c
  grpckg/grlin0.c
  grpckg/grlin1.c
  grpckg/grlin2.c
  grpckg/grlin3.c
  grpckg/grclip.c
  grpckg/grclpl.c
  grpckg/grtxy0.c
  grpckg/grvct0.c
  grpckg/grvect.c
  grpckg/grfa.c
  grpckg/grpocl.c
  grpckg/grdot0.c
  grpckg/grdot1.c
  grpckg/grrec0.c
  grpckg/grrect.c
  grpckg/grmker.c
  grpckg/grsyxd.c
  grpckg/grsymk.c
  grpckg/grsymk_data.c
  grpckg/grsyds.c
  grpckg/grtext.c
  grpckg/grlen.c
  grpckg/grqtxt.c
  pg/pgdraw1.c
  pg/pgpoly.c
  pg/pghtch.c
  pg/pgrect.c
  pg/pgeras.c
  pg/pgtext1.c
  pg/pgnumb.c
  pg/pgqcs.c
  pg/pglen.c
  pg/pgtbox.c
  pg/pgcont.c
  pg/pgaxis.c
  pg/pgcons.c
  pg/pgcl.c
  pg/pgimage.c
  pg/pgqtxt.c
  pg/pgmisc3.c
  pg/pgmsg.c
  pg/pgenv.c
  pg/pgbox.c
  pg/pgbox1.c
  pg/pgerr.c
  pg/pghist.c
  pg/pghi2d.c
  pg/pgmisc2.c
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

add_library(pgplot_core OBJECT ${PGPLOT_CORE_SOURCES})
set_target_properties(pgplot_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_dependencies(pgplot_core pgplot_font_data)
target_include_directories(pgplot_core
  PUBLIC "${PROJECT_SOURCE_DIR}/include"
         "${PROJECT_BINARY_DIR}/include"
  PRIVATE "${PROJECT_SOURCE_DIR}/src"
          "${PROJECT_SOURCE_DIR}/include/pgplot")
# libm is separate on Unix; the CRT supplies the math functions on
# Windows (MSVC and MinGW both).
target_link_libraries(pgplot_core PUBLIC
  $<$<NOT:$<PLATFORM_ID:Windows>>:m>)
if(PNG_FOUND)
  target_include_directories(pgplot_core PUBLIC ${PNG_INCLUDE_DIRS})
endif()
if(X11_FOUND)
  target_include_directories(pgplot_core PUBLIC ${X11_INCLUDE_DIR})
endif()
if(SDL2_FOUND)
  target_include_directories(pgplot_core PUBLIC ${SDL2_INCLUDE_DIRS})
elseif(SDL2PC_FOUND)          # SDL2 found via pkg-config in the top level
  target_include_directories(pgplot_core PUBLIC ${SDL2PC_INCLUDE_DIRS})
endif()

# Optional FreeType: native (outline) text rasterization shared by the
# raster/window drivers (PNG, SDL, XW).  Without it they keep the
# Hershey stroke text.
find_package(Freetype QUIET)
if(FREETYPE_FOUND)
  target_compile_definitions(pgplot_core PRIVATE PN_HAVE_FREETYPE)
  target_sources(pgplot_core PRIVATE drivers/text_ft.c)
  target_include_directories(pgplot_core PUBLIC ${FREETYPE_INCLUDE_DIRS})
  message(STATUS "FreeType found: outline text enabled (PNG/SDL/XW)")
else()
  message(STATUS "FreeType not found: PNG/SDL/XW text falls back to Hershey strokes")
endif()

# Link libraries for the final targets: only from dependencies that
# were actually found (referencing e.g. ${FREETYPE_LIBRARIES} after a
# failed find_package yields a NOTFOUND variable and breaks the
# generate step).
set(PGPLOT_LINK_LIBS)
if(PNG_FOUND)
  list(APPEND PGPLOT_LINK_LIBS ${PNG_LIBRARIES})
endif()
if(SDL2_FOUND)
  list(APPEND PGPLOT_LINK_LIBS ${SDL2_LIBRARIES})
elseif(SDL2PC_FOUND)
  list(APPEND PGPLOT_LINK_LIBS ${SDL2PC_LIBRARIES})
endif()
if(X11_FOUND)
  list(APPEND PGPLOT_LINK_LIBS ${X11_LIBRARIES})
endif()
if(FREETYPE_FOUND)
  list(APPEND PGPLOT_LINK_LIBS ${FREETYPE_LIBRARIES})
endif()
if(NOT MSVC)
  target_compile_options(pgplot_core PRIVATE -Wall -W -Wno-unused-parameter)
endif()

set(PGPLOT_CORE_OBJECTS "$<TARGET_OBJECTS:pgplot_core>")

if(PGPLOT_BUILD_SHARED)
  add_library(pgplot SHARED ${PGPLOT_CORE_OBJECTS})
  set_target_properties(pgplot PROPERTIES
    OUTPUT_NAME pgplot
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PGPLOT_SOVERSION}
    # The API-compatibility surface (cpg* + pg*/gr* Fortran ABI) is
    # plain C; on Windows export it all without dllexport annotations
    # so the import library is generated at all.
    WINDOWS_EXPORT_ALL_SYMBOLS ON)
  # Consumers of the shared library declare the exported DATA symbols
  # dllimport (PGPLOT_DATA_IMPORT in pgstate.h/pgfont.h): the import
  # library offers only the __imp_ form for DATA exports.  Only affects
  # Windows; the header guards on _WIN32 too.
  target_compile_definitions(pgplot INTERFACE PGPLOT_DLL_IMPORTS)
  target_link_libraries(pgplot PRIVATE ${PGPLOT_LINK_LIBS})
  # Unix: libpgplot.so.N is a LIBRARY artifact.  Windows: the DLL is a
  # RUNTIME artifact (goes to bindir, where executables find it) and
  # the import library pgplot.lib is an ARCHIVE artifact (dev).
  install(TARGETS pgplot
          LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
          RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
          ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev)
endif()

if(PGPLOT_BUILD_STATIC)
  add_library(pgplot_static STATIC ${PGPLOT_CORE_OBJECTS})
  if(WIN32)
    # The DLL's import library occupies the pgplot.lib name; keep the
    # static archive distinct (Unix keeps the libpgplot.so/.a split).
    set(PGPLOT_STATIC_NAME pgplot_static)
  else()
    set(PGPLOT_STATIC_NAME pgplot)
  endif()
  set_target_properties(pgplot_static PROPERTIES
    OUTPUT_NAME "${PGPLOT_STATIC_NAME}"
    CLEAN_DIRECT_OUTPUT 1)
  target_link_libraries(pgplot_static PRIVATE ${PGPLOT_LINK_LIBS})
  install(TARGETS pgplot_static ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
          COMPONENT dev)
endif()

# Public headers only (internal state headers live alongside in
# include/pgplot/ but are NOT installed).
install(FILES "${PROJECT_SOURCE_DIR}/include/pgplot/driver.h"
              "${PROJECT_SOURCE_DIR}/include/pgplot/cpgplot.h"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/pgplot"
        COMPONENT dev)
# Legacy include location used by the distribution's pgplot5 package
# (programs built with just -I/usr/include and #include <cpgplot.h>).
install(FILES "${PROJECT_SOURCE_DIR}/include/pgplot/cpgplot.h"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
        COMPONENT dev)
