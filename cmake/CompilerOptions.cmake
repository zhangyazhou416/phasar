# Compiler flags, cross-platform RPATH, sanitizers, and macOS OpenMP probing.

function(phasar_configure_rpath)
    set(CMAKE_MACOSX_RPATH ON PARENT_SCOPE)
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE PARENT_SCOPE)
    if(APPLE)
        set(CMAKE_INSTALL_RPATH "@loader_path/../${CMAKE_INSTALL_LIBDIR}" PARENT_SCOPE)
    elseif(UNIX)
        set(CMAKE_INSTALL_RPATH "\$ORIGIN/../${CMAKE_INSTALL_LIBDIR}" PARENT_SCOPE)
    endif()
endfunction()

# Interface target for consistent strict warnings on Phasar targets only (never third_party).
add_library(phasar_warnings INTERFACE)
target_compile_options(phasar_warnings INTERFACE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wnon-virtual-dtor
        -Wcast-align
        -Woverloaded-virtual
    >
)

if(PHASAR_ENABLE_SANITIZERS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")
        target_compile_options(phasar_warnings INTERFACE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-optimize-sibling-calls
        )
        target_link_options(phasar_warnings INTERFACE
            -fsanitize=address,undefined
        )
    else()
        message(WARNING "PHASAR_ENABLE_SANITIZERS is only supported on GCC/Clang")
    endif()
endif()

# Trace logs are stripped at compile time in Release builds for zero hot-path overhead.
target_compile_definitions(phasar_warnings INTERFACE
    $<$<CONFIG:Release>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_DEBUG>
    $<$<NOT:$<CONFIG:Release>>:SPDLOG_ACTIVE_LEVEL=SPDLOG_LEVEL_TRACE>
)

# Cross-platform OpenMP detection (gracefully handles Apple Clang + Homebrew libomp).
set(PHASAR_HAS_OPENMP FALSE)
if(PHASAR_WITH_OPENMP)
    if(APPLE AND CMAKE_CXX_COMPILER_ID STREQUAL "AppleClang")
        foreach(_brew_omp "/opt/homebrew/opt/libomp" "/usr/local/opt/libomp")
            if(EXISTS "${_brew_omp}/include/omp.h")
                set(OpenMP_CXX_FLAGS "-Xpreprocessor -fopenmp -I${_brew_omp}/include" CACHE STRING "" FORCE)
                set(OpenMP_CXX_LIB_NAMES "omp" CACHE STRING "" FORCE)
                set(OpenMP_omp_LIBRARY "${_brew_omp}/lib/libomp.dylib" CACHE FILEPATH "" FORCE)
                break()
            endif()
        endforeach()
    endif()

    find_package(OpenMP COMPONENTS CXX QUIET)
    if(OpenMP_CXX_FOUND)
        set(PHASAR_HAS_OPENMP TRUE)
        message(STATUS "Phasar: OpenMP enabled")
    else()
        message(STATUS "Phasar: OpenMP not found; falling back to single-threaded execution")
    endif()
endif()
