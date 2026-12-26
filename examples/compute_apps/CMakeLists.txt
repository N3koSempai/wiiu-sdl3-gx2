cmake_minimum_required(VERSION 3.20)
project(compute_apps C)

# Three apps that exercise compute in the SDL_gpu driver. They need an SDL whose GX2 backend has compute: point SDL_SRC and
# SDL_BLD at that tree and its build.  Shaders: build_shaders.sh. Configure with -DCEMU=ON to run them on Cemu.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build directory")
option(CEMU "Build for Cemu" OFF)

option(BENCH_OLD "Build the benchmark for a driver that has the compute sync hint" OFF)

foreach(app stress spritebatch image bench)
  add_executable(compute_${app} src/${app}.c)
  target_include_directories(compute_${app} PRIVATE ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
  target_compile_definitions(compute_${app} PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
  if(CEMU)
    target_compile_definitions(compute_${app} PRIVATE CEMU=1)
  endif()
  target_compile_options(compute_${app} PRIVATE -Wall)
  target_link_libraries(compute_${app} PRIVATE ${SDL_BLD}/libSDL3.a wut)
  wut_create_rpx(compute_${app})
  set(title "Compute ${app}")
  if(app STREQUAL bench AND BENCH_OLD)
    target_compile_definitions(compute_bench PRIVATE BENCH_OLD=1)
    set(title "Compute bench old")
  endif()
  wut_create_wuhb(compute_${app} NAME "${title}")
endforeach()
