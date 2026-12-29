cmake_minimum_required(VERSION 3.20)
project(home_check C)

# GPU work issued without the foreground. The application runs ProcUI itself, so it keeps running while the HOME menu is open.
set(ROOT ${CMAKE_CURRENT_LIST_DIR}/../..)
set(SDL_SRC ${ROOT}/external/SDL CACHE PATH "SDL source tree")
set(SDL_BLD ${ROOT}/workspace/sdl_build CACHE PATH "SDL build tree")

add_executable(home_check src/main.c)
target_include_directories(home_check PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${CMAKE_CURRENT_LIST_DIR}/../msaa_check/src)
target_compile_definitions(home_check PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(home_check PRIVATE -Wall)
target_link_libraries(home_check PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(home_check)
wut_create_wuhb(home_check NAME "HOME check")

# The same program with a heartbeat on core 2, to see when the application runs while the HOME menu is open.
add_executable(home_probe src/main.c)
target_include_directories(home_probe PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${CMAKE_CURRENT_LIST_DIR}/../msaa_check/src)
target_compile_definitions(home_probe PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H HOME_PROBE)
target_compile_options(home_probe PRIVATE -Wall)
target_link_libraries(home_probe PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(home_probe)
wut_create_wuhb(home_probe NAME "HOME probe")

# A queued download that cannot run because there is no memory left.
add_executable(home_fail src/main.c)
target_include_directories(home_fail PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include ${CMAKE_CURRENT_LIST_DIR}/../msaa_check/src)
target_compile_definitions(home_fail PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H HOME_PROBE HOME_FAIL)
target_compile_options(home_fail PRIVATE -Wall)
target_link_libraries(home_fail PRIVATE ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(home_fail)
wut_create_wuhb(home_fail NAME "HOME download failure")

# GPU calls from one thread per core that do not stop while the HOME menu is opened and closed.
add_executable(home_stress src/stress.c)
target_include_directories(home_stress PRIVATE
  ${SDL_BLD}/include-config-release/build_config ${SDL_BLD}/include-revision ${SDL_SRC}/include)
target_compile_definitions(home_stress PRIVATE SDL_STATIC_LIB USING_GENERATED_CONFIG_H)
target_compile_options(home_stress PRIVATE -Wall)
set(DRIVER_OBJECT "" CACHE FILEPATH "An instrumented gx2_driver.o to link instead of the one in the SDL library")
target_link_libraries(home_stress PRIVATE ${DRIVER_OBJECT} ${SDL_BLD}/libSDL3.a wut)
wut_create_rpx(home_stress)
wut_create_wuhb(home_stress NAME "HOME stress")
