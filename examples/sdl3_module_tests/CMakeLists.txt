cmake_minimum_required(VERSION 3.20)
project(sdl3_module_tests C)
# T1-T4 (m1-m4): apps sin SDL propio, enlazan la librería de importación del módulo (tools/gen-sdl3-import.sh).
# S3/S4: las mismas pruebas T3/T4 con SDL ESTÁTICO, como control.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
foreach(t 1 2 3 4)
  set(n m${t})
  add_executable(${n} src/main.c)
  target_compile_definitions(${n} PRIVATE TEST_ID=${t} TEST_NAME="T${t}")
  target_include_directories(${n} PRIVATE ${ROOT}/external/SDL/include ${ROOT}/workspace/sdl_build/include-config-release ${ROOT}/workspace/sdl_build/include-revision)
  target_link_libraries(${n} PRIVATE ${ROOT}/workspace/sdl3_import/libSDL3_module.a wut)
  wut_create_rpx(${n})
  wut_create_wuhb(${n} NAME "SDL3 modulo T${t}")
endforeach()

set(SDL_SRC ${ROOT}/external/SDL)
set(SDL_BLD ${ROOT}/workspace/sdl_build)
foreach(t 3 4)
  set(n s${t})
  add_executable(${n} src/main.c ${ROOT}/src/gpu_gx2/gx2_driver.c)
  target_compile_definitions(${n} PRIVATE TEST_ID=${t} TEST_NAME="S${t}" SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
  target_include_directories(${n} PRIVATE ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2)
  target_compile_options(${n} PRIVATE -Wno-unused-function)
  target_link_libraries(${n} PRIVATE ${SDL_BLD}/libSDL3.a wut)
  wut_create_rpx(${n})
  wut_create_wuhb(${n} NAME "SDL3 estatico S${t}")
endforeach()


# M5/S5: lo que un juego necesita además de los gráficos (hilos, archivos, audio, mandos, táctil...). m5 usa el módulo; s5 es el
# mismo código con SDL estático, para distinguir un fallo del módulo de una limitación del port de SDL para Wii U.
add_executable(m5 src/m5_subsystems.c)
target_compile_definitions(m5 PRIVATE TEST_NAME="M5")
target_include_directories(m5 PRIVATE ${ROOT}/external/SDL/include ${ROOT}/workspace/sdl_build/include-config-release ${ROOT}/workspace/sdl_build/include-revision)
target_link_libraries(m5 PRIVATE ${ROOT}/workspace/sdl3_import/libSDL3_module.a m wut)
wut_create_rpx(m5)
wut_create_wuhb(m5 NAME "SDL3 modulo M5 subsistemas")

add_executable(s5 src/m5_subsystems.c ${ROOT}/src/gpu_gx2/gx2_driver.c)
target_compile_definitions(s5 PRIVATE TEST_NAME="S5" SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_include_directories(s5 PRIVATE ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${SDL_SRC}/src ${ROOT}/src/gpu_gx2)
target_compile_options(s5 PRIVATE -Wno-unused-function)
target_link_libraries(s5 PRIVATE ${SDL_BLD}/libSDL3.a m wut)
wut_create_rpx(s5)
wut_create_wuhb(s5 NAME "SDL3 estatico S5 subsistemas")

# m5n: como m5 pero sin audio, para comprobar el resto de subsistemas a través del módulo aunque el audio bloquee.
add_executable(m5n src/m5_subsystems.c)
target_compile_definitions(m5n PRIVATE TEST_NAME="M5N" M5_NO_AUDIO)
target_include_directories(m5n PRIVATE ${ROOT}/external/SDL/include ${ROOT}/workspace/sdl_build/include-config-release ${ROOT}/workspace/sdl_build/include-revision)
target_link_libraries(m5n PRIVATE ${ROOT}/workspace/sdl3_import/libSDL3_module.a m wut)
wut_create_rpx(m5n)
wut_create_wuhb(m5n NAME "SDL3 modulo M5N sin audio")

