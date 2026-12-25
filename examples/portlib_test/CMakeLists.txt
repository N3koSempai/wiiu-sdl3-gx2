cmake_minimum_required(VERSION 3.20)
project(portlib_test C)

# A standard SDL3 project. SDL3 is found like any other CMake package (the wiiu-sdl3-gx2 portlib; for the tests,
# -DCMAKE_PREFIX_PATH points at the staging directory made by tools/build-portlib.sh).
find_package(SDL3 REQUIRED CONFIG)
add_executable(portlib_test src/main.c)

option(USE_SDL3_MODULE "Link against the SDL3 module (sdl3.wms) instead of the static library" OFF)
if(USE_SDL3_MODULE)
  # Module build: the SDL3 headers come from the same package, but SDL itself is NOT linked into the app. The import library
  # (libSDL3_module.a) only holds small stubs that call the module at run time.
  set(SDL3_MODULE_LIB "" CACHE FILEPATH "Path to libSDL3_module.a (see tools/gen-sdl3-import.sh)")
  if(NOT SDL3_MODULE_LIB)
    message(FATAL_ERROR "Set -DSDL3_MODULE_LIB=<path to libSDL3_module.a>")
  endif()
  target_link_libraries(portlib_test PRIVATE SDL3::Headers ${SDL3_MODULE_LIB} m)
else()
  target_link_libraries(portlib_test PRIVATE SDL3::SDL3)
endif()

wut_create_rpx(portlib_test)
if(USE_SDL3_MODULE)
  wut_create_wuhb(portlib_test NAME "SDL3 portlib test (module)")
else()
  wut_create_wuhb(portlib_test NAME "SDL3 portlib test (static)")
endif()
