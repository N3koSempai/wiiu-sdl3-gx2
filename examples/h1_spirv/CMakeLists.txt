cmake_minimum_required(VERSION 3.20)
project(h1_spirv C)

add_executable(h1_spirv src/main.c)

wut_create_rpx(h1_spirv)
wut_create_wuhb(h1_spirv)
