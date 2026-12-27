cmake_minimum_required(VERSION 3.20)
project(msaa_check C)

# Visual MSAA check, including HOME and back: a rotating triangle drawn into a multisample target and resolved into the swapchain.
# Needs an SDL with MSAA support built by tools/build-sdl.sh.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build tree")

add_executable(msaa_check src/main.c)
target_include_directories(msaa_check PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(msaa_check PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(msaa_check PRIVATE -Wall)
target_link_libraries(msaa_check PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(msaa_check)
wut_create_wuhb(msaa_check NAME "MSAA check")

# The same program checking HOME in the middle of a render pass.
add_executable(msaa_home_in_pass src/main.c)
target_include_directories(msaa_home_in_pass PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(msaa_home_in_pass PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H HOME_IN_PASS)
target_compile_options(msaa_home_in_pass PRIVATE -Wall)
target_link_libraries(msaa_home_in_pass PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(msaa_home_in_pass)
wut_create_wuhb(msaa_home_in_pass NAME "MSAA HOME in pass")
