cmake_minimum_required(VERSION 3.18)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PHASAR_VERSION_STRING)
string(STRIP "${PHASAR_VERSION_STRING}" PHASAR_VERSION_STRING)

project(phasar
    VERSION ${PHASAR_VERSION_STRING}
    DESCRIPTION "Modern C++17 pulsar folded-archive processing framework"
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Global build settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

# ---------------------------------------------------------------------------
# Project options
# ---------------------------------------------------------------------------
option(BUILD_SHARED_LIBS        "Build shared libraries instead of static libraries" OFF)
option(PHASAR_USE_SYSTEM_DEPS   "Prefer system/Homebrew libraries over vendored third_party/" OFF)
option(PHASAR_BUILD_TESTS       "Build unit and regression tests" ON)
option(PHASAR_ENABLE_SANITIZERS "Enable ASan + UBSan (GCC/Clang)" OFF)
option(PHASAR_WITH_OPENMP       "Enable OpenMP parallelization if available" ON)
option(PHASAR_WITH_FFTW3        "Use FFTW3f backend instead of bundled BSD-3 PocketFFT" OFF)
option(PHASAR_WITH_PGPLOT       "Enable optional plotting module backed by C11 PGPLOT" OFF)
option(PHASAR_WITH_GUI          "Enable optional Dear ImGui + ImPlot desktop workbench" OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerOptions)
phasar_configure_rpath()
include(Dependencies)

find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# [L0] phasar_core — Pure C++17 data model, MJD, extensions, and logging
# ---------------------------------------------------------------------------
set(PHASAR_CORE_SOURCES
    src/core/log.cpp
    src/core/mjd.cpp
    src/core/archive.cpp
)

if(NOT PHASAR_SPDLOG_SYSTEM)
    list(APPEND PHASAR_CORE_SOURCES $<TARGET_OBJECTS:phasar_spdlog_objs>)
endif()

add_library(phasar_core ${PHASAR_CORE_SOURCES})
add_library(phasar::core ALIAS phasar_core)

target_include_directories(phasar_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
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

# ---------------------------------------------------------------------------
# [L1] phasar_io — Codec registry + PSRFITS codec + HDU extension handlers
# ---------------------------------------------------------------------------
add_library(phasar_io
    src/io/codec.cpp
    src/io/psrfits_hdu_handlers.cpp
    src/io/psrfits_codec.cpp
)
add_library(phasar::io ALIAS phasar_io)

target_include_directories(phasar_io
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(phasar_io
    PUBLIC
        phasar::core
    PRIVATE
        CFITSIO::cfitsio
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

set_target_properties(phasar_io PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME io
)

# ---------------------------------------------------------------------------
# [L2] phasar_ops — Batched FFT, phase rotation, dedispersion, scrunching, pipeline
# ---------------------------------------------------------------------------
add_library(phasar_ops
    src/ops/fft.cpp
    src/ops/rotate.cpp
    src/ops/dispersion.cpp
    src/ops/scrunch.cpp
    src/ops/baseline.cpp
    src/ops/combine.cpp
    src/ops/pipeline.cpp
)
add_library(phasar::ops ALIAS phasar_ops)

target_include_directories(phasar_ops
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(phasar_ops
    PUBLIC
        phasar::core
    PRIVATE
        $<BUILD_INTERFACE:phasar_json>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

if(PHASAR_WITH_FFTW3)
    target_compile_definitions(phasar_ops PRIVATE PHASAR_USE_FFTW3)
    target_link_libraries(phasar_ops PRIVATE PkgConfig::FFTW3F)
else()
    target_link_libraries(phasar_ops PRIVATE $<BUILD_INTERFACE:phasar_pocketfft>)
endif()

if(PHASAR_HAS_OPENMP)
    target_link_libraries(phasar_ops PRIVATE OpenMP::OpenMP_CXX)
endif()

set_target_properties(phasar_ops PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    EXPORT_NAME ops
)

# ---------------------------------------------------------------------------
# [L4] phasar CLI — Unified command-line interface
# ---------------------------------------------------------------------------
add_executable(phasar_cli
    apps/phasar_cli/main.cpp
    apps/phasar_cli/cmd_inspect.cpp
    apps/phasar_cli/cmd_edit.cpp
    apps/phasar_cli/cmd_process.cpp
    apps/phasar_cli/cmd_merge_split.cpp
)

set_target_properties(phasar_cli PROPERTIES OUTPUT_NAME phasar)

target_compile_definitions(phasar_cli PRIVATE
    PHASAR_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(phasar_cli
    PRIVATE
        phasar::ops
        phasar::io
        phasar::core
        $<BUILD_INTERFACE:phasar_cli11>
        $<BUILD_INTERFACE:phasar_json>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(PHASAR_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Installation, CMake package config, pkg-config, and CPack
# ---------------------------------------------------------------------------
install(TARGETS phasar_core phasar_io phasar_ops phasar_cli
    EXPORT phasarTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT dev
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT runtime
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT runtime
)

install(DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/include/phasar"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    COMPONENT dev
)

install(EXPORT phasarTargets
    FILE phasarTargets.cmake
    NAMESPACE phasar::
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/phasar"
    COMPONENT dev
)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/phasarConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/phasarConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/phasar"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/phasarConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/phasarConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/phasarConfigVersion.cmake"
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindCFITSIO.cmake"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/phasar"
    COMPONENT dev
)

set(PHASAR_PC_LIBS_PRIVATE "-lpthread")
file(RELATIVE_PATH PHASAR_PC_REL_PREFIX
    "/${CMAKE_INSTALL_LIBDIR}/pkgconfig"
    "/"
)
string(REGEX REPLACE "/$" "" PHASAR_PC_REL_PREFIX "${PHASAR_PC_REL_PREFIX}")
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/phasar.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/phasar.pc"
    @ONLY
)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/phasar.pc"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
    COMPONENT dev
)

# CPack packaging (Linux DEB/RPM/TXZ & macOS TGZ)
set(CPACK_PACKAGE_NAME "phasar")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Modern C++17 pulsar folded-archive processing framework")
set(CPACK_PACKAGE_CONTACT "Phasar Maintainers")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
include(CPack)
