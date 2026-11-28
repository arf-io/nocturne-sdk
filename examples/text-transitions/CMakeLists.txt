cmake_minimum_required(VERSION 3.20)
project(NocturneTextTransitions LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED)

# Source paint inks with the old source text wheel (camera-sky's port).
set(SOURCE_INK ../camera-sky/source/window_palette_source.c ../camera-sky/source/old_math.c)
add_executable(text_transitions main.c transitions.c ${SOURCE_INK})
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    set_source_files_properties(${SOURCE_INK} PROPERTIES COMPILE_OPTIONS -ffp-contract=off)
endif()
target_link_libraries(text_transitions PRIVATE Nocturne::nocturne)
set_target_properties(text_transitions PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(text_transitions PRIVATE -Wall -Wextra -Wpedantic)
endif()
