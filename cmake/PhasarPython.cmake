if(DEFINED __INCLUDED_PHASAR_PYTHON_CMAKE)
    return()
endif()

set(__INCLUDED_PHASAR_PYTHON_CMAKE TRUE)

# include(CMakeOverloads)  # not available in this project; use standard find_package

# Default minimum Python version (can be overridden before including this file)
if(NOT DEFINED PHASAR_PYTHON_MIN_VERSION)
    set(PHASAR_PYTHON_MIN_VERSION 3.6)
endif()

define_property(
    GLOBAL
    PROPERTY PHASAR_PYTHON_VENDOR_DEPS
    BRIEF_DOCS "Phasar Python module dependencies"
    FULL_DOCS "Phasar Python module dependencies"
)

# #######################################################################
# Setup the python interpreter:
# The user can specify a specific interpreter via:
#   cmake -DPython_EXECUTABLE=/path/to/python ..
#   cmake -DPYTHON_EXECUTABLE=/path/to/python ..   (legacy, also supported)
# Otherwise the system default python3 is used.
# #######################################################################
# Map legacy PYTHON_EXECUTABLE (if not already done by CMakeLists.txt)
if(NOT DEFINED Python_EXECUTABLE AND DEFINED PYTHON_EXECUTABLE)
    set(Python_EXECUTABLE "${PYTHON_EXECUTABLE}"
        CACHE FILEPATH "Path to the Python interpreter" FORCE)
    set(_python_python_user_specified TRUE)
endif()

if(_python_python_user_specified)
    message(STATUS "Python: user-specified interpreter ${Python_EXECUTABLE}")
endif()

find_package(Python COMPONENTS Interpreter Development REQUIRED)
message(STATUS "Found Python ${Python_VERSION}: ${Python_EXECUTABLE}")

# Map modern FindPython variables to legacy names used throughout this file
set(PYTHON_EXECUTABLE ${Python_EXECUTABLE})
set(PYTHONINTERP_FOUND ${Python_FOUND})
set(PYTHON_VERSION_MAJOR ${Python_VERSION_MAJOR})
set(PYTHON_VERSION_MINOR ${Python_VERSION_MINOR})
set(PYTHON_INCLUDE_DIRS ${Python_INCLUDE_DIRS})
set(PYTHON_LIBRARIES ${Python_LIBRARIES})
set(PYTHON_LIBRARY_DEBUG ${Python_LIBRARY_DEBUG})
set(PYTHON_LIBRARY_RELEASE ${Python_LIBRARY_RELEASE})

if(CMAKE_CROSSCOMPILING)
    set(QA_PYTHON_EXECUTABLE "/usr/bin/python3")
else()
    set(QA_PYTHON_EXECUTABLE ${PYTHON_EXECUTABLE})
endif()

# make the path to the executable appear in the cmake gui
set(PYTHON_EXECUTABLE
    ${PYTHON_EXECUTABLE}
    CACHE FILEPATH "python interpreter")
set(QA_PYTHON_EXECUTABLE
    ${QA_PYTHON_EXECUTABLE}
    CACHE FILEPATH "python interpreter for QA tests")

# Modern CMake's find_package(Python) already creates these targets;
# only create them if they don't exist (compatibility with old-style PythonLibs)
if(NOT TARGET Python::Python)
    add_library(Python::Python INTERFACE IMPORTED)

    # Need to handle special cases where both debug and release
    # libraries are available (in form of debug;A;optimized;B) in PYTHON_LIBRARIES
    if(PYTHON_LIBRARY_DEBUG AND PYTHON_LIBRARY_RELEASE)
        set_target_properties(
            Python::Python
            PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${PYTHON_INCLUDE_DIRS}"
            INTERFACE_LINK_LIBRARIES
            "$<$<NOT:$<CONFIG:Debug>>:${PYTHON_LIBRARY_RELEASE}>;$<$<CONFIG:Debug>:${PYTHON_LIBRARY_DEBUG}>"
        )
    else()
        set_target_properties(
            Python::Python PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${PYTHON_INCLUDE_DIRS}"
            INTERFACE_LINK_LIBRARIES "${PYTHON_LIBRARIES}")
    endif()
endif()

# separate target when linking to make an extension module, which should not
# link explicitly to the python library on Unix-like platforms
if(NOT TARGET Python::Module)
    add_library(Python::Module INTERFACE IMPORTED)
    set_target_properties(Python::Module PROPERTIES INTERFACE_INCLUDE_DIRECTORIES
        "${PYTHON_INCLUDE_DIRS}")
