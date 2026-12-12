# [L4] _phasar — pybind11 zero-copy NumPy extension module

find_package(Python3 COMPONENTS Interpreter Development.Module REQUIRED)

# Destination for the importable package (lib/python3.X/site-packages/phasar).
set(PHASAR_PYTHON_SITE
    "${CMAKE_INSTALL_LIBDIR}/python${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/site-packages"
)

# Vendored pybind11 headers (headers-only usage; no pybind11 CMake machinery).
add_library(phasar_pybind INTERFACE)
target_include_directories(phasar_pybind SYSTEM INTERFACE
    $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/third_party/pybind11/include>
)

add_library(_phasar MODULE psrmodule.cpp)
set_target_properties(_phasar PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    PREFIX ""   # the import name is `_phasar`, never `lib_phasar`
)

target_link_libraries(_phasar
    PRIVATE
        phasar::pol
        phasar::timing
        phasar::rfi
        phasar::ops
        phasar::io
        phasar::core
        Python3::Module
        $<BUILD_INTERFACE:phasar_pybind>
        $<BUILD_INTERFACE:phasar_warnings>
        $<BUILD_INTERFACE:phasar_internal_logging>
)

# GCC 12 emits known false-positive -Warray-bounds / -Wstringop-overread
# diagnostics inside pybind11's internals at -O3; suppress just those.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(_phasar PRIVATE -Wno-array-bounds -Wno-stringop-overread)
endif()

# Install the importable package: _phasar.<abi>.so + phasar/__init__.py
install(TARGETS _phasar
    LIBRARY DESTINATION "${PHASAR_PYTHON_SITE}/phasar" COMPONENT python
)
install(FILES "${PROJECT_SOURCE_DIR}/python/phasar/__init__.py"
    DESTINATION "${PHASAR_PYTHON_SITE}/phasar" COMPONENT python
)
