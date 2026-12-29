cmake_minimum_required(VERSION 3.14)
project(baldi_like C)
set(CMAKE_C_STANDARD 99)

# Uses an installed raylib if found, otherwise downloads it.
find_package(raylib 5.0 QUIET)
if(NOT raylib_FOUND)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(raylib GIT_REPOSITORY https://github.com/raysan5/raylib.git
                                GIT_TAG 5.5 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(raylib)
endif()

# Portable game code
set(GAME_SOURCES
    src/main.c src/game.c src/objects.c src/map.c src/collision.c
    src/platform_common.c)

# Backend: swap this one file (and the define) when porting.
set(BACKEND_SOURCES src/platform_raylib.c)

add_executable(game ${GAME_SOURCES} ${BACKEND_SOURCES})
target_compile_definitions(game PRIVATE PLATFORM_BACKEND_RAYLIB)
target_link_libraries(game PRIVATE raylib)
if(UNIX AND NOT APPLE)
    target_link_libraries(game PRIVATE m)
endif()
