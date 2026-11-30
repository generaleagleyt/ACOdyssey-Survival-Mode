cmake_minimum_required(VERSION 3.20)
project(SurvivalMod LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C runtime: the .asi has no extra DLL dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(EXT ${CMAKE_CURRENT_SOURCE_DIR}/external)

add_library(minhook STATIC
    ${EXT}/minhook/src/buffer.c
    ${EXT}/minhook/src/hook.c
    ${EXT}/minhook/src/trampoline.c
    ${EXT}/minhook/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${EXT}/minhook/include)

add_library(imgui STATIC
    ${EXT}/imgui/imgui.cpp
    ${EXT}/imgui/imgui_draw.cpp
    ${EXT}/imgui/imgui_tables.cpp
    ${EXT}/imgui/imgui_widgets.cpp
    ${EXT}/imgui/backends/imgui_impl_dx11.cpp
    ${EXT}/imgui/backends/imgui_impl_win32.cpp)
target_include_directories(imgui PUBLIC ${EXT}/imgui)
target_compile_definitions(imgui PUBLIC IMGUI_IMPL_WIN32_DISABLE_GAMEPAD IMGUI_DISABLE_DEMO_WINDOWS)

add_library(Survival SHARED
    src/main.cpp
    src/log.cpp
    src/config.cpp
    src/sigscan.cpp
    src/overlay.cpp
    src/inventory.cpp
    src/effects.cpp
    src/gameevents.cpp
    src/saves.cpp
    src/objectlog.cpp
    src/pack.cpp
    src/player.cpp
    src/input.cpp
    src/valuetrace.cpp
    src/survival.cpp)
target_link_libraries(Survival PRIVATE minhook imgui d3d11 dxgi d3dcompiler)
target_compile_definitions(Survival PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(Survival PRIVATE /W4 /utf-8)
set_target_properties(Survival PROPERTIES SUFFIX ".asi")

# Stand-in "game" used to test the plugin without launching AC Odyssey.
add_executable(TestHost test/host.cpp)
target_link_libraries(TestHost PRIVATE d3d11 dxgi)
target_compile_definitions(TestHost PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

# Fake Ubisoft save library for TestHost's "saves" scenario (built next to TestHost.exe).
add_library(FakeUplay SHARED test/fake_uplay.cpp)
set_target_properties(FakeUplay PROPERTIES OUTPUT_NAME "uplay_r1_loader64")
