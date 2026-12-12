# FindCFITSIO.cmake — Clean cross-platform CFITSIO finder (Linux & macOS Homebrew)
include(FindPackageHandleStandardArgs)

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(PC_CFITSIO QUIET cfitsio)
endif()

find_path(CFITSIO_INCLUDE_DIR
    NAMES fitsio.h
    HINTS ${PC_CFITSIO_INCLUDEDIR} ${PC_CFITSIO_INCLUDE_DIRS}
    PATHS /opt/homebrew/include /usr/local/include /usr/include
    PATH_SUFFIXES cfitsio
)

find_library(CFITSIO_LIBRARY
    NAMES cfitsio
    HINTS ${PC_CFITSIO_LIBDIR} ${PC_CFITSIO_LIBRARY_DIRS}
    PATHS /opt/homebrew/lib /usr/local/lib /usr/lib
)

set(CFITSIO_VERSION "${PC_CFITSIO_VERSION}")

find_package_handle_standard_args(CFITSIO
    REQUIRED_VARS CFITSIO_LIBRARY CFITSIO_INCLUDE_DIR
    VERSION_VAR CFITSIO_VERSION
)

if(CFITSIO_FOUND AND NOT TARGET CFITSIO::cfitsio)
    add_library(CFITSIO::cfitsio UNKNOWN IMPORTED)
    set_target_properties(CFITSIO::cfitsio PROPERTIES
        IMPORTED_LOCATION "${CFITSIO_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${CFITSIO_INCLUDE_DIR}"
    )
    if(PC_CFITSIO_LDFLAGS_OTHER)
        set_target_properties(CFITSIO::cfitsio PROPERTIES
            INTERFACE_LINK_OPTIONS "${PC_CFITSIO_LDFLAGS_OTHER}"
        )
    endif()
endif()

mark_as_advanced(CFITSIO_INCLUDE_DIR CFITSIO_LIBRARY)
