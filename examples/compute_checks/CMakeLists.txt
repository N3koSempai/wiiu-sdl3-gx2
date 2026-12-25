cmake_minimum_required(VERSION 3.20)
project(compute_checks C)

# Console checks of what a compute driver needs from the hardware. See README.md. Needs only wut (no SDL).
set(PROBE ${CMAKE_CURRENT_LIST_DIR}/../compute_probe/src)
add_executable(compute_checks src/main.c ${PROBE}/compute_gsh.c)
target_include_directories(compute_checks PRIVATE ${PROBE})
target_compile_options(compute_checks PRIVATE -Wall)
target_link_libraries(compute_checks PRIVATE wut)
wut_create_rpx(compute_checks)
wut_create_wuhb(compute_checks NAME "compute checks")
