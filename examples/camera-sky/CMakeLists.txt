cmake_minimum_required(VERSION 3.20)
project(NocturneCameraSky LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS spatial)

add_executable(camera_sky main.c poses.c sky.c source/look_math.c source/default_stars.c source/window_palette_source.c)
target_link_libraries(camera_sky PRIVATE Nocturne::spatial)
set_target_properties(camera_sky PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    # The carried-over formulas were authored without fused multiply-add.
    target_compile_options(camera_sky PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
