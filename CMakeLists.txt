cmake_minimum_required(VERSION 3.18)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PHASAR_VERSION_STRING)
string(STRIP "${PHASAR_VERSION_STRING}" PHASAR_VERSION_STRING)

# Release pipelines inject the version from the pushed git tag (vX.Y.Z) so
# packages and libraries carry the release version; local builds keep the
# checked-in VERSION file.
if(DEFINED ENV{PHASAR_PACKAGE_VERSION})
    set(PHASAR_VERSION_STRING "$ENV{PHASAR_PACKAGE_VERSION}")
endif()

project(phasar
    VERSION ${PHASAR_VERSION_STRING}
    DESCRIPTION "Modern C++17 pulsar folded-archive processing framework"
    LANGUAGES C CXX
)

# ---------------------------------------------------------------------------
# Global build settings
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Expose compile_commands.json at <project>/build/ so editors and language
# servers (clangd / clice) find it with their default build/ probe — the
# per-preset copies live in build/<preset>/, one level deeper than the probe.
if(CMAKE_EXPORT_COMPILE_COMMANDS)
    file(MAKE_DIRECTORY "${CMAKE_SOURCE_DIR}/build")
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/build/compile_commands.json"
    )
endif()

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
option(PHASAR_WITH_PGPLOT       "Enable plotting module backed by vendored C11 PGPLOT" ON)
option(PHASAR_BUILD_PYTHON      "Build the pybind11 zero-copy NumPy extension" ON)
option(PHASAR_WITH_GUI          "Enable Dear ImGui + ImPlot interactive workbench (psrgui)" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(CompilerOptions)
phasar_configure_rpath()
include(Dependencies)

find_package(Threads REQUIRED)

# ---------------------------------------------------------------------------
# Subdirectories (each module owns its own CMakeLists.txt)
# ---------------------------------------------------------------------------
add_subdirectory(src)
add_subdirectory(apps)

if(PHASAR_BUILD_PYTHON)
    add_subdirectory(python)
endif()

if(PHASAR_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# ---------------------------------------------------------------------------
# Public headers, CMake package export, pkg-config, and CPack
# ---------------------------------------------------------------------------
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

set(CPACK_PACKAGE_NAME "phasar")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Modern C++17 pulsar folded-archive processing framework")
set(CPACK_PACKAGE_CONTACT "Phasar Maintainers")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
include(CPack)
