cmake_minimum_required(VERSION 3.20)
project(h0_texture C)

add_executable(h0_texture src/main.c)
target_include_directories(h0_texture PRIVATE ../common)

wut_create_rpx(h0_texture)
wut_create_wuhb(h0_texture)
