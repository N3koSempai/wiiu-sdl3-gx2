cmake_minimum_required(VERSION 3.20)
project(compute_rw_probe C)

# Can a kernel read what it writes? See README.md. Needs only wut; the loader is the one of compute_probe.
add_executable(compute_rw_probe src/main.c ../compute_probe/src/compute_gsh.c)
target_include_directories(compute_rw_probe PRIVATE ../compute_probe/src)
target_compile_options(compute_rw_probe PRIVATE -Wall)
target_link_libraries(compute_rw_probe PRIVATE wut)
wut_create_rpx(compute_rw_probe)
wut_create_wuhb(compute_rw_probe NAME "compute read back probe")
