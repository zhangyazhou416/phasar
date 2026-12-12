# PGPLOT -- C11 rewrite of PGPLOT 5.2.2 (API compatible: cpg* + Fortran ABI).
# See DESIGN.md for the architecture and phase plan.
cmake_minimum_required(VERSION 3.16)

# The rewrite's own version (independent of the API baseline 5.2.2),
# kept in a root VERSION file so other tooling can read it without
# parsing CMake.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PGPLOT_PROJECT_VERSION)
string(STRIP "${PGPLOT_PROJECT_VERSION}" PGPLOT_PROJECT_VERSION)
project(pgplot VERSION ${PGPLOT_PROJECT_VERSION} LANGUAGES C)

include(GNUInstallDirs)
include(CTest)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(PGPLOT_SOVERSION 0)

option(PGPLOT_BUILD_SHARED "Build shared library" ON)
option(PGPLOT_BUILD_STATIC "Build static library" ON)
option(PGPLOT_FORTRAN_ABI  "Export pg*/gr* Fortran ABI symbols" ON)
option(PGPLOT_WITH_X11     "Build X11 drivers if available" ON)
option(PGPLOT_WITH_SDL     "Build unified SDL2 window driver if available" ON)
option(PGPLOT_WITH_PNG     "Build PNG driver if libpng is available" ON)
option(PGPLOT_BUILD_EXAMPLES "Build example programs" ON)

# Dependency probes (drivers attach in later phases; switches reflect
# availability in pgplot_config.h already).
set(PGPLOT_WITH_X11_VALUE 0)
set(PGPLOT_WITH_SDL_VALUE 0)
set(PGPLOT_WITH_PNG_VALUE 0)
# The /WG window driver needs nothing beyond the Win32 API headers
# every Windows compiler ships, so it is always available there.
set(PGPLOT_WITH_WG_VALUE 0)
if(WIN32)
  set(PGPLOT_WITH_WG_VALUE 1)
  message(STATUS "Win32 GDI available: /WG window driver enabled")
endif()
if(PGPLOT_WITH_X11)
  find_package(X11 QUIET)
  if(X11_FOUND)
    set(PGPLOT_WITH_X11_VALUE 1)
    message(STATUS "X11 found: ${X11_X11_LIB}")
  else()
    message(STATUS "X11 not found: X11 drivers disabled")
  endif()
endif()
if(PGPLOT_WITH_SDL)
  find_package(SDL2 QUIET)
  if(SDL2_FOUND OR TARGET SDL2::SDL2)
    set(PGPLOT_WITH_SDL_VALUE 1)
    message(STATUS "SDL2 found")
  else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
      pkg_check_modules(SDL2PC QUIET sdl2)
      if(SDL2PC_FOUND)
        set(PGPLOT_WITH_SDL_VALUE 1)
        message(STATUS "SDL2 found via pkg-config: ${SDL2PC_VERSION}")
      endif()
    endif()
    message(STATUS "SDL2 not found: /SDL driver disabled")
  endif()
endif()
if(PGPLOT_WITH_PNG)
  find_package(PNG QUIET)
  if(PNG_FOUND)
    set(PGPLOT_WITH_PNG_VALUE 1)
    message(STATUS "libpng found: ${PNG_VERSION_STRING}")
  else()
    message(STATUS "libpng not found: PNG driver disabled")
  endif()
endif()

# Run-time data directory, mirroring the original DEFDIR
# ($(libexecdir)/pgplot, trailing slash included).
set(PGPLOT_DATA_DIR "${CMAKE_INSTALL_FULL_LIBEXECDIR}/pgplot/")

set(PGPLOT_WITH_X11 ${PGPLOT_WITH_X11_VALUE})
set(PGPLOT_WITH_SDL ${PGPLOT_WITH_SDL_VALUE})
set(PGPLOT_WITH_PNG ${PGPLOT_WITH_PNG_VALUE})
set(PGPLOT_WITH_WG ${PGPLOT_WITH_WG_VALUE})
configure_file(cmake/pgplot_config.h.in
  "${PROJECT_BINARY_DIR}/include/pgplot/pgplot_config.h" @ONLY)

