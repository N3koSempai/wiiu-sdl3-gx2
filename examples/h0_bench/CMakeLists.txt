cmake_minimum_required(VERSION 3.20)
project(h0_bench C)

add_executable(h0_bench src/main.c)
target_include_directories(h0_bench PRIVATE ../common)

wut_create_rpx(h0_bench)
wut_create_wuhb(h0_bench)
