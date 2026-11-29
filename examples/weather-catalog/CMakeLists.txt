cmake_minimum_required(VERSION 3.20)
project(NocturneWeatherCatalog LANGUAGES C)

find_package(Nocturne 2.0 CONFIG REQUIRED COMPONENTS nocturne spatial)

add_executable(weather_catalog main.c scene.c kinetic.c atelier.c observatory.c studio.c world.c thermal.c fields.c volume.c environment.c chrome.c electrical.c atlas.c source/look_math.c)
target_link_libraries(weather_catalog PRIVATE Nocturne::spatial)
set_target_properties(weather_catalog PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(weather_catalog PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
