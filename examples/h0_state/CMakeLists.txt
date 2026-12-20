cmake_minimum_required(VERSION 3.20)
project(h0_state C)

add_executable(h0_state src/main.c)
target_include_directories(h0_state PRIVATE ../common)

wut_create_rpx(h0_state)
wut_create_wuhb(h0_state)
