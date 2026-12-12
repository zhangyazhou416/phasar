# Offline-first dependency wiring with optional system-package override.
# On macOS, automatically probe Homebrew prefixes for pkg-config / libraries.

if(APPLE)
    foreach(_brew_prefix "/opt/homebrew" "/usr/local")
        if(EXISTS "${_brew_prefix}/lib/pkgconfig")
            list(APPEND CMAKE_PREFIX_PATH "${_brew_prefix}")
            if(DEFINED ENV{PKG_CONFIG_PATH})
                set(ENV{PKG_CONFIG_PATH} "${_brew_prefix}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
            else()
                set(ENV{PKG_CONFIG_PATH} "${_brew_prefix}/lib/pkgconfig")
            endif()
        endif()
    endforeach()
endif()

find_package(PkgConfig QUIET)

set(PHASAR_THIRD_PARTY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party")

# ---------------------------------------------------------------------------
# 1. spdlog (internal logging backend)
#    Default: compiled once from offline third_party/spdlog into OBJECT library
#    embedded in phasar_core, so installed libphasar_core has zero external
#    spdlog link dependency and never conflicts with system spdlog.
# ---------------------------------------------------------------------------
set(PHASAR_SPDLOG_SYSTEM FALSE)
if(PHASAR_USE_SYSTEM_DEPS OR NOT EXISTS "${PHASAR_THIRD_PARTY_DIR}/spdlog/include/spdlog/spdlog.h")
    find_package(spdlog REQUIRED)
    set(PHASAR_SPDLOG_SYSTEM TRUE)
    add_library(phasar_internal_logging INTERFACE)
    target_link_libraries(phasar_internal_logging INTERFACE spdlog::spdlog)
    target_include_directories(phasar_internal_logging INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    )
    message(STATUS "Phasar: using system spdlog")
else()
    add_library(phasar_spdlog_objs OBJECT
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/spdlog.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/stdout_sinks.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/color_sinks.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/file_sinks.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/async.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/cfg.cpp"
        "${PHASAR_THIRD_PARTY_DIR}/spdlog/src/bundled_fmtlib_format.cpp"
    )
    target_compile_definitions(phasar_spdlog_objs PUBLIC SPDLOG_COMPILED_LIB)
    target_include_directories(phasar_spdlog_objs SYSTEM PUBLIC
        $<BUILD_INTERFACE:${PHASAR_THIRD_PARTY_DIR}/spdlog/include>
    )
    set_target_properties(phasar_spdlog_objs PROPERTIES POSITION_INDEPENDENT_CODE ON)

    add_library(phasar_internal_logging INTERFACE)
    target_compile_definitions(phasar_internal_logging INTERFACE SPDLOG_COMPILED_LIB)
    target_include_directories(phasar_internal_logging SYSTEM INTERFACE
        $<BUILD_INTERFACE:${PHASAR_THIRD_PARTY_DIR}/spdlog/include>
    )
    target_include_directories(phasar_internal_logging INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    )
    message(STATUS "Phasar: using offline vendored spdlog (third_party/spdlog)")
endif()

# ---------------------------------------------------------------------------
# 2. Header-only offline libs (CLI11, nlohmann/json, PocketFFT)
# ---------------------------------------------------------------------------
add_library(phasar_cli11 INTERFACE)
if(PHASAR_USE_SYSTEM_DEPS OR NOT EXISTS "${PHASAR_THIRD_PARTY_DIR}/cli11/include/CLI/CLI.hpp")
    find_package(CLI11 QUIET)
    if(TARGET CLI11::CLI11)
        target_link_libraries(phasar_cli11 INTERFACE CLI11::CLI11)
    endif()
else()
    target_include_directories(phasar_cli11 SYSTEM INTERFACE
        $<BUILD_INTERFACE:${PHASAR_THIRD_PARTY_DIR}/cli11/include>
    )
endif()

add_library(phasar_json INTERFACE)
if(PHASAR_USE_SYSTEM_DEPS OR NOT EXISTS "${PHASAR_THIRD_PARTY_DIR}/nlohmann_json/include/nlohmann/json.hpp")
    find_package(nlohmann_json QUIET)
    if(TARGET nlohmann_json::nlohmann_json)
        target_link_libraries(phasar_json INTERFACE nlohmann_json::nlohmann_json)
    endif()
else()
    target_include_directories(phasar_json SYSTEM INTERFACE
        $<BUILD_INTERFACE:${PHASAR_THIRD_PARTY_DIR}/nlohmann_json/include>
    )
endif()

add_library(phasar_pocketfft INTERFACE)
if(EXISTS "${PHASAR_THIRD_PARTY_DIR}/pocketfft/pocketfft_hdronly.h")
    target_include_directories(phasar_pocketfft SYSTEM INTERFACE
        $<BUILD_INTERFACE:${PHASAR_THIRD_PARTY_DIR}/pocketfft>
    )
endif()

# ---------------------------------------------------------------------------
# 3. CFITSIO (required for L1 phasar_io; probed cleanly on Linux & macOS)
# ---------------------------------------------------------------------------
find_package(CFITSIO REQUIRED)
message(STATUS "Phasar: found CFITSIO (${CFITSIO_LIBRARY})")

# ---------------------------------------------------------------------------
# 3b. Optional FFTW3f backend (default is offline BSD-3 PocketFFT)
# ---------------------------------------------------------------------------
if(PHASAR_WITH_FFTW3)
    pkg_check_modules(FFTW3F REQUIRED IMPORTED_TARGET fftw3f)
    message(STATUS "Phasar: FFT backend = FFTW3f (${FFTW3F_VERSION})")
else()
    message(STATUS "Phasar: FFT backend = PocketFFT (offline BSD-3)")
endif()

# ---------------------------------------------------------------------------
# 3c. Optional vendored C11 PGPLOT (third_party/pgplot) for phasar_plot
# ---------------------------------------------------------------------------
# 3d. Optional vendored Dear ImGui + ImPlot (third_party/gui) for phasar_gui
if(PHASAR_WITH_GUI)
    if(EXISTS "${PHASAR_THIRD_PARTY_DIR}/gui/imgui/imgui.h")
        include(VendoredImGui)
    else()
        message(WARNING "PHASAR_WITH_GUI=ON but third_party/gui not found; disabling phasar_gui")
        set(PHASAR_WITH_GUI OFF)
    endif()
endif()

if(PHASAR_WITH_PGPLOT)
    if(EXISTS "${PHASAR_THIRD_PARTY_DIR}/pgplot/src/cpg/cpgplot.c")
        include(VendoredPGPLOT)
    else()
        message(WARNING "PHASAR_WITH_PGPLOT=ON but third_party/pgplot not found; disabling phasar_plot")
        set(PHASAR_WITH_PGPLOT OFF)
    endif()
endif()

# ---------------------------------------------------------------------------
# 4. Catch2 v3 (tests only, never installed)
# ---------------------------------------------------------------------------
if(PHASAR_BUILD_TESTS)
    if(PHASAR_USE_SYSTEM_DEPS OR NOT EXISTS "${PHASAR_THIRD_PARTY_DIR}/catch2/CMakeLists.txt")
        find_package(Catch2 3 REQUIRED)
        message(STATUS "Phasar: using system Catch2")
    else()
        set(CATCH_INSTALL_DOCS OFF CACHE BOOL "" FORCE)
        set(CATCH_INSTALL_EXTRAS OFF CACHE BOOL "" FORCE)
        set(CATCH_BUILD_TESTING OFF CACHE BOOL "" FORCE)
        add_subdirectory("${PHASAR_THIRD_PARTY_DIR}/catch2" "${CMAKE_BINARY_DIR}/_deps/catch2" EXCLUDE_FROM_ALL)
        list(APPEND CMAKE_MODULE_PATH "${PHASAR_THIRD_PARTY_DIR}/catch2/extras")
        message(STATUS "Phasar: using offline vendored Catch2 (third_party/catch2)")
    endif()
endif()
