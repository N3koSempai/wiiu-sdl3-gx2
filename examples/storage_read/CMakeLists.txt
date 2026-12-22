cmake_minimum_required(VERSION 3.20)
project(storage_read C)

# Self-checking tests of read-only storage buffers / textures in graphics shaders (SDL_gpu on GX2).
# By default it links the project's SDL (external/SDL, workspace/sdl_build). To test a driver branch:
#   cmake -DSDL_SRC=<sdl source> -DSDL_BLD=<sdl build dir> ...
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build directory (libSDL3.a)")
set(STORAGE_NET_HOST "" CACHE STRING "PC IPv4 to send the UDP log to (empty = no UDP)")

add_executable(storage_read src/main.c)
target_include_directories(storage_read PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(storage_read PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(storage_read PRIVATE -Wall -Wno-unused-function)
if(STORAGE_NET_HOST)
  target_compile_definitions(storage_read PRIVATE STORAGE_NET_HOST="${STORAGE_NET_HOST}")
endif()
target_link_libraries(storage_read PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(storage_read)
wut_create_wuhb(storage_read NAME "storage_read")
