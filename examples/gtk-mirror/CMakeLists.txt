cmake_minimum_required(VERSION 3.20)
project(NocturneGtkMirror LANGUAGES C)

# One tree in a terminal and a GTK window at once: Nocturne::gtk_host beside
# Nocturne::posix_host. Build against an installed SDK that has the GTK host:
#   cmake -S examples/gtk-mirror -B build-gtk-mirror -DCMAKE_PREFIX_PATH=/path/to/install
find_package(Nocturne 2.1 CONFIG REQUIRED COMPONENTS nocturne posix_host gtk_host)
add_executable(gtk-mirror main.c)
target_link_libraries(gtk-mirror PRIVATE Nocturne::gtk_host Nocturne::posix_host)
set_target_properties(gtk-mirror PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(gtk-mirror PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
