cmake_minimum_required(VERSION 3.20)
project(gpu_examples C)

# Los ejemplos de SDL_gpu_examples (zlib) se compilan tal cual desde external/SDL_gpu_examples (tools/fetch-gpu-examples.sh),
# salvo Common.c, que se sustituye por src/Common.c (carga de shaders .gsh del driver GX2).
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)
set(EXD ${ROOT}/external/SDL_gpu_examples)
file(GLOB EX_SRC ${EXD}/Examples/*.c)
list(FILTER EX_SRC EXCLUDE REGEX "/(Common|main)\\.c$")

add_executable(gpu_examples
  src/main.c src/Common.c ${EX_SRC} ${ROOT}/examples/gpu_suite/src/suite.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)

target_include_directories(gpu_examples PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR}/src
  ${EXD}/Examples ${EXD} ${ROOT}/examples/gpu_suite/src ${ROOT}/examples/gpu_suite ${ROOT}/examples/gpu_bench/src)
target_compile_definitions(gpu_examples PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(gpu_examples PRIVATE -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable -Wno-unused-parameter)
target_link_libraries(gpu_examples PRIVATE ${SDL_BLD}/libSDL3.a)

option(GPU_SUITE_CEMU "uniforms por push (para Cemu)" OFF)
if(GPU_SUITE_CEMU)
  target_compile_definitions(gpu_examples PRIVATE GPU_SUITE_CEMU)
endif()
wut_create_rpx(gpu_examples)
wut_create_wuhb(gpu_examples)
