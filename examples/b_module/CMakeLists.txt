cmake_minimum_required(VERSION 3.20)
project(b_module C)

# b_module: carga los módulos probeN. b_module_missing: solo pide un módulo inexistente (por si bloquea la consola).
add_executable(b_module app/src/main.c)
wut_create_rpx(b_module)
wut_create_wuhb(b_module)

add_executable(b_module_missing app/src/main.c)
target_compile_definitions(b_module_missing PRIVATE B_ONLY_MISSING=1)
wut_create_rpx(b_module_missing)
wut_create_wuhb(b_module_missing)
