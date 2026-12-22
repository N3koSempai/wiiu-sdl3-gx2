cmake_minimum_required(VERSION 3.20)
project(net_probe C)

# Static SDL3 (tools/build-sdl.sh, wut-port with the GX2 backend). Used to check the remote workflow: the app is sent with wiiload
# and its log comes back over UDP (tools/dev-run.sh).
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)

add_executable(net_probe src/main.c)
target_include_directories(net_probe PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(net_probe PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(net_probe PRIVATE -Wall)
target_link_libraries(net_probe PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(net_probe)
wut_create_wuhb(net_probe NAME "SDL3 net probe")
