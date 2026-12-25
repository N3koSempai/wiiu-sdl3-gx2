cmake_minimum_required(VERSION 3.20)
project(snake C)

# Snake (SDL's public-domain demo) drawn through SDL's "gpu" render driver, i.e. through SDL_gpu and this project's GX2 backend.
# Needs the SDL built by tools/build-sdl.sh (workspace/sdl_build). Logs go over UDP: tools/dev-run.sh.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build tree (built with SDL_RENDER_GPU=ON)")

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
option(USE_SDL3_MODULE "Link against the SDL3 module (sdl3.wms) instead of the static library" OFF)
if(USE_SDL3_MODULE)
  target_link_libraries(snake PRIVATE ${ROOT}/workspace/sdl3_import/libSDL3_module.a wut)
  set(SNAKE_NAME "Snake (module)")
else()
  target_link_libraries(snake PRIVATE ${SDL_BLD}/libSDL3.a wut)
  set(SNAKE_NAME "Snake (SDL_gpu on GX2)")
endif()
wut_create_rpx(snake)
wut_create_wuhb(snake NAME "${SNAKE_NAME}")
