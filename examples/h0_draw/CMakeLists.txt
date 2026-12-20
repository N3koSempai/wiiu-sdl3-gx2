cmake_minimum_required(VERSION 3.20)
project(h0_draw C)

add_executable(h0_draw src/main.c)
target_include_directories(h0_draw PRIVATE ../common)

wut_create_rpx(h0_draw)
wut_create_wuhb(h0_draw)
