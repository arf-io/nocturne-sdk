cmake_minimum_required(VERSION 3.20)
project(NocturneMixedMaterials LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS nocturne spatial)

# The environment is camera-sky's sky art (the wave and starfield formulas).
set(SKY ${CMAKE_CURRENT_SOURCE_DIR}/../camera-sky)
add_executable(mixed_materials main.c ${SKY}/sky.c ${SKY}/source/look_math.c ${SKY}/source/default_stars.c
               ${SKY}/source/window_palette_source.c)
target_link_libraries(mixed_materials PRIVATE Nocturne::spatial)
set_target_properties(mixed_materials PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    # The carried-over formulas were authored without fused multiply-add.
    target_compile_options(mixed_materials PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
