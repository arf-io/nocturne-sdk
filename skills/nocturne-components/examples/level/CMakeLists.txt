cmake_minimum_required(VERSION 3.20)
project(NocturneLevelExample LANGUAGES C)

# Builds against an installed SDK: -DCMAKE_PREFIX_PATH=/path/to/install
find_package(Nocturne 2.1 CONFIG REQUIRED)

# level_demo mounts the component through the C API; level_scene registers
# it as the scene op "level" and runs a scene document.
add_executable(level_demo level.c demo.c)
add_executable(level_scene level.c scene.c)
foreach(target level_demo level_scene)
    target_link_libraries(${target} PRIVATE Nocturne::nocturne)
    set_target_properties(${target} PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()
