cmake_minimum_required(VERSION 3.20)
project(NocturneRustSDK LANGUAGES C)

find_package(Nocturne 2.1 CONFIG REQUIRED COMPONENTS nocturne ${NOCTURNE_RUST_COMPONENTS}
             PATHS "${NOCTURNE_SDK_PREFIX}" NO_DEFAULT_PATH)

get_target_property(include_dirs Nocturne::nocturne INTERFACE_INCLUDE_DIRECTORIES)
string(REPLACE ";" "\n" include_dirs "${include_dirs}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/include-dirs"
     CONTENT "${include_dirs}\n")

# Dependents precede their dependencies in the static link order.
set(archives "")
foreach(component IN ITEMS posix_host graph simulation spatial nocturne)
    if(component STREQUAL "nocturne" OR component IN_LIST NOCTURNE_RUST_COMPONENTS)
        string(APPEND archives "${component}\t$<TARGET_FILE:Nocturne::${component}>\n")
    endif()
endforeach()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/archives" CONTENT "${archives}")

# What the archives were built with that a link must repeat: the sanitizer
# runtime of an instrumented SDK, for one. The package sets
# Nocturne_C_COMPILER_ID; this file is the crate's own copy of it (empty when
# the install predates the variable), read by build.rs.
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/compiler-id" CONTENT "${Nocturne_C_COMPILER_ID}\n")
get_target_property(link_options Nocturne::nocturne INTERFACE_LINK_OPTIONS)
if(NOT link_options)
    set(link_options "")
endif()
string(REPLACE ";" "\n" link_options "${link_options}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/link-options" CONTENT "${link_options}\n")
