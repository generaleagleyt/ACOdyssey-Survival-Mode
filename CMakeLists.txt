cmake_minimum_required(VERSION 3.20)
project(SurvivalMod LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static C runtime: the .asi has no extra DLL dependencies.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# The ACO Mod Kit (shared code and libraries): the master copy next to this project on the developer's PC, else the
# copy in kit/ (GitHub; scripts/sync-kit.ps1 refreshes it).
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../ACO Mod Kit/kit.cmake")
    set(ACO_KIT "${CMAKE_CURRENT_SOURCE_DIR}/../ACO Mod Kit")
else()
    set(ACO_KIT "${CMAKE_CURRENT_SOURCE_DIR}/kit")
endif()
include("${ACO_KIT}/kit.cmake")

add_library(Survival SHARED
    src/main.cpp
    src/config.cpp
    src/effects.cpp
    src/saves.cpp
    src/torches.cpp
    src/pack.cpp
    src/fasttravel.cpp
    src/gamepad.cpp
    src/survivalevents.cpp
    src/survival.cpp)
aco_kit_use(Survival log sigscan startup overlay input gameevents callwatch player inventory gamestates)
target_include_directories(Survival PRIVATE include)
target_compile_definitions(Survival PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_compile_options(Survival PRIVATE /W4 /utf-8)
set_target_properties(Survival PROPERTIES SUFFIX ".asi")

# Stand-in "game" used to test the plugin without launching AC Odyssey.
add_executable(TestHost test/host.cpp)
target_link_libraries(TestHost PRIVATE d3d11 dxgi xinput9_1_0)
target_compile_definitions(TestHost PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

# Fake Ubisoft save library for TestHost's "saves" scenario (built next to TestHost.exe).
add_library(FakeUplay SHARED test/fake_uplay.cpp)
set_target_properties(FakeUplay PROPERTIES OUTPUT_NAME "uplay_r1_loader64")
