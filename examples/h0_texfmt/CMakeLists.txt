cmake_minimum_required(VERSION 3.20)
project(h0_texfmt C)

add_executable(h0_texfmt src/main.c)
target_include_directories(h0_texfmt PRIVATE ../common)

wut_create_rpx(h0_texfmt)
wut_create_wuhb(h0_texfmt)
