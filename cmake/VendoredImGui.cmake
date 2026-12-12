# VendoredImGui.cmake — compiles offline Dear ImGui + ImPlot with the
# SDL2 / OpenGL3 backend into an OBJECT library consumed by phasar_gui.

set(_GUI_SRC "${PHASAR_THIRD_PARTY_DIR}/gui")

find_package(SDL2 QUIET)
if(SDL2_FOUND)
    set(_GUI_SDL_INCLUDES ${SDL2_INCLUDE_DIRS})
    list(APPEND PHASAR_GUI_LINK_LIBS ${SDL2_LIBRARIES})
elseif(PkgConfig_FOUND)
    pkg_check_modules(_GUI_SDL2 QUIET sdl2)
    if(_GUI_SDL2_FOUND)
        set(_GUI_SDL_INCLUDES ${_GUI_SDL2_INCLUDE_DIRS})
        list(APPEND PHASAR_GUI_LINK_LIBS ${_GUI_SDL2_LIBRARIES})
    endif()
endif()

if(NOT _GUI_SDL_INCLUDES)
    message(WARNING "PHASAR_WITH_GUI=ON but SDL2 not found; disabling phasar_gui")
    set(PHASAR_WITH_GUI OFF)
    return()
endif()

find_package(OpenGL QUIET)
if(NOT OPENGL_FOUND AND NOT OPENGL_opengl_LIBRARY)
    message(WARNING "PHASAR_WITH_GUI=ON but OpenGL not found; disabling phasar_gui")
    set(PHASAR_WITH_GUI OFF)
    return()
endif()
list(APPEND PHASAR_GUI_LINK_LIBS ${OPENGL_LIBRARIES})

set(_GUI_SOURCES
    "${_GUI_SRC}/imgui/imgui.cpp"
    "${_GUI_SRC}/imgui/imgui_draw.cpp"
    "${_GUI_SRC}/imgui/imgui_tables.cpp"
    "${_GUI_SRC}/imgui/imgui_widgets.cpp"
    "${_GUI_SRC}/imgui/imgui_impl_sdl2.cpp"
    "${_GUI_SRC}/imgui/imgui_impl_opengl3.cpp"
    "${_GUI_SRC}/implot/implot.cpp"
    "${_GUI_SRC}/implot/implot_items.cpp"
)

add_library(phasar_gui_objs OBJECT ${_GUI_SOURCES})
set_target_properties(phasar_gui_objs PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
)

target_include_directories(phasar_gui_objs
    PUBLIC
        $<BUILD_INTERFACE:${_GUI_SRC}/imgui>
        $<BUILD_INTERFACE:${_GUI_SRC}/implot>
    PRIVATE
        ${_GUI_SDL_INCLUDES}
)

target_compile_definitions(phasar_gui_objs PRIVATE
    IMGUI_DEFINE_MATH_OPERATORS
)

set(PHASAR_GUI_INCLUDE_DIRS
    "${_GUI_SRC}/imgui"
    "${_GUI_SRC}/implot"
)

message(STATUS "Phasar: vendored Dear ImGui 1.90.9 + ImPlot 0.16 enabled (SDL2 + OpenGL3)")