add_subdirectory(src)

# libcpgplot compatibility: the cpg* wrappers are compiled directly
# into libpgplot. A libcpgplot.so symlink keeps existing -lcpgplot
# build scripts working (two-library layout preserved at link time).
# Symlinks need Unix semantics; on Windows the import library already
# links as -lpgplot and the cpg* entry points live in pgplot.lib.
if(PGPLOT_BUILD_SHARED AND UNIX)
  install(CODE "
    set(LIBDIR \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}\")
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink
      libpgplot.so.${PGPLOT_SOVERSION}
      \"\${LIBDIR}/libcpgplot.so.${PGPLOT_SOVERSION}\")
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink
      libcpgplot.so.${PGPLOT_SOVERSION}
      \"\${LIBDIR}/libcpgplot.so\")
  " COMPONENT runtime)
endif()


# Drop-in compatibility with the distribution's pgplot5 package:
# upstream sonames (.so.5) for already-linked binaries, and the
# libcpgplot.a static name.
if(PGPLOT_BUILD_SHARED AND UNIX)
  install(CODE "
    set(LIBDIR \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}\")
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink
      libpgplot.so.${PGPLOT_SOVERSION} \"\${LIBDIR}/libpgplot.so.5\")
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink
      libcpgplot.so.${PGPLOT_SOVERSION} \"\${LIBDIR}/libcpgplot.so.5\")
    execute_process(COMMAND \"${CMAKE_COMMAND}\" -E create_symlink
      libpgplot.a \"\${LIBDIR}/libcpgplot.a\")
  " COMPONENT runtime)
endif()

# Link target for internal consumers (tests, examples).
if(PGPLOT_BUILD_SHARED)
  set(PGPLOT_LINK_TARGET pgplot)
else()
  set(PGPLOT_LINK_TARGET pgplot_static)
endif()

if(PGPLOT_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# Data files (color-name database; grfont.dat is installed by src/).
install(FILES "${PROJECT_SOURCE_DIR}/data/rgb.txt"
        DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/pgplot"
        COMPONENT runtime)
# Legacy data directory used by the distribution's pgplot5 package
# (PGPLOT_DIR=/usr/lib/pgplot5).
install(FILES "${PROJECT_SOURCE_DIR}/data/rgb.txt"
        DESTINATION "lib/pgplot5"
        COMPONENT runtime)

# pkg-config (FLIBS-free -- one of the wins of the C rewrite).
configure_file(pkgconfig/pgplot.pc.in
  "${PROJECT_BINARY_DIR}/pgplot.pc" @ONLY)
configure_file(pkgconfig/cpgplot.pc.in
  "${PROJECT_BINARY_DIR}/cpgplot.pc" @ONLY)
install(FILES "${PROJECT_BINARY_DIR}/pgplot.pc" "${PROJECT_BINARY_DIR}/cpgplot.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
        COMPONENT dev)

# --- Packaging (CPack): deb / rpm / txz, and dmg via DragNDrop on
# macOS.  Two components: runtime (shared lib + data) and dev
# (headers, static lib, pkg-config).  Build with `cpack -G DEB` from
# the build directory after `cmake --build`.
set(CPACK_PACKAGE_NAME "pgplot")
set(CPACK_PACKAGE_VENDOR "zhangyazhou")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "PGPLOT graphics library -- C11 rewrite (PGPLOT 5.2.2 API)")
set(CPACK_PACKAGE_DESCRIPTION
    "API-compatible C11 rewrite of the PGPLOT 5.2.2 graphics library: "
    "110 cpg* functions and the gfortran ABI, analytic-coverage "
    "anti-aliased rendering, FreeType text with UTF-8 and fontconfig "
    "fallback, drivers for PNG, PPM, PDF, PostScript, LaTeX, SDL2 and "
    "X11.  No Fortran runtime required.")
set(CPACK_PACKAGE_CONTACT "zhangyazhou")
set(CPACK_PACKAGE_LICENSE "PGPLOT license (free for non-commercial use)")
set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
set(CPACK_COMPONENTS_ALL runtime dev)
set(CPACK_COMPONENT_RUNTIME_DISPLAY_NAME "PGPLOT runtime")
set(CPACK_COMPONENT_RUNTIME_DESCRIPTION
    "libpgplot shared library, Hershey font and colour-name data")
set(CPACK_COMPONENT_DEV_DISPLAY_NAME "PGPLOT development")
set(CPACK_COMPONENT_DEV_DESCRIPTION
    "Headers, static library and pkg-config files")

set(CPACK_DEBIAN_PACKAGE_RELEASE 1)
set(CPACK_RPM_PACKAGE_RELEASE 1)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
set(CPACK_DEB_COMPONENT_INSTALL ON)
# Unique package names: "libpgplot0"/"libcpgplot0" are provided by the
# distribution's giza package, so using those names would let apt
# silently replace this library.  The drop-in contract is expressed
# with Provides/Conflicts/Replaces instead: dependents of pgplot5,
# libpgplot0, libcpgplot0 or libpgplot-dev are satisfied, while
# co-installation with the alternatives is prevented.
set(CPACK_DEBIAN_RUNTIME_PACKAGE_NAME "pgplot-c11")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_SECTION "libs")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_RUNTIME_PACKAGE_MAINTAINER "zhangyazhou")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_PROVIDES "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_CONFLICTS "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_REPLACES "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_DEBIAN_DEV_PACKAGE_NAME "pgplot-c11-dev")
set(CPACK_DEBIAN_DEV_PACKAGE_SECTION "libdevel")
set(CPACK_DEBIAN_DEV_PACKAGE_MAINTAINER "zhangyazhou")
set(CPACK_DEBIAN_DEV_PACKAGE_PROVIDES "libpgplot-dev")
set(CPACK_DEBIAN_DEV_PACKAGE_CONFLICTS "libpgplot-dev")
set(CPACK_DEBIAN_DEV_PACKAGE_REPLACES "libpgplot-dev")
set(CPACK_DEBIAN_DEV_PACKAGE_DEPENDS
    "pgplot-c11 (= ${PROJECT_VERSION}-${CPACK_DEBIAN_PACKAGE_RELEASE})")

set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_RPM_MAIN_COMPONENT runtime)
set(CPACK_RPM_RUNTIME_PACKAGE_NAME "pgplot-c11")
set(CPACK_RPM_RUNTIME_PACKAGE_PROVIDES "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_RPM_RUNTIME_PACKAGE_CONFLICTS "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_RPM_RUNTIME_PACKAGE_OBSOLETES "pgplot5, libpgplot0, libcpgplot0")
set(CPACK_RPM_DEV_PACKAGE_NAME "pgplot-c11-devel")
set(CPACK_RPM_DEV_PACKAGE_REQUIRES "pgplot-c11 = ${PROJECT_VERSION}")

if(APPLE)
  list(APPEND CPACK_GENERATOR "DragNDrop")
endif()
if(WIN32)
  # Zero-dependency default; generate MSI/NSIS installers explicitly
  # with `cpack -G WIX` / `cpack -G NSIS` when those toolchains exist.
  # Without a prefix the archive unpacks bin/, lib/, include/ directly.
  set(CPACK_PACKAGING_INSTALL_PREFIX "")
  list(APPEND CPACK_GENERATOR "ZIP")
endif()

include(CPack)

message(STATUS "PGPLOT ${PROJECT_VERSION}")
message(STATUS "  data dir: ${PGPLOT_DATA_DIR}")
message(STATUS "  X11: ${PGPLOT_WITH_X11}  SDL2: ${PGPLOT_WITH_SDL}  PNG: ${PGPLOT_WITH_PNG}  WG: ${PGPLOT_WITH_WG}")
