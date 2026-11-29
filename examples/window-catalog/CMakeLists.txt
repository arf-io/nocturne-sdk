cmake_minimum_required(VERSION 3.20)
project(NocturneWindowCatalog LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS nocturne spatial)

add_executable(window_catalog main.c look_math.c transitions.c palette.c backdrop.c atlas.c ui.c content.c atelier.c application.c)
target_link_libraries(window_catalog PRIVATE Nocturne::spatial)
set_target_properties(window_catalog PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(window_catalog PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
