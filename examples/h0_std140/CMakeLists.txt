cmake_minimum_required(VERSION 3.20)
project(h0_std140 C)

add_executable(h0_std140 src/main.c)
target_include_directories(h0_std140 PRIVATE ../common)

wut_create_rpx(h0_std140)
wut_create_wuhb(h0_std140)
