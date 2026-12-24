cmake_minimum_required(VERSION 3.20)
project(sdl12_cube C)

# cmake -B build -DCMAKE_PREFIX_PATH=/path/to/MooGL-SDK
find_package(MooGL REQUIRED)
find_package(SDL 1.2 REQUIRED)

add_executable(sdl12_cube main.c)
target_link_libraries(sdl12_cube PRIVATE SDL::SDL MooGL::GL)

set_target_properties(sdl12_cube PROPERTIES BUILD_RPATH "@executable_path;${MooGL_LIBRARY_DIR}")
