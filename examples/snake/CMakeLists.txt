cmake_minimum_required(VERSION 3.20)
project(snake C)

# Snake (SDL's public-domain demo) drawn through SDL's "gpu" render driver, i.e. through SDL_gpu and this project's GX2 backend.
# Needs the SDL built by tools/enable-render-gpu.sh (workspace/sdl_build_rgpu). Logs go over UDP: tools/dev-run.sh.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build_rgpu CACHE PATH "SDL build tree (built with SDL_RENDER_GPU=ON)")

add_executable(snake src/snake.c)
target_include_directories(snake PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(snake PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(snake PRIVATE -Wall)
# Build for Cemu: cmake -DSNAKE_CEMU=ON (sets the uniform-invalidation hint Cemu needs)
option(SNAKE_CEMU "Set SDL_GPU_GX2_UBO_INVALIDATE=perpush for Cemu" OFF)
if(SNAKE_CEMU)
  target_compile_definitions(snake PRIVATE SNAKE_CEMU=1)
endif()
target_link_libraries(snake PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(snake)
wut_create_wuhb(snake NAME "Snake (SDL_gpu on GX2)")
