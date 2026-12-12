# [L4] _phasar — pybind11 zero-copy NumPy extension module
#
# Uses the jue-project Python/pybind11 CMake helpers (cmake/JuePython.cmake,
# cmake/JuePybind.cmake): interpreter discovery, NumPy include probing, the
# JUE_PYTHON_DIR install destination, and the pybind11_add_module wrapper.

include(${PROJECT_SOURCE_DIR}/cmake/JuePython.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/JuePybind.cmake)

JUE_PYBIND_MAKE(_phasar
    SOURCES psrmodule.cpp
    LINK_LIBS
        phasar::pol
        phasar::timing
        phasar::rfi
        phasar::ops
        phasar::io
        phasar::core
    INCLUDE_DIRS
        ${PROJECT_SOURCE_DIR}/third_party/pybind11/include
        ${PROJECT_SOURCE_DIR}/src
)

# GCC 12 emits known false-positive -Warray-bounds / -Wstringop-overread
# diagnostics inside pybind11's internals at -O3; suppress just those.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(_phasar PRIVATE -Wno-array-bounds -Wno-stringop-overread)
endif()

# Install the importable package: _phasar.<abi>.so + phasar/__init__.py
install(FILES "${PROJECT_SOURCE_DIR}/python/phasar/__init__.py"
    DESTINATION "${JUE_PYTHON_DIR}/phasar" COMPONENT python
)
