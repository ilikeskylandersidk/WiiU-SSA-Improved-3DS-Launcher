# Stand-in runtime: the translated game plus the Wii U system functions written
# so far.
cmake_minimum_required(VERSION 3.25)
project(ssaport LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ZLIB REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
# Vulkan and the GLSL compiler come from the Vulkan SDK.
find_package(Vulkan REQUIRED)
find_library(SHADERC_LIBRARY NAMES shaderc_shared shaderc REQUIRED HINTS $ENV{VULKAN_SDK}/Lib)

set(GEN_DIR "" CACHE PATH "cafe-recomp output directory")
include(${GEN_DIR}/sources.cmake)

set(RECOMP ${CMAKE_CURRENT_SOURCE_DIR}/../tools/recomp)

# SDL2 reads the game controllers (DualSense and Xbox among them). Its official
# development package is unpacked here: see README.md.
if(WIN32)
    set(SDL2_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../reference/SDL2/SDL2-2.32.10)
    find_package(SDL2 REQUIRED CONFIG PATHS ${SDL2_ROOT}/cmake NO_DEFAULT_PATH)
    set(HOST_SOURCES host/audio.cpp host/window.cpp host/input.cpp)
else()
    # Linux (the Steam Deck): SDL3 does the window, the sound and the controllers.
    find_package(SDL3 REQUIRED CONFIG)
    find_package(Freetype REQUIRED)
    find_package(Threads REQUIRED)
    set(HOST_SOURCES linux/audio.cpp linux/window.cpp linux/input.cpp linux/win32.cpp linux/gdiplus.cpp)
endif()

# AMD's surface address library (MIT), which gives the Wii U GPU's picture
# layouts. Fetched separately: see README.md.
set(ADDRLIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../reference/addrlib)
if(NOT EXISTS ${ADDRLIB_DIR}/src/addrinterface.cpp)
    message(FATAL_ERROR "reference/addrlib is missing: see README.md")
endif()
add_library(amd_addrlib STATIC
    ${ADDRLIB_DIR}/src/addrinterface.cpp
    ${ADDRLIB_DIR}/src/core/addrelemlib.cpp
    ${ADDRLIB_DIR}/src/core/addrlib.cpp
    ${ADDRLIB_DIR}/src/core/addrobject.cpp
    ${ADDRLIB_DIR}/src/r600/r600addrlib.cpp)
target_include_directories(amd_addrlib SYSTEM PUBLIC ${ADDRLIB_DIR}/include)
target_include_directories(amd_addrlib PRIVATE ${ADDRLIB_DIR}/src)
target_compile_options(amd_addrlib PRIVATE -w)

# The game loader is the recompiler's own, so both place the image identically.
# All sources go straight into the executable: a system function defined here
# replaces the generated "unimplemented" placeholder of the same name.
add_executable(ssaport
    main.cpp
    memory.cpp
    diagnostics.cpp
    dispatch.cpp
    debug_menu.cpp
    mod.cpp
    settings.cpp
    exports.cpp
    sysmem.cpp
    os/thread.cpp
    os/sync.cpp
    os/alarm.cpp
    os/heap.cpp
    os/coreinit_misc.cpp
    os/guest_format.cpp
    os/dynload.cpp
    os/fs.cpp
    os/system_config.cpp
    os/stubs.cpp
    os/ax.cpp
    os/snd_user.cpp
    host/picker.cpp
    os/input.cpp
    os/hid.cpp
    os/account.cpp
    portal/portal.cpp
    os/erreula.cpp
    os/proc_ui.cpp
    gx2/cbpool.cpp
    gx2/display.cpp
    gx2/draw.cpp
    gx2/extra.cpp
    gx2/format.cpp
    gx2/gx2r.cpp
    gx2/registers.cpp
    gx2/shader.cpp
    gx2/state.cpp
    gx2/surface.cpp
    gx2/texture.cpp
    gpu/command_processor.cpp
    gpu/display.cpp
    gpu/null_backend.cpp
    gpu/replacements.cpp
    gpu/shader_dump.cpp
    gpu/tiling.cpp
    gpu/vulkan/context.cpp
    gpu/vulkan/draw.cpp
    gpu/vulkan/formats.cpp
    gpu/vulkan/interpolate.cpp
    gpu/vulkan/present.cpp
    gpu/vulkan/png.cpp
    gpu/vulkan/renderer.cpp
    gpu/vulkan/targets.cpp
    gpu/vulkan/textures.cpp
    latte/isa.cpp
    latte/decode.cpp
    latte/disassemble.cpp
    latte/environment.cpp
    latte/translate.cpp
    ${HOST_SOURCES}
    ${RECOMP}/src/rpx.cpp
    ${CAFE_GENERATED_SOURCES})
# The program is named after the game. Its icon is art from the player's own
# copy of the game, so it lives under the git-ignored game/ folder and is used
# when present.
set_target_properties(ssaport PROPERTIES OUTPUT_NAME "Skylanders Spyro's Adventure")
set(GAME_ICON ${CMAKE_CURRENT_SOURCE_DIR}/../game/icon/spyro.ico)
if(WIN32 AND EXISTS ${GAME_ICON})
    enable_language(RC)
    file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/icon.rc "1 ICON \"${GAME_ICON}\"\n")
    target_sources(ssaport PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/icon.rc)
endif()
target_include_directories(ssaport PRIVATE . include ${RECOMP}/include ${RECOMP}/src)
target_compile_definitions(ssaport PRIVATE _CRT_SECURE_NO_WARNINGS)
# Vulkan enums are signed with this compiler; the renderer puts them in unsigned flags.
target_compile_options(ssaport PRIVATE -Wno-c++11-narrowing)
target_link_libraries(ssaport PRIVATE ZLIB::ZLIB
    OpenSSL::Crypto Vulkan::Vulkan ${SHADERC_LIBRARY} amd_addrlib)
if(NOT WIN32)
    # linux/include has the small part of windows.h the shared code uses.
    target_include_directories(ssaport PRIVATE linux/include)
    target_compile_options(ssaport PRIVATE -include ${CMAKE_CURRENT_SOURCE_DIR}/linux/include/compat.h)
    target_link_libraries(ssaport PRIVATE SDL3::SDL3 Freetype::Freetype Threads::Threads)
    return()
endif()
target_link_libraries(ssaport PRIVATE bcrypt SDL2::SDL2 comdlg32 shell32 ole32 gdiplus)
target_link_options(ssaport PRIVATE -municode -Wl,/MAP)
# No console window beside the game (it showed when the launcher started it).
# The messages still go to ssaport.log, and to the terminal the program was
# started from (main.cpp).
set_target_properties(ssaport PROPERTIES WIN32_EXECUTABLE ON)
target_link_options(ssaport PRIVATE -Wl,/ENTRY:wmainCRTStartup)
add_custom_command(TARGET ssaport POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:SDL2::SDL2> $<TARGET_FILE_DIR:ssaport>)
