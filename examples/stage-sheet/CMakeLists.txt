cmake_minimum_required(VERSION 3.20)
project(NocturneStageSheet LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS spatial)

# Shared from camera sky: the environment skies as it composes them from <nocturne/sky.h>.
add_executable(stage_sheet main.c stage_scene.c ../camera-sky/sky.c)
target_include_directories(stage_sheet PRIVATE ../camera-sky)
target_link_libraries(stage_sheet PRIVATE Nocturne::spatial)
set_target_properties(stage_sheet PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(stage_sheet PRIVATE -Wall -Wextra -Wpedantic)
endif()
