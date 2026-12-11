cmake_minimum_required(VERSION 3.20)
project(NocturneWebMirror LANGUAGES C)

# One tree in a terminal and a browser at once: Nocturne::web_host beside
# Nocturne::posix_host. Build against an installed SDK:
#   cmake -S examples/web-mirror -B build-web-mirror -DCMAKE_PREFIX_PATH=/path/to/install
find_package(Nocturne 2.1 CONFIG REQUIRED COMPONENTS nocturne posix_host web_host)
add_executable(web-mirror main.c)
target_link_libraries(web-mirror PRIVATE Nocturne::web_host Nocturne::posix_host)
set_target_properties(web-mirror PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(web-mirror PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
