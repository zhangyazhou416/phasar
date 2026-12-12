# PhasarPybind.cmake - Python pybind11 binding helper for the phasar project (helpers adopted from the python project)
#
# Usage:
#   include(JuePybind)
#   PHASAR_PYBIND_MAKE(python
#       SOURCES python/psrmodule.cpp bindings/ipcbuf_py.cpp
#       LINK_LIBS pythonbuffer
#       INCLUDE_DIRS ${CMAKE_SOURCE_DIR}/include ${CMAKE_SOURCE_DIR}/third_party/pybind11/include
#   )

include(${CMAKE_CURRENT_LIST_DIR}/PhasarPython.cmake)

# #######################################################################
# Make pybind11 cmake tools available (pybind11_add_module, etc.)
# Bundled in third_party/pybind11
# #######################################################################
# Set up pybind11 from the bundled 3rdparty copy.
# Python must already be found (by PhasarPython.cmake) before reaching here,
# so that pybind11Common.cmake detects Python_FOUND=TRUE and includes
# pybind11NewTools.cmake (modern FindPython) instead of the deprecated
# pybind11Tools.cmake (legacy FindPythonInterp).
if(NOT COMMAND pybind11_add_module)
    # Try system-installed pybind11 first, fall back to bundled copy
    find_package(pybind11 QUIET)
    if(NOT pybind11_FOUND)
        # Disable tests and examples to keep the build lean.
        # Do NOT set PYBIND11_NOPYTHON — it skips loading the tools that
        # define pybind11_add_module.
        set(PYBIND11_TEST OFF CACHE BOOL "" FORCE)
        set(PYBIND11_INSTALL OFF CACHE BOOL "" FORCE)
        add_subdirectory(
            ${CMAKE_SOURCE_DIR}/third_party/pybind11
            ${CMAKE_BINARY_DIR}/pybind11
            EXCLUDE_FROM_ALL
        )
    endif()
endif()

# #######################################################################
# PHASAR_PYBIND_MAKE - Create a pybind11 Python extension module
#
# Arguments (named):
#   SOURCES      - Source files for the pybind11 module
#   LINK_LIBS    - [optional] Libraries to link against
#   INCLUDE_DIRS - [optional] Additional include directories
#
# The target is automatically installed to PHASAR_PYTHON_DIR
# (computed by PhasarPython.cmake).
# #######################################################################
macro(PHASAR_PYBIND_MAKE name)
    set(options "")
    set(oneValueArgs "")
    set(multiValueArgs SOURCES LINK_LIBS INCLUDE_DIRS)
    cmake_parse_arguments(_python_pb "${options}" "${oneValueArgs}" "${multiValueArgs}" ${ARGN})

    pybind11_add_module(${name} ${_python_pb_SOURCES})

    if(_python_pb_INCLUDE_DIRS)
        target_include_directories(${name} PRIVATE ${_python_pb_INCLUDE_DIRS})
    endif()

    if(_python_pb_LINK_LIBS)
        target_link_libraries(${name} PRIVATE ${_python_pb_LINK_LIBS})
    endif()

    # Suppress common warnings triggered by pybind11-generated code
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(${name} PRIVATE
            -Wno-unused-variable
            -Wno-error=deprecated-declarations
        )
    endif()

    # Ensure the runtime linker can find shared library dependencies
    set_target_properties(${name} PROPERTIES
        INSTALL_RPATH_USE_LINK_PATH TRUE
    )

    # Install the compiled .so into the computed Python site-packages path
    install(TARGETS ${name} LIBRARY DESTINATION ${PHASAR_PYTHON_DIR})

    # ---------------------------------------------------------------------
    # Generate .pyi type stubs for IDE autocomplete / hover documentation.
    # Requires: pip install pybind11-stubgen
    # ---------------------------------------------------------------------
    find_program(PYBIND11_STUBGEN pybind11-stubgen)
    if(PYBIND11_STUBGEN)
        set(_python_stub_out "${CMAKE_CURRENT_BINARY_DIR}/stubs")
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E env
                "PYTHONPATH=$<TARGET_FILE_DIR:${name}>"
                ${PYTHON_EXECUTABLE} -m pybind11_stubgen
                ${name}
                -o ${_python_stub_out}
                --ignore-all-errors
            COMMENT "Generating .pyi type stubs for ${name} (pybind11-stubgen)"
        )
        install(
            DIRECTORY ${_python_stub_out}/
            DESTINATION ${PHASAR_PYTHON_DIR}
            FILES_MATCHING PATTERN "*.pyi"
        )
    else()
        message(WARNING "pybind11-stubgen not found -- IDE stubs will not be generated. "
                        "Install with: pip install pybind11-stubgen")
    endif()
endmacro(PHASAR_PYBIND_MAKE)
