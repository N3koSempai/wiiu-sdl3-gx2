cmake_minimum_required(VERSION 3.20)
project(gpu_orient C)

# Direct SDL_gpu test of the coordinate convention (NDC +Y up) and the winding/culling rules on the GX2 backend.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)

add_executable(gpu_orient src/main.c)
target_include_directories(gpu_orient PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(gpu_orient PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(gpu_orient PRIVATE -Wall)
option(GPU_ORIENT_CEMU "Set SDL_GPU_GX2_UBO_INVALIDATE=perpush for Cemu" OFF)
if(GPU_ORIENT_CEMU)
  target_compile_definitions(gpu_orient PRIVATE GPU_ORIENT_CEMU=1)
endif()
target_link_libraries(gpu_orient PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(gpu_orient)
wut_create_wuhb(gpu_orient NAME "SDL_gpu orientation check")
