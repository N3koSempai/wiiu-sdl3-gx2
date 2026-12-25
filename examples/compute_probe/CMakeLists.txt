cmake_minimum_required(VERSION 3.20)
project(compute_probe C)

# Does a compute shader run on the console? See README.md. Needs only wut (no SDL).
add_executable(compute_probe src/main.c src/compute_gsh.c)
target_compile_options(compute_probe PRIVATE -Wall)
target_link_libraries(compute_probe PRIVATE wut)
wut_create_rpx(compute_probe)
wut_create_wuhb(compute_probe NAME "compute probe")
