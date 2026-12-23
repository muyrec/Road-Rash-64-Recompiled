cmake_minimum_required(VERSION 3.20)
project(RR64Recomp LANGUAGES C CXX)
# Road Rash 64: Recompiled. The game's own code is not in this project or in the built app: the app
# reads it from the player's ROM and recompiles it on the device when the game starts (src/live.cpp).

set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

if (ANDROID OR (WIN32 AND CMAKE_CROSSCOMPILING))
    # SDL2 from source (Android: libSDL2.so plus the Java side in android/; Windows: SDL2.dll)
    set(SDL_SHARED ON CACHE BOOL "" FORCE)
    set(SDL_STATIC OFF CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    add_subdirectory(${CMAKE_SOURCE_DIR}/lib/SDL2 ${CMAKE_BINARY_DIR}/SDL2)
endif()

set(RT64_STATIC TRUE)
if (NOT WIN32)
    set(RT64_SDL_WINDOW_VULKAN TRUE)
endif()
add_compile_definitions(HLSL_CPU)
add_subdirectory(${CMAKE_SOURCE_DIR}/lib/rt64 ${CMAKE_BINARY_DIR}/rt64)
add_subdirectory(${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime ${CMAKE_BINARY_DIR}/N64ModernRuntime)
target_include_directories(rt64 PRIVATE ${CMAKE_BINARY_DIR}/rt64/src)

if (MINGW)
    # D3D12/DXGI/DXC interface IDs for GCC (see cmake/winshim/rr64_mingw_d3d.h)
    set(RR64_D3D_SHIM -include ${CMAKE_SOURCE_DIR}/cmake/winshim/rr64_mingw_d3d.h)
    target_compile_options(rt64 PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${RR64_D3D_SHIM}>)
    target_compile_options(plume PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${RR64_D3D_SHIM}>)
    target_link_libraries(rt64 dwmapi d3dcompiler_47)
endif()

set(RUNTIME_INCLUDES
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/ultramodern/include
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/librecomp/include
    ${CMAKE_SOURCE_DIR}/lib/N64ModernRuntime/N64Recomp/include)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    if(MSVC)
        add_compile_options(/arch:AVX)
    else()
        add_compile_options(-msse4.1)
    endif()
endif()

# the menu font (Anton, SIL Open Font License), embedded as a C array
set(FONT_TTF ${CMAKE_SOURCE_DIR}/assets/fonts/Anton-Regular.ttf)
set(FONT_H ${CMAKE_BINARY_DIR}/generated/font_anton.h)
file(READ ${FONT_TTF} FONT_HEX HEX)
string(LENGTH "${FONT_HEX}" FONT_HEX_LEN)
math(EXPR FONT_SIZE "${FONT_HEX_LEN} / 2")
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," FONT_ARRAY "${FONT_HEX}")
file(WRITE ${FONT_H} "#pragma once\nstatic const unsigned char FONT_ANTON[] = {${FONT_ARRAY}};\nstatic const unsigned long FONT_ANTON_SIZE = ${FONT_SIZE};\n")

set(APP_SOURCES
    src/main.cpp
    src/render.cpp
    src/live.cpp
    src/input.cpp
    src/pak.cpp
    src/crash_android.cpp
    src/menu.cpp
    src/audio_hle.cpp
    src/hle/alist.c
    src/hle/alist_naudio.c
    src/hle/audio.c
    src/hle/memory.c)
# Development only: compare the built-in audio player against the microcode recompiled from your ROM
# (needs rsp/aspMain.cpp from tools/generate.sh). Never on for builds you share.
option(RR64_AUDIO_COMPARE "Build the audio comparison aid" OFF)
# Development only: link the build-time C version of the game code instead of recompiling it on the
# device (needs RecompiledFuncs/ from tools/generate.sh), to compare speed and behaviour.
option(RR64_BUILDTIME_CODE "Use the build-time game code (development only)" OFF)
if (RR64_BUILDTIME_CODE)
    list(REMOVE_ITEM APP_SOURCES src/live.cpp)
    list(APPEND APP_SOURCES src/dev_buildtime.cpp)
endif()
if (RR64_AUDIO_COMPARE)
    list(APPEND APP_SOURCES rsp/aspMain.cpp)
endif()
if (ANDROID)
    # SDLActivity loads libmain.so and calls SDL_main
    add_library(RR64Recomp SHARED ${APP_SOURCES})
    set_target_properties(RR64Recomp PROPERTIES OUTPUT_NAME main)
    target_link_options(RR64Recomp PRIVATE -Wl,-z,max-page-size=16384)
elseif (WIN32)
    add_executable(RR64Recomp WIN32 ${APP_SOURCES} assets/windows/app.rc)
    set_target_properties(RR64Recomp PROPERTIES OUTPUT_NAME RR64Recompiled)
else()
    add_executable(RR64Recomp ${APP_SOURCES})
    set_target_properties(RR64Recomp PROPERTIES OUTPUT_NAME RR64Recompiled)
endif()
target_include_directories(RR64Recomp PRIVATE ${RUNTIME_INCLUDES} ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/lib/rt64/src ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/hlslpp/include
    ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/plume ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/imgui ${CMAKE_BINARY_DIR}/rt64/src ${CMAKE_BINARY_DIR}/generated)
if (RR64_AUDIO_COMPARE)
    target_compile_definitions(RR64Recomp PRIVATE RR64_AUDIO_COMPARE)
endif()
target_compile_definitions(RR64Recomp PRIVATE VK_NO_PROTOTYPES IMGUI_IMPL_VULKAN_NO_PROTOTYPES HLSL_CPU)
if (WIN32)
    target_include_directories(RR64Recomp PRIVATE ${CMAKE_SOURCE_DIR}/lib/rt64/src/contrib/dxc/inc)
    if (MINGW)
        target_compile_options(RR64Recomp PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${RR64_D3D_SHIM}>)
    endif()
endif()
if(RT64_SDL_WINDOW_VULKAN AND NOT WIN32)
    target_compile_definitions(RR64Recomp PRIVATE PLUME_SDL_VULKAN_ENABLED RT64_SDL_WINDOW_VULKAN)
endif()
target_link_libraries(RR64Recomp PRIVATE librecomp ultramodern rt64 N64Recomp LiveRecomp)
if (RR64_BUILDTIME_CODE)
    add_library(RecompiledFuncs STATIC)
    file(GLOB FUNC_SOURCES ${CMAKE_SOURCE_DIR}/RecompiledFuncs/funcs_*.c)
    target_sources(RecompiledFuncs PRIVATE ${FUNC_SOURCES})
    target_include_directories(RecompiledFuncs PRIVATE ${RUNTIME_INCLUDES} ${CMAKE_SOURCE_DIR}/RecompiledFuncs)
    target_compile_options(RecompiledFuncs PRIVATE -fno-strict-aliasing -Wno-unused-variable -Wno-unused-but-set-variable -Wno-implicit-function-declaration -Wno-all)
    target_include_directories(RR64Recomp PRIVATE ${CMAKE_SOURCE_DIR}/RecompiledFuncs)
    target_link_libraries(RR64Recomp PRIVATE RecompiledFuncs)
endif()

if (ANDROID)
    target_link_libraries(RR64Recomp PRIVATE SDL2::SDL2 android log)
elseif (WIN32)
    if (NOT TARGET SDL2::SDL2)
        find_package(SDL2 REQUIRED)
    endif()
    target_link_libraries(RR64Recomp PRIVATE SDL2::SDL2main SDL2::SDL2 nfd)
else()
    find_package(SDL2 REQUIRED)
    target_link_libraries(RR64Recomp PRIVATE SDL2::SDL2 pthread nfd)
endif()
