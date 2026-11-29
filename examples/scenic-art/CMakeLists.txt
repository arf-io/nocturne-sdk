cmake_minimum_required(VERSION 3.20)
project(NocturneScenicArt LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED)

# The starfield's art is shared with camera-sky.
add_executable(scenic_art main.c sdk_raster.c source/scenic_art.c source/scenic_source_raster.c
               ../camera-sky/source/default_stars.c ../camera-sky/source/look_math.c)
target_link_libraries(scenic_art PRIVATE Nocturne::spatial)
target_compile_definitions(scenic_art PRIVATE _POSIX_C_SOURCE=200809L)
set_target_properties(scenic_art PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(scenic_art PRIVATE -Wall -Wextra -Wpedantic)
    # The shared star art was authored without fused multiply-add.
    set_source_files_properties(../camera-sky/source/default_stars.c ../camera-sky/source/look_math.c
                                PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
