cmake_minimum_required(VERSION 3.21)
project(ArcadeKongRecomp LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Use MSVC x64 for this build.")
endif()

set(NESRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/deps/nesrecomp" CACHE PATH "Clean NESRecomp checkout")
set(KONG_RECOMP_UI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/deps/recomp-ui" CACHE PATH "Clean recomp-ui checkout")
if(NOT EXISTS "${NESRECOMP_ROOT}/runner/cyc/cyc.cmake" OR
   NOT EXISTS "${KONG_RECOMP_UI_ROOT}/recomp_ui.cmake")
    message(FATAL_ERROR "Prepare NESRecomp and recomp-ui as described in the README.")
endif()

include(cmake/ArcadeBase.cmake)
kong_stage_dependency(nesrecomp "${NESRECOMP_ROOT}" engine)
kong_stage_dependency(recomp-ui "${KONG_RECOMP_UI_ROOT}" arcade_ui)

set(CYC_DIR "${engine}/runner/cyc")
set(RECOMP_UI_ROOT "${arcade_ui}" CACHE PATH "Staged Arcade UI" FORCE)
set(RECOMP_UI_SDL3 OFF CACHE BOOL "Use NESRecomp's SDL2 backend" FORCE)
set(RECOMP_UI_LANGUAGE es CACHE STRING "Launcher language" FORCE)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(SDL2_DIR "${engine}/runner/external/SDL2/cmake" CACHE PATH "Staged SDL2 SDK" FORCE)
include("${CYC_DIR}/cyc.cmake")
include("${RECOMP_UI_ROOT}/recomp_ui.cmake")

set(host ArcadeKongRecomp)
add_executable(${host} WIN32 src/main.c src/music.cpp)
target_compile_definitions(${host} PRIVATE
    _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE ARCADE_PC_BACKGROUND)
target_compile_options(${host} PRIVATE /utf-8)
target_link_options(${host} PRIVATE /ENTRY:mainCRTStartup)
target_link_libraries(${host} PRIVATE mfplat mfreadwrite mfuuid ole32 comdlg32)
target_sources(${host} PRIVATE
    src/native_mode.c
    src/native_title_audio.c
    src/kong_effects.c
    src/kong_records.c
    src/smooth_video.cpp
    src/player_colors.c
    ${NESRECOMP_CYC_SOURCES}
    "${CYC_DIR}/cyc_native_none.c")
set_source_files_properties("${CYC_DIR}/cyc_host.c" PROPERTIES
    COMPILE_DEFINITIONS "main=arcade_kong_host_main")
target_compile_features(${host} PRIVATE c_std_11 cxx_std_17)
target_compile_definitions(${host} PRIVATE
    ARCADE_NATIVE_MENU ARCADE_STAGE_EFFECTS
    CYC_GAME_PLAYERS=2 NESRECOMP_GAME_PLAYERS=2 CYC_GAME_REGION=0)
target_include_directories(${host} PRIVATE
    src ${NESRECOMP_CYC_INCLUDE_DIRS}
    "${RECOMP_UI_ROOT}/src/common" "${RECOMP_UI_ROOT}/src/common/backends/imgui")
target_link_libraries(${host} PRIVATE ${NESRECOMP_CYC_LIBRARIES})
set_property(TARGET ${host} PROPERTY NESRECOMP_CYCLE_BACKEND TRUE)
set_property(TARGET ${host} PROPERTY NESRECOMP_CYC_HOST_EXTRAS TRUE)

nesrecomp_cyc_enable_sdl(${host} NO_DEV_UI)
get_target_property(has_sdl ${host} NESRECOMP_CYC_SDL)
if(NOT has_sdl)
    message(FATAL_ERROR "SDL2 is required for the launcher.")
endif()

# Hash of the supported cartridge payload after the 16-byte header.
set(kong_sha256 "aa408f5a6b97c0d738e7e8b489a5617ad4a9ecdee2b05c4ee504210ce31b2825")
target_compile_definitions(${host} PRIVATE "KONG_PAYLOAD_SHA256=\"${kong_sha256}\"")
nesrecomp_cyc_enable_recomp_ui(${host} ROM_SHA256 "${kong_sha256}")

if(WIN32)
    add_custom_command(TARGET ${host} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:${host}>/assets"
        VERBATIM)
endif()
