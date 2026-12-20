cmake_minimum_required(VERSION 3.20)
project(gpu_suite C)

# SDL3 compilado SIN modificar (tools/build-sdl.sh) + driver GX2 propio (src/gpu_gx2), fuera del árbol de SDL.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)

add_executable(gpu_suite
  src/main.c src/suite.c src/scenes.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)

target_include_directories(gpu_suite PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(gpu_suite PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(gpu_suite PRIVATE -Wall -Wno-unused-function)
target_link_libraries(gpu_suite PRIVATE ${SDL_BLD}/libSDL3.a)

option(GPU_SUITE_CEMU "uniforms por push (para Cemu)" OFF)
if(GPU_SUITE_CEMU)
  target_compile_definitions(gpu_suite PRIVATE GPU_SUITE_CEMU)
endif()
wut_create_rpx(gpu_suite)
wut_create_wuhb(gpu_suite)

# Versión de revisión: solo lo que falló / lo que falta por verificar
add_executable(gpu_suite_review
  src/main.c src/suite.c src/scenes.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)
target_include_directories(gpu_suite_review PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(gpu_suite_review PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H SUITE_REVIEW)
target_compile_options(gpu_suite_review PRIVATE -Wall -Wno-unused-function)
target_link_libraries(gpu_suite_review PRIVATE ${SDL_BLD}/libSDL3.a)
wut_create_rpx(gpu_suite_review)
wut_create_wuhb(gpu_suite_review)

# Ronda "extra" de la Fase 2: solo las escenas nuevas (Blit, mipmaps, regiones parciales, array/3D/cubo)
add_executable(gpu_suite_ext
  src/main.c src/suite.c src/scenes.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)
target_include_directories(gpu_suite_ext PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(gpu_suite_ext PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H SUITE_EXT)
if(GPU_SUITE_CEMU)
  target_compile_definitions(gpu_suite_ext PRIVATE GPU_SUITE_CEMU)
endif()
target_compile_options(gpu_suite_ext PRIVATE -Wall -Wno-unused-function)
target_link_libraries(gpu_suite_ext PRIVATE ${SDL_BLD}/libSDL3.a)
wut_create_rpx(gpu_suite_ext)
wut_create_wuhb(gpu_suite_ext)

# Confirmación puntual: solo los blits 2D (B1-B6)
add_executable(gpu_suite_b6
  src/main.c src/suite.c src/scenes.c
  ${ROOT}/src/gpu_gx2/gx2_driver.c)
target_include_directories(gpu_suite_b6 PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision
  ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2 ${CMAKE_CURRENT_LIST_DIR})
target_compile_definitions(gpu_suite_b6 PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H SUITE_EXT SUITE_ONLY_BLIT)
target_compile_options(gpu_suite_b6 PRIVATE -Wall -Wno-unused-function)
target_link_libraries(gpu_suite_b6 PRIVATE ${SDL_BLD}/libSDL3.a)
wut_create_rpx(gpu_suite_b6)
wut_create_wuhb(gpu_suite_b6)
