cmake_minimum_required(VERSION 3.20)
project(compute_fence C)

# Can the GPU wait for a compute dispatch with an end-of-pipe fence? See README.md. Needs only wut (no SDL).
set(PROBE ${CMAKE_CURRENT_LIST_DIR}/../compute_probe/src)
add_executable(compute_fence src/main.c ${PROBE}/compute_gsh.c)
target_include_directories(compute_fence PRIVATE ${PROBE})
target_compile_options(compute_fence PRIVATE -Wall)
target_link_libraries(compute_fence PRIVATE wut)
wut_create_rpx(compute_fence)
wut_create_wuhb(compute_fence NAME "compute fence")
