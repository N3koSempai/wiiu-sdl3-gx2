cmake_minimum_required(VERSION 3.20)
project(storage_fg C)

# Diagnostic: does a read-only storage buffer binding survive a foreground change (HOME menu)?
#   cmake -DSDL_SRC=<sdl source> -DSDL_BLD=<sdl build dir> ...
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build directory (libSDL3.a)")

add_executable(storage_fg src/main.c)
target_include_directories(storage_fg PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${CMAKE_CURRENT_LIST_DIR}/../storage_read)
target_compile_definitions(storage_fg PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(storage_fg PRIVATE -Wall -Wno-unused-function)
target_link_libraries(storage_fg PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(storage_fg)
wut_create_wuhb(storage_fg NAME "storage_fg")
