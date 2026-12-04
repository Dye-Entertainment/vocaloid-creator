cmake_minimum_required(VERSION 3.28)

# MyVoice - Vocaloid Creator Studio
#
# Built on the EvoEngine (evogine) submodule: the engine provides the window manager (SDL3),
# the OpenGL graphics context, logging and the miniaudio audio backend. The application adds
# Dear ImGui (from evogine/thirdparty) for the studio UI and its own DSP/voicebank core.

set(EVOGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/evogine" CACHE PATH "Path to the evogine engine")
include(${EVOGINE_DIR}/src/cmake/evogine.cmake)
include(${EVOGINE_DIR}/src/cmake/cmake.cmake)

project(myvoice LANGUAGES C CXX)
set(APPLICATION_TARGET myvoice)
set(PROJECT_ROOT_DIR ${CMAKE_CURRENT_LIST_DIR})
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(MYVOICE_BUILD_TESTS "Build the MyVoice core unit tests" ON)

set(WINDOW_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(WINDOW_BACKEND sdl CACHE STRING "Set backend" FORCE)
set(GRAPHICS_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(GRAPHICS_BACKEND opengl CACHE STRING "Set backend" FORCE)
set(RESOURCE_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(AUDIO_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(AUDIO_BACKEND miniaudio CACHE STRING "Set backend" FORCE)
set(SDL_EXTENSION_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(NLOHMANNJSON_EXTENSION_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(UTILS_ENABLED ON CACHE BOOL "Enable feature" FORCE)
set(ECS_ENABLED OFF CACHE BOOL "Disable feature" FORCE)
set(INPUT_ENABLED OFF CACHE BOOL "Disable feature" FORCE)
# The engine's ImGui extension generates its tool registry with the evogen tool; the studio
# draws its own UI, so ImGui is compiled directly from the engine's thirdparty checkout below.
set(IMGUI_EXTENSION_ENABLED OFF CACHE BOOL "Disable feature" FORCE)
set(EVOGINE_STAGING OFF CACHE BOOL "Disable evogen staging" FORCE)

add_subdirectory(${EVOGINE_DIR}/src engine_build)

set(IMGUI_DIR ${EVOGINE_DIR}/thirdparty/imgui)
add_library(myvoice_imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(myvoice_imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)
target_link_libraries(myvoice_imgui PUBLIC SDL3::Headers)
if(EMSCRIPTEN)
    target_compile_options(myvoice_imgui PRIVATE -sUSE_SDL=3)
endif()

# Engine-independent core: DSP, analysis, phoneme sets, voicebank model/storage, dialogue
# synthesis and the experimental singing preview. Shared by desktop, web and the unit tests.
file(GLOB MYVOICE_CORE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/src/core/*.cpp")
add_library(myvoice_core STATIC ${MYVOICE_CORE_SOURCES})
target_include_directories(myvoice_core PUBLIC
    "${CMAKE_CURRENT_LIST_DIR}/src"
    "${EVOGINE_DIR}/thirdparty/nlohmannjson/single_include"
)
if(NOT EMSCRIPTEN AND NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(myvoice_core PUBLIC Threads::Threads)
endif()

file(GLOB_RECURSE MYVOICE_APP_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/src/app/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/src/audio/*.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/src/platform/*.cpp"
)
file(GLOB_RECURSE MYVOICE_APP_HEADERS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/src/app/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/src/audio/*.h"
    "${CMAKE_CURRENT_LIST_DIR}/src/platform/*.h"
)
add_executable(myvoice ${MYVOICE_APP_SOURCES} ${MYVOICE_APP_HEADERS})
target_include_directories(myvoice PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/src"
    "${EVOGINE_DIR}/thirdparty/miniaudio"
)
target_link_libraries(myvoice PRIVATE evogine myvoice_core myvoice_imgui)
GENERATE_RESOURCE_HEADER()

if(EMSCRIPTEN)
    target_compile_definitions(myvoice PRIVATE MYVOICE_RESOURCE_DIR="/resources")
    set_target_properties(myvoice PROPERTIES SUFFIX ".html")
    target_link_options(myvoice PRIVATE
        "-sALLOW_MEMORY_GROWTH=1"
        "-sSTACK_SIZE=1048576"
        "-sFORCE_FILESYSTEM=1"
        "-sGL_ENABLE_GET_PROC_ADDRESS=1"
        "-sEXPORTED_FUNCTIONS=['_main','_myvoice_on_file_imported','_myvoice_on_persistence_ready']"
        "-sEXPORTED_RUNTIME_METHODS=['ccall','FS']"
        "-lidbfs.js"
        "SHELL:--preload-file ${CMAKE_CURRENT_LIST_DIR}/resources@/resources"
        "SHELL:--shell-file ${CMAKE_CURRENT_LIST_DIR}/web/shell.html"
    )
    set_property(TARGET myvoice APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_CURRENT_LIST_DIR}/web/shell.html"
    )
else()
    target_compile_definitions(myvoice PRIVATE
        MYVOICE_RESOURCE_DIR="${CMAKE_CURRENT_LIST_DIR}/resources"
    )
endif()

if(MYVOICE_BUILD_TESTS AND NOT EMSCRIPTEN)
    add_executable(myvoice-tests ${CMAKE_CURRENT_LIST_DIR}/tests/core_tests.cpp)
    target_link_libraries(myvoice-tests PRIVATE myvoice_core)
    target_compile_definitions(myvoice-tests PRIVATE
        MYVOICE_RESOURCE_DIR="${CMAKE_CURRENT_LIST_DIR}/resources"
    )
endif()
