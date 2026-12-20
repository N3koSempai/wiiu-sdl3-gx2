cmake_minimum_required(VERSION 3.20)
project(sdl3_minimal C)

find_package(SDL3 REQUIRED CONFIG)

add_executable(sdl3_minimal src/main.c)
target_link_libraries(sdl3_minimal PRIVATE SDL3::SDL3)

# devkitPro CMake helpers (from $DEVKITPRO/cmake/Platform/CafeOS.cmake)
wut_create_rpx(sdl3_minimal)
wut_create_wuhb(sdl3_minimal)
