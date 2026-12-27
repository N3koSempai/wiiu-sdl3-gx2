cmake_minimum_required(VERSION 3.20)
project(rgpu_check C)

# Orientation test of the gpu render driver (SDL_Renderer on SDL_gpu on this project's GX2 backend).
# Needs the SDL built by tools/build-sdl.sh (workspace/sdl_build). Logs go over UDP: tools/dev-run.sh.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build tree (built with SDL_RENDER_GPU=ON)")

add_executable(rgpu_check src/main.c)
target_include_directories(rgpu_check PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(rgpu_check PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(rgpu_check PRIVATE -Wall)
# Build for Cemu: cmake -DRGPU_CEMU=ON (sets the uniform-invalidation hint Cemu needs)
option(RGPU_CEMU "Set SDL_GPU_GX2_UBO_INVALIDATE=perpush for Cemu" OFF)
if(RGPU_CEMU)
  target_compile_definitions(rgpu_check PRIVATE RGPU_CEMU=1)
endif()
target_link_libraries(rgpu_check PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(rgpu_check)
wut_create_wuhb(rgpu_check NAME "Render gpu check")
