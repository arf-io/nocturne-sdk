cmake_minimum_required(VERSION 3.20)
project(NocturneApps LANGUAGES C)

# The Studio and the Gallery: two applications built on the installed SDK.
#   cmake -S apps -B build-apps -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
#
# The same sources build for a web page: configure with a wasm32-wasi
# toolchain and a wasm32-wasi install of the SDK, and each application
# becomes NAME.wasm with the page as its host (kit/nk_web.c, site/).
#   cmake -S apps -B build-site/apps -DCMAKE_TOOLCHAIN_FILE=tools/wasi/toolchain.cmake \
#         -DCMAKE_PREFIX_PATH=build-gallery/install-wasi -DCMAKE_BUILD_TYPE=Release
find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS graph spatial simulation)
set(NK_WEB_PAGE OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "WASI")
    set(NK_WEB_PAGE ON)
elseif(NOT TARGET Nocturne::posix_host)
    message(FATAL_ERROR "The Nocturne apps need the installed POSIX host")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

function(nocturne_app_target name)
    # POSIX 2008 with the XSI functions (realpath): glibc does not declare
    # them under _POSIX_C_SOURCE alone, and clang refuses the implicit call.
    target_compile_definitions(${name} PRIVATE _XOPEN_SOURCE=700 _DARWIN_C_SOURCE)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        # The applications cut display text to its field with snprintf on
        # purpose; GCC reports every such call.
        target_compile_options(${name} PRIVATE -Wno-format-truncation)
    endif()
endfunction()

# An application: a terminal program, or a module for a page.
function(nocturne_app_program name)
    nocturne_app_target(${name})
    if(NK_WEB_PAGE)
        set_target_properties(${name} PROPERTIES SUFFIX .wasm)
        target_link_options(${name} PRIVATE -Wl,-z,stack-size=2097152 -Wl,--initial-memory=67108864 -Wl,--strip-debug)
    endif()
endfunction()

if(NK_WEB_PAGE)
    add_library(nocturne_kit STATIC kit/nk_color.c kit/nk_ink.c kit/nk_web.c kit/nk_sky.c kit/nk_shell.c)
    target_link_libraries(nocturne_kit PUBLIC Nocturne::nocturne Nocturne::spatial m)
else()
    add_library(nocturne_kit STATIC kit/nk_color.c kit/nk_ink.c kit/nk_app.c kit/nk_sky.c kit/nk_shell.c)
    target_link_libraries(nocturne_kit PUBLIC Nocturne::posix_host Nocturne::spatial m)
endif()
target_include_directories(nocturne_kit PUBLIC kit)
if(TARGET Nocturne::web_host)
    target_link_libraries(nocturne_kit PUBLIC Nocturne::web_host)
    target_compile_definitions(nocturne_kit PUBLIC NK_WEB_HOST)
endif()
if(NOT NK_WEB_PAGE)
    include(CheckSymbolExists)
    set(CMAKE_REQUIRED_LIBRARIES Nocturne::posix_host)
    check_symbol_exists(nt_posix_host_tune "nocturne/posix_host.h" NK_HAVE_POSIX_TUNE)
    unset(CMAKE_REQUIRED_LIBRARIES)
    if(NK_HAVE_POSIX_TUNE)
        target_compile_definitions(nocturne_kit PUBLIC NK_POSIX_TUNE)
    endif()
endif()
nocturne_app_target(nocturne_kit)

# Text a program carries with it: a document or a source file as a C string.
function(nocturne_embed target symbol file)
    get_filename_component(path "${file}" ABSOLUTE)
    file(READ "${path}" hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "(char)0x\\1," bytes "${hex}")
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/embed/${symbol}.c")
    file(WRITE "${generated}" "const char ${symbol}[] = {${bytes}0};\n")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
    target_sources(${target} PRIVATE "${generated}")
endfunction()

# Scripted sessions against the terminal build: ctest --test-dir build-apps
if(NOT NK_WEB_PAGE)
    enable_testing()
    find_package(Python3 COMPONENTS Interpreter)
endif()

add_subdirectory(gallery)
add_subdirectory(studio)
add_subdirectory(front)

# --serve and --web-only with the real applications (loopback TCP only).
if(NOT NK_WEB_PAGE AND Python3_Interpreter_FOUND AND TARGET Nocturne::web_host)
    # The kit again with test seams (a shorter address renewal interval), for
    # a test program only; the applications link the kit without them.
    add_library(nocturne_kit_test STATIC EXCLUDE_FROM_ALL
                kit/nk_color.c kit/nk_ink.c kit/nk_app.c kit/nk_sky.c kit/nk_shell.c)
    target_link_libraries(nocturne_kit_test PUBLIC Nocturne::posix_host Nocturne::spatial Nocturne::web_host m)
    target_include_directories(nocturne_kit_test PUBLIC kit)
    target_compile_definitions(nocturne_kit_test PUBLIC NK_WEB_HOST NK_TEST_SEAMS)
    if(NK_HAVE_POSIX_TUNE)
        target_compile_definitions(nocturne_kit_test PUBLIC NK_POSIX_TUNE)
    endif()
    nocturne_app_target(nocturne_kit_test)
    add_executable(nk_serve_test kit/test/serve_app.c)
    target_link_libraries(nk_serve_test PRIVATE nocturne_kit_test)
    nocturne_app_target(nk_serve_test)
    add_test(NAME kit_serve
             COMMAND Python3::Interpreter -I ${CMAKE_CURRENT_SOURCE_DIR}/kit/test/serve.py
                     $<TARGET_FILE:nocturne-gallery> $<TARGET_FILE:nocturne-studio> $<TARGET_FILE:nk_serve_test>)
    set_tests_properties(kit_serve PROPERTIES TIMEOUT 300)
endif()
