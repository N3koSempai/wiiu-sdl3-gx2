cmake_minimum_required(VERSION 3.20)
project(wut_compute_check C)

# Every compute function wut declares, run and checked on the console. Needs a wut that has them. See README.md.
set(BUILD_INFO "" CACHE STRING "Line written in the log: which wut the build used")
add_executable(wut_compute_check src/main.c)
target_compile_options(wut_compute_check PRIVATE -Wall -Werror)
if(BUILD_INFO)
  target_compile_definitions(wut_compute_check PRIVATE "BUILD_INFO=\"${BUILD_INFO}\"")
endif()
target_link_libraries(wut_compute_check PRIVATE wut)
wut_create_rpx(wut_compute_check)
wut_create_wuhb(wut_compute_check NAME "wut compute check")
