cmake_minimum_required(VERSION 3.20)
project(NocturneWidgetSheet LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED)

# Pattern materials use asset-lab's carried-over integer pattern formula.
add_executable(widget_sheet main.c ${CMAKE_CURRENT_SOURCE_DIR}/../asset-lab/source_pattern.c)
target_link_libraries(widget_sheet PRIVATE Nocturne::nocturne)
set_target_properties(widget_sheet PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(widget_sheet PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
