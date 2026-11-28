cmake_minimum_required(VERSION 3.20)
project(NocturneStageSheet LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS spatial)

# Shared art from other examples: the old pattern material formula (asset
# lab) and the old environment skies (camera sky).
set(CAMERA_SKY ../camera-sky/sky.c ../camera-sky/source/old_math.c ../camera-sky/source/old_stars.c
    ../camera-sky/source/window_palette_source.c)
add_executable(stage_sheet main.c stage_scene.c ../asset-lab/source_pattern.c ${CAMERA_SKY})
target_include_directories(stage_sheet PRIVATE ../asset-lab ../camera-sky)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    # The carried-over sky formulas were authored without fused multiply-add.
    set_source_files_properties(${CAMERA_SKY} PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
target_link_libraries(stage_sheet PRIVATE Nocturne::spatial)
set_target_properties(stage_sheet PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(stage_sheet PRIVATE -Wall -Wextra -Wpedantic)
endif()