endif()

# Find NumPy but duplicate behavior/variable names of FindPython in CMake 3.14+
# (to facilitate a future transition)
execute_process(
    COMMAND
    "${PYTHON_EXECUTABLE}" -c
    "try:\n import numpy\n import os\n inc_path = numpy.get_include()\n if os.path.exists(os.path.join(inc_path, 'numpy', 'arrayobject.h')):\n  print(inc_path, end='')\nexcept:\n pass"
    OUTPUT_VARIABLE NUMPY_INCLUDE_DIR)

# advanced cache variable that the user should set to override the numpy include dir
set(Python_NumPy_INCLUDE_DIR
    ${NUMPY_INCLUDE_DIR}
    CACHE FILEPATH "NumPy include directory")
mark_as_advanced(Python_NumPy_INCLUDE_DIR)

# output used by modern FindPython, duplicate the behavior
set(Python_NumPy_INCLUDE_DIRS ${Python_NumPy_INCLUDE_DIR})

# target for building with NumPy
add_library(Python::NumPy INTERFACE IMPORTED)
set_target_properties(Python::NumPy PROPERTIES INTERFACE_INCLUDE_DIRECTORIES
    "${Python_NumPy_INCLUDE_DIRS}")
target_link_libraries(Python::NumPy INTERFACE Python::Module)

# #######################################################################
# Check for the existence of a python module:
# - desc a string description of the check
# - mod the name of the module to import
# - cmd an additional command to run
# - have the result variable to set
# #######################################################################
macro(PHASAR_PYTHON_CHECK_MODULE_RAW desc python_code have)
    execute_process(
        COMMAND ${PYTHON_EXECUTABLE} -c "${python_code}"
        OUTPUT_QUIET ERROR_QUIET
        RESULT_VARIABLE return_code)

    if(return_code EQUAL 0)
        message(STATUS "Python checking for ${desc} - found")
        set(${have} TRUE)
    else()
        message(STATUS "Python checking for ${desc} - not found")
        set(${have} FALSE)
    endif()
endmacro(PHASAR_PYTHON_CHECK_MODULE_RAW)

macro(PHASAR_PYTHON_CHECK_MODULE)
    set(singleValueArgs DESC MODULE CHECK VAR)
    cmake_parse_arguments(CHECK_MODULE "" "${singleValueArgs}" "" ${ARGN})

    # If no check is supplied, we're doing a basic
    # import check, so assert the module name as
    # an import sanity check
    # with just an import a dangling folder
    # in a site-packages directory can result in a
    # false positive import but an assert on the module
    # returns false
    if(NOT CHECK_MODULE_CHECK)
        set(CHECK_MODULE_CHECK ${CHECK_MODULE_MODULE})
    endif()

    python_python_check_module_raw(
        "${CHECK_MODULE_DESC}"
        "
#########################################
from packaging.version import Version as LooseVersion
try:
    import ${CHECK_MODULE_MODULE}
    assert ${CHECK_MODULE_CHECK}
except (ImportError, AssertionError): exit(-1)
except: pass
#########################################"
        "${CHECK_MODULE_VAR}")

    if(${CHECK_MODULE_VAR})
        REGISTER_EXTERNAL_PYTHON_COMPONENT(${CHECK_MODULE_MODULE})
    endif()
endmacro(PHASAR_PYTHON_CHECK_MODULE)

function(REGISTER_EXTERNAL_PYTHON_COMPONENT module)
    get_property(PHASAR_PYTHON_EXTERNALS_SET GLOBAL PROPERTY PHASAR_PYTHON_VENDOR_DEPS SET)

    if(PHASAR_PYTHON_EXTERNALS_SET)
        get_property(PHASAR_PYTHON_EXTERNALS GLOBAL PROPERTY PHASAR_PYTHON_VENDOR_DEPS)
        set_property(GLOBAL PROPERTY PHASAR_PYTHON_VENDOR_DEPS ${module} ${PHASAR_PYTHON_EXTERNALS})
    else()
        set_property(GLOBAL PROPERTY PHASAR_PYTHON_VENDOR_DEPS ${module})
    endif()
endfunction()

