cmake_minimum_required(VERSION 3.20)
project(gpu_extra C)

# SDL3 compilado SIN modificar (tools/build-sdl.sh) + driver GX2 propio (src/gpu_gx2), fuera del árbol de SDL.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)

add_executable(gpu_extra
  src/main.c ../gpu_suite/src/suite.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)

target_include_directories(gpu_extra PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_LIST_DIR}/../gpu_suite/src ${CMAKE_CURRENT_LIST_DIR}/../gpu_suite ${CMAKE_CURRENT_LIST_DIR}/../gpu_bench/src ${CMAKE_CURRENT_LIST_DIR}/src)
target_compile_definitions(gpu_extra PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(gpu_extra PRIVATE -Wall -Wno-unused-function)
target_link_libraries(gpu_extra PRIVATE ${SDL_BLD}/libSDL3.a)


option(GPU_SUITE_CEMU "uniforms por push (para Cemu)" OFF)
if(GPU_SUITE_CEMU)
  target_compile_definitions(gpu_extra PRIVATE GPU_SUITE_CEMU)
endif()
wut_create_rpx(gpu_extra)
wut_create_wuhb(gpu_extra)
