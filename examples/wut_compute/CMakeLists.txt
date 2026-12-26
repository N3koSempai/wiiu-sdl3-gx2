cmake_minimum_required(VERSION 3.20)
project(wut_compute C)

# Compute with the declarations and the libgfd loader of wut itself. Needs a wut that has them. See README.md.
add_executable(wut_compute src/main.c)
target_compile_options(wut_compute PRIVATE -Wall -Werror)
target_link_libraries(wut_compute PRIVATE wut)
wut_create_rpx(wut_compute)
wut_create_wuhb(wut_compute NAME "wut compute")