# #######################################################################
# Not sure where to put the toolchain detection
# This location is the earliest time it is used
# #######################################################################
if(DEFINED CMAKE_PREFIX_PATH)
    # Search each path for *toolchain.cmake
    foreach(p ${CMAKE_PREFIX_PATH})
        file(GLOB t LIST_DIRECTORIES false ${p}/*toolchain.cmake)
        string(APPEND _toolchains ${t})
    endforeach()
endif()

if(DEFINED _toolchains)
    foreach(tch ${_toolchains})
        get_filename_component(_TCH_FILE ${tch} NAME)
        message(STATUS "tch=${tch}, _TCH_FILE=${_TCH_FILE}")

        if(${_TCH_FILE} STREQUAL "conan_toolchain.cmake")
            set(CONAN_TOOLCHAIN_PATH ${tch})
            set(CONAN_TOOLCHAIN_DETECTED ON CACHE BOOL CONAN_TOOLCHAIN_DETECTED)
        endif()
    endforeach()
endif()

message(STATUS "CONAN_TOOLCHAIN_DETECTED=${CONAN_TOOLCHAIN_DETECTED}")

set(PYTHON_SHORT_VER ${PYTHON_VERSION_MAJOR}.${PYTHON_VERSION_MINOR})
message(STATUS "PYTHON_SHORT_VER=${PYTHON_SHORT_VER}")

if(DEFINED CONAN_TOOLCHAIN_DETECTED)
    set(REL_PYTHON_INSTALL_PATH python${PYTHON_SHORT_VER})
    set(REL_PYTHON_INSTALL_LIB_PATH python${PYTHON_SHORT_VER}/Lib/site-packages)
else() # assuming MinGW toolchain or linux
    set(REL_PYTHON_INSTALL_PATH bin)
    set(REL_PYTHON_INSTALL_LIB_PATH lib/python${PYTHON_SHORT_VER}/site-packages)
endif()

# #######################################################################
# Sets the python installation directory PHASAR_PYTHON_DIR
# From https://github.com/pothosware/SoapySDR/tree/master/python
# https://github.com/pothosware/SoapySDR/blob/master/LICENSE_1_0.txt
#
# PHASAR_PYTHON_DIR is auto-detected from the found Python interpreter's
# own site-packages path. This means:
#   - cmake -DPython_EXECUTABLE=/path/to/conda/python  → installs to conda site-packages
#   - cmake ..                                          → installs to system Python site-packages
#
# Users may override it:
#   cmake -DPHASAR_PYTHON_DIR=/custom/absolute/path ..
# #######################################################################

# Phasar adaptation: default to a PREFIX-RELATIVE site-packages so that
# `cmake --install --prefix <staging>` and CPack keep working. Pass an
# absolute -DPHASAR_PYTHON_DIR=<path> to install directly into the active
# interpreter environment (conda/venv), preserving the original python behavior.
if(NOT DEFINED PHASAR_PYTHON_DIR)
    set(PHASAR_PYTHON_DIR "lib/python${PYTHON_SHORT_VER}/site-packages" CACHE PATH
        "Python module installation directory (relative to CMAKE_INSTALL_PREFIX, or absolute)")
    message(STATUS "PHASAR_PYTHON_DIR (default): ${PHASAR_PYTHON_DIR}")
else()
    # User-specified: normalize and cache.
    file(TO_CMAKE_PATH "${PHASAR_PYTHON_DIR}" _python_python_dir_user)
    set(PHASAR_PYTHON_DIR "${_python_python_dir_user}" CACHE PATH
        "Python module installation directory (absolute path)")
    message(STATUS "PHASAR_PYTHON_DIR (user): ${PHASAR_PYTHON_DIR}")
endif()

# #######################################################################
# Create an always-built target with a unique name
# Usage: PHASAR_UNIQUE_TARGET(<description> <dependencies list>)
# #######################################################################
function(PHASAR_UNIQUE_TARGET desc)
    file(RELATIVE_PATH reldir ${PROJECT_BINARY_DIR} ${CMAKE_CURRENT_BINARY_DIR})
    execute_process(
        COMMAND ${PYTHON_EXECUTABLE} -c "import re, hashlib
unique = hashlib.md5(b'${reldir}${ARGN}').hexdigest()
print(re.sub(r'\\W', '_', r'${desc} ${reldir} ' + unique))"
        OUTPUT_VARIABLE _target
        OUTPUT_STRIP_TRAILING_WHITESPACE)
    add_custom_target(${_target} ALL DEPENDS ${ARGN})
endfunction(PHASAR_UNIQUE_TARGET)

# #######################################################################
# Install python sources (also builds and installs byte-compiled python)
# #######################################################################
function(PHASAR_PYTHON_INSTALL)
    cmake_parse_arguments(PHASAR_PYTHON_INSTALL "" "DESTINATION"
        "FILES;PROGRAMS;DIRECTORY;DEPENDS" ${ARGN})

    # ###################################################################
    if(PHASAR_PYTHON_INSTALL_FILES)
        # ###################################################################
        install(
            FILES ${PHASAR_PYTHON_INSTALL_FILES}
            DESTINATION ${PHASAR_PYTHON_INSTALL_DESTINATION}
            ${PHASAR_PYTHON_INSTALL_UNPARSED_ARGUMENTS})

        if(ENABLE_TESTING)
            # pyc files are generated in the build directory to support testing

            # create a list of all generated files
            unset(pysrcfiles)
            unset(pycfiles)

            foreach(pyfile ${PHASAR_PYTHON_INSTALL_FILES})
                get_filename_component(pyfile ${pyfile} ABSOLUTE)
                list(APPEND pysrcfiles ${pyfile})

                # determine if this file is in the source or binary directory
                file(RELATIVE_PATH source_rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${pyfile})
                string(LENGTH "${source_rel_path}" source_rel_path_len)
                file(RELATIVE_PATH binary_rel_path ${CMAKE_CURRENT_BINARY_DIR} ${pyfile})
                string(LENGTH "${binary_rel_path}" binary_rel_path_len)

                # and set the generated path appropriately
                if(${source_rel_path_len} GREATER ${binary_rel_path_len})
                    set(pygenfile ${CMAKE_CURRENT_BINARY_DIR}/${binary_rel_path})
                else()
                    set(pygenfile ${CMAKE_CURRENT_BINARY_DIR}/${source_rel_path})
                endif()

                list(APPEND pycfiles ${pygenfile}c)

                # ensure generation path exists
                get_filename_component(pygen_path ${pygenfile} PATH)
                file(MAKE_DIRECTORY ${pygen_path})
            endforeach(pyfile)

            if(NOT PHASAR_PYTHON_INSTALL_DEPENDS)
                set(PHASAR_PYTHON_INSTALL_DEPENDS ${pysrcfiles})
            endif()

            # the command to generate the pyc files
            add_custom_command(
                DEPENDS ${PHASAR_PYTHON_INSTALL_DEPENDS}
                OUTPUT ${pycfiles}
                COMMAND ${PYTHON_EXECUTABLE} ${PROJECT_BINARY_DIR}/python_compile_helper.py
                ${pysrcfiles} ${pycfiles})
            set(python_install_gen_targets ${pycfiles})

            python_unique_target("pygen" ${python_install_gen_targets})
        endif(ENABLE_TESTING)

    # ###################################################################
    elseif(PHASAR_PYTHON_INSTALL_DIRECTORY)
        # ###################################################################
        install(
            DIRECTORY ${PHASAR_PYTHON_INSTALL_DIRECTORY}
            DESTINATION ${PHASAR_PYTHON_INSTALL_DESTINATION}
            ${PHASAR_PYTHON_INSTALL_UNPARSED_ARGUMENTS})

        if(ENABLE_TESTING)
            # pyc files are generated in the build directory to support testing

            # collect all python files in given directories
            # #############################################
            unset(pysrcfiles)

            foreach(pydir ${PHASAR_PYTHON_INSTALL_DIRECTORY})
                file(GLOB_RECURSE pysrcfiles_tmp "${pydir}/*.py")
                list(APPEND pysrcfiles ${pysrcfiles_tmp})
            endforeach(pydir)

            # build target lists
            # ##################
            unset(pycfiles) # pyc targets
            unset(pygen_paths) # all paths of pyc targets

            foreach(pyfile ${pysrcfiles})
                # determine if this file is in the source or binary directory
                file(RELATIVE_PATH source_rel_path ${CMAKE_CURRENT_SOURCE_DIR} ${pyfile})
                string(LENGTH "${source_rel_path}" source_rel_path_len)
                file(RELATIVE_PATH binary_rel_path ${CMAKE_CURRENT_BINARY_DIR} ${pyfile})
                string(LENGTH "${binary_rel_path}" binary_rel_path_len)

                # and set the generated path appropriately
                if(${source_rel_path_len} GREATER ${binary_rel_path_len})
                    set(pygenfile ${CMAKE_CURRENT_BINARY_DIR}/${binary_rel_path})
                else()
                    set(pygenfile ${CMAKE_CURRENT_BINARY_DIR}/${source_rel_path})
                endif()

                list(APPEND pycfiles "${pygenfile}c")

                get_filename_component(pygen_path "${pygenfile}" DIRECTORY)
                list(APPEND pygen_paths "${pygen_path}")
                file(MAKE_DIRECTORY "${pygen_path}")
            endforeach(pyfile)

            list(REMOVE_DUPLICATES pygen_paths)
            list(SORT pygen_paths)

            # generate the pyc files
            # #########################
            add_custom_command(
                DEPENDS ${pysrcfiles}
                OUTPUT ${pycfiles}
                COMMAND ${PYTHON_EXECUTABLE} ${PROJECT_BINARY_DIR}/python_compile_helper.py
                ${pysrcfiles} ${pycfiles})
            set(python_install_gen_targets ${pycfiles})

            # per-directory install rules
            # ###########################
            foreach(pygen_path ${pygen_paths})
                # find all targets in that directory (no "list(FILTER ...)")
                unset(pygen_path_targets)

                foreach(pyget_target ${python_install_gen_targets})
                    get_filename_component(pyget_target_path "${pyget_target}" PATH)

                    if(pygen_path STREQUAL pyget_target_path)
                        list(APPEND pygen_path_targets "${pyget_target}")
                    endif()
                endforeach(pyget_target)

                # install relative to current binary dir
                file(RELATIVE_PATH pygen_path_rel "${CMAKE_CURRENT_BINARY_DIR}"
                    "${pygen_path}")
                list(SORT pygen_path_targets)
            endforeach(pygen_path)

            python_unique_target("pygen" ${python_install_gen_targets})
        endif(ENABLE_TESTING)

    # ###################################################################
    elseif(PHASAR_PYTHON_INSTALL_PROGRAMS)
        # ###################################################################
        set(pyexe_native "/usr/bin/env ${PYTHON_EXECUTABLE}")

        if(CMAKE_CROSSCOMPILING)
            set(pyexe_native "/usr/bin/env python")
        endif()

        foreach(pyfile ${PHASAR_PYTHON_INSTALL_PROGRAMS})
            get_filename_component(pyfile_name ${pyfile} NAME)
            get_filename_component(pyfile ${pyfile} ABSOLUTE)
            string(REPLACE "${PROJECT_SOURCE_DIR}" "${PROJECT_BINARY_DIR}" pyexefile
                "${pyfile}.py")
            list(APPEND python_install_gen_targets ${pyexefile})

            get_filename_component(pyexefile_path ${pyexefile} PATH)
            file(MAKE_DIRECTORY ${pyexefile_path})

            add_custom_command(
                OUTPUT ${pyexefile}
                DEPENDS ${pyfile}
                COMMAND
                ${PYTHON_EXECUTABLE} -c
                "import re; R=re.compile('^\#!.*$\\n',flags=re.MULTILINE); open(r'${pyexefile}','w',encoding='utf-8').write(r'\#!${pyexe_native}'+'\\n'+R.sub('',open(r'${pyfile}','r',encoding='utf-8').read()))"
                COMMENT "Shebangin ${pyfile_name}"
                VERBATIM)

            install(
                PROGRAMS ${pyexefile}
                RENAME ${pyfile_name}
                DESTINATION ${PHASAR_PYTHON_INSTALL_DESTINATION}
                ${PHASAR_PYTHON_INSTALL_UNPARSED_ARGUMENTS})
        endforeach(pyfile)

        python_unique_target("pygen" ${python_install_gen_targets})
    endif()
endfunction(PHASAR_PYTHON_INSTALL)

# #######################################################################
# Write the python helper script that generates byte code files
# #######################################################################
file(
    WRITE ${PROJECT_BINARY_DIR}/python_compile_helper.py
    "
import sys, py_compile
files = sys.argv[1:]
srcs, gens = files[:len(files)//2], files[len(files)//2:]
for src, gen in zip(srcs, gens):
    py_compile.compile(file=src, cfile=gen, doraise=True)
")


function(gen_py_propythonam_launcher)
    set(MULTI_ARGS PROGRAMS)
    cmake_parse_arguments(GEN_PY "" "${SINGLE_ARGS}" "${MULTI_ARGS}" ${ARGN})

    foreach(GEN_PY_PROGRAM ${GEN_PY_PROGRAMS})
        message(STATUS "Creating install rules for ${GEN_PY_PROGRAM}.sh")
        configure_file(
            ${CMAKE_SOURCE_DIR}/release/resources/py_launcher.sh.in
            ${CMAKE_BINARY_DIR}/${GEN_PY_PROGRAM}.sh
            @ONLY
        )
        install(PROGRAMS
            ${CMAKE_BINARY_DIR}/${GEN_PY_PROGRAM}.sh
            DESTINATION ${PHASAR_RUNTIME_DIR}
        )
    endforeach()
endfunction()
