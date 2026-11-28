cmake_minimum_required(VERSION 3.20)
project(NocturneAssetLab LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED)

add_executable(asset_lab main.c fonts.c source_pattern.c)
target_link_libraries(asset_lab PRIVATE Nocturne::nocturne)
set_target_properties(asset_lab PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    # The original formulas this example carries are integer and table math;
    # contraction off keeps any floating step rounding the same everywhere.
    target_compile_options(asset_lab PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off -fno-fast-math)
endif()
