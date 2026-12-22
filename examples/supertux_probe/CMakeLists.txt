cmake_minimum_required(VERSION 3.20)
project(supertux_probe C)

# Checks, on the GX2 backend, the SDL_gpu features a SuperTux video backend would use (see src/main.c).
# Shaders: ./build_shaders.sh regenerates src/probe_shaders.h (needs tools/wiiu-shaderc).
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)

add_executable(supertux_probe src/main.c)
target_include_directories(supertux_probe PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(supertux_probe PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(supertux_probe PRIVATE -Wall)
option(PROBE_CEMU "Set SDL_GPU_GX2_UBO_INVALIDATE=perpush for Cemu" OFF)
if(PROBE_CEMU)
  target_compile_definitions(supertux_probe PRIVATE PROBE_CEMU=1)
endif()
target_link_libraries(supertux_probe PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(supertux_probe)
wut_create_wuhb(supertux_probe NAME "SDL_gpu probe for SuperTux")
