cmake_minimum_required(VERSION 3.20)
project(sdl3_module_app C)

# Esta app se enlaza con la LIBRERÍA DE IMPORTACIÓN del módulo (tools/gen-sdl3-import.sh), no con SDL: sdl3.wms trae el runtime.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
add_executable(sdl3_module_app src/main.c)
target_include_directories(sdl3_module_app PRIVATE ${ROOT}/external/SDL/include ${ROOT}/workspace/sdl_build/include-config-release ${ROOT}/workspace/sdl_build/include-revision)
target_link_libraries(sdl3_module_app PRIVATE ${ROOT}/workspace/sdl3_import/libSDL3_module.a)
target_compile_options(sdl3_module_app PRIVATE -Wall)
wut_create_rpx(sdl3_module_app)
wut_create_wuhb(sdl3_module_app)
