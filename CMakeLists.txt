cmake_minimum_required(VERSION 3.20)
project(Nocturne VERSION 2.2.0 LANGUAGES C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)
option(NOCTURNE_BUILD_EXAMPLES "Build the SDK consumer example" ON)
option(NOCTURNE_BUILD_GRAPH "Build the graph layout and view extension" ON)
option(NOCTURNE_BUILD_SPATIAL "Build the spatial geometry extension" ON)
include(CMakeDependentOption)
cmake_dependent_option(NOCTURNE_BUILD_SIMULATION "Build the surface simulation extension"
                       ON "NOCTURNE_BUILD_SPATIAL" OFF)
option(NOCTURNE_SANITIZE "Enable address and undefined behavior sanitizers" OFF)
set(NOCTURNE_POSIX_AVAILABLE OFF)
if(UNIX AND NOT CMAKE_SYSTEM_NAME MATCHES "^(Emscripten|WASI)$")
    set(NOCTURNE_POSIX_AVAILABLE ON)
endif()
option(NOCTURNE_BUILD_POSIX_HOST "Build the POSIX terminal adapter" ${NOCTURNE_POSIX_AVAILABLE})
option(NOCTURNE_BUILD_WINDOWS_HOST "Build the Windows console adapter" ${WIN32})
# The web host's page is generated at build time by a Python script.
find_package(Python3 QUIET COMPONENTS Interpreter)
set(NOCTURNE_WEB_HOST_DEFAULT OFF)
if(NOCTURNE_POSIX_AVAILABLE AND Python3_Interpreter_FOUND)
    set(NOCTURNE_WEB_HOST_DEFAULT ON)
endif()
option(NOCTURNE_BUILD_WEB_HOST "Build the loopback browser host" ${NOCTURNE_WEB_HOST_DEFAULT})
# The GTK 4 window host: on by default when GTK 4 is found, an error when
# asked for and not found. Only this component links GTK.
find_package(PkgConfig QUIET)
set(NOCTURNE_GTK_HOST_DEFAULT OFF)
if(NOCTURNE_POSIX_AVAILABLE AND PKG_CONFIG_FOUND)
    pkg_check_modules(NocturneGtk4 QUIET IMPORTED_TARGET GLOBAL gtk4)
    if(NocturneGtk4_FOUND)
        set(NOCTURNE_GTK_HOST_DEFAULT ON)
    endif()
endif()
option(NOCTURNE_BUILD_GTK_HOST "Build the GTK 4 window host" ${NOCTURNE_GTK_HOST_DEFAULT})

add_library(nocturne STATIC
    src/abi.c
    src/animation.c
    src/spring.c
    src/spring_range.c
    src/track.c
    src/timeline.c
    src/motion.c
    src/utf8.c
    src/grapheme.c
    src/text.c
    src/glyph_width.c
    src/linebreak.c
    src/bidi.c
    src/script_runs.c
    src/text_layout.c
    src/editor.c
    src/editor_input.c
    src/frame.c
    src/color.c
    src/color_effect.c
    src/twinkle.c
    src/paint_sample.c
    src/panel_transform.c
    src/panel_mesh.c
    src/shade.c
    src/surface.c
    src/blend.c
    src/glyph_share.c
    src/mix.c
    src/sampling.c
    src/canvas.c
    src/content.c
    src/text_paint.c
    src/text_effect.c
    src/text_transition.c
    src/window_transition.c
    src/window_background.c
    src/present.c
    src/present_diff.c
    src/component.c
    src/property.c
    src/schedule.c
    src/state.c
    src/plot_geometry.c
    src/plot.c
    src/digits.c
    src/binding.c
    src/style.c
    src/component_layout.c
    src/render_cpu.c
    src/component_input.c
    src/component_intent.c
    src/event.c
    src/event_rules.c
    src/input.c
    src/input_sequences.c
    src/box_layout.c
    src/viewport.c
    src/window.c
    src/modal.c
    src/window_chrome.c
    src/notification.c
    src/panel_content.c
    src/particle.c
    src/deposit.c
    src/particle_effect.c
    src/particle_view.c
    src/particle_layer.c
    src/particle_step.c
    src/cell_layer.c
    src/numeric.c
    src/visual_branch.c
    src/field.c
    src/widgets.c
    src/skin.c
    src/controls.c
    src/choices.c
    src/indicators.c
    src/editor_view.c
    src/paint_mix.c
    src/prompt.c
    src/prompt_material.c
    src/prompt_surface.c
    src/pattern_material.c
    src/color_reduction.c
    src/stage_look.c
    src/widget_look.c
    src/status_area.c
    src/modal_edit.c
    src/json.c
    src/json_number.c
    src/expression.c
    src/scene.c
    src/scene_help_text.c
    src/scene_pack.c
    src/scene_import.c
    src/scene_feed.c
    src/scene_formulas.c
    src/scene_values.c
    src/scene_stock.c
    src/scene_views.c
    src/scene_assets.c
    src/paint_view.c)
add_library(Nocturne::nocturne ALIAS nocturne)
target_compile_features(nocturne PUBLIC c_std_99)
set_target_properties(nocturne PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                      POSITION_INDEPENDENT_CODE ON)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    # Deterministic numerics and the weather painters: no fused multiply-add.
    set_property(SOURCE src/numeric.c src/cell_layer.c src/particle_layer.c src/particle_step.c src/deposit.c
                 APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)
endif()
if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    set_property(SOURCE src/field.c src/panel_transform.c src/numeric.c src/cell_layer.c src/particle_layer.c src/particle_step.c src/panel_mesh.c src/window_transition.c src/window_background.c src/particle.c src/particle_effect.c src/particle_view.c src/plot_geometry.c src/spring.c src/spring_range.c src/surface.c
                 APPEND PROPERTY COMPILE_OPTIONS -frounding-math)
endif()
target_include_directories(nocturne PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
if(NOT WIN32)
    target_link_libraries(nocturne PUBLIC m)
endif()
if(NOT MSVC)
    target_compile_options(nocturne PRIVATE -Wall -Wextra -Wpedantic -Werror)
endif()
if(NOCTURNE_SANITIZE AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(nocturne PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(nocturne PUBLIC -fsanitize=address,undefined)
endif()

if(NOCTURNE_BUILD_POSIX_HOST)
    if(NOT NOCTURNE_POSIX_AVAILABLE)
        message(FATAL_ERROR "NOCTURNE_BUILD_POSIX_HOST requires a POSIX terminal platform")
    endif()
    add_library(nocturne_posix_host STATIC src/posix_host.c)
    add_library(Nocturne::posix_host ALIAS nocturne_posix_host)
    target_link_libraries(nocturne_posix_host PUBLIC Nocturne::nocturne)
    target_compile_options(nocturne_posix_host PRIVATE -Wall -Wextra -Wpedantic -Werror)
    set_target_properties(nocturne_posix_host PROPERTIES EXPORT_NAME posix_host
                          C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                          POSITION_INDEPENDENT_CODE ON)
    install(TARGETS nocturne_posix_host EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/posix_host.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_WEB_HOST)
    if(NOT NOCTURNE_POSIX_AVAILABLE)
        message(FATAL_ERROR "NOCTURNE_BUILD_WEB_HOST requires a POSIX platform")
    endif()
    if(NOT Python3_Interpreter_FOUND)
        message(FATAL_ERROR "NOCTURNE_BUILD_WEB_HOST needs Python 3 to generate its page; "
                            "install it or configure with -DNOCTURNE_BUILD_WEB_HOST=OFF")
    endif()
    set(nocturne_web_host_page "${CMAKE_CURRENT_BINARY_DIR}/web_host_page.c")
    add_custom_command(OUTPUT "${nocturne_web_host_page}"
        COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tools/web_host_page.py"
                --c "${nocturne_web_host_page}"
        DEPENDS tools/web_host_page.py src/web_host_page.in.html gallery/web/glyphs.mjs gallery/web/canvas.mjs
        COMMENT "Generating the web host page" VERBATIM)
    include(CheckSymbolExists)
    # glibc and macOS declare getentropy in sys/random.h, musl in unistd.h.
    check_symbol_exists(getentropy "sys/types.h;sys/random.h" NOCTURNE_HAVE_GETENTROPY)
    if(NOT NOCTURNE_HAVE_GETENTROPY)
        check_symbol_exists(getentropy "unistd.h" NOCTURNE_HAVE_GETENTROPY_UNISTD)
        set(NOCTURNE_HAVE_GETENTROPY ${NOCTURNE_HAVE_GETENTROPY_UNISTD})
    endif()
    # The installed library, and a test build of the same sources with
    # hooks for entropy failure, small queue limits and counters.
    foreach(nocturne_web_target IN ITEMS nocturne_web_host nocturne_web_host_test)
        # web_host.c includes web_host_crypto.c, so its helpers stay private.
        add_library(${nocturne_web_target} STATIC src/web_host.c src/web_host_platform.c "${nocturne_web_host_page}")
        target_link_libraries(${nocturne_web_target} PUBLIC Nocturne::nocturne)
        target_include_directories(${nocturne_web_target} PRIVATE src)
        target_compile_options(${nocturne_web_target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
        if(NOCTURNE_HAVE_GETENTROPY)
            target_compile_definitions(${nocturne_web_target} PRIVATE NT_WEB_HAVE_GETENTROPY)
        endif()
        set_target_properties(${nocturne_web_target} PROPERTIES
                              C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                              POSITION_INDEPENDENT_CODE ON)
    endforeach()
    target_compile_definitions(nocturne_web_host_test PUBLIC NT_WEB_HOST_TESTING)
    set_target_properties(nocturne_web_host_test PROPERTIES EXCLUDE_FROM_ALL ON)
    add_library(Nocturne::web_host ALIAS nocturne_web_host)
    set_target_properties(nocturne_web_host PROPERTIES EXPORT_NAME web_host)
    install(TARGETS nocturne_web_host EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/web_host.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_GTK_HOST)
    if(NOT NOCTURNE_POSIX_AVAILABLE)
        message(FATAL_ERROR "NOCTURNE_BUILD_GTK_HOST requires a POSIX platform")
    endif()
    if(NOT PKG_CONFIG_FOUND)
        message(FATAL_ERROR "NOCTURNE_BUILD_GTK_HOST needs pkg-config to find GTK 4; "
                            "install it or configure with -DNOCTURNE_BUILD_GTK_HOST=OFF")
    endif()
    if(NOT NocturneGtk4_FOUND)
        pkg_check_modules(NocturneGtk4 REQUIRED IMPORTED_TARGET GLOBAL gtk4)
    endif()
    add_library(nocturne_gtk_host STATIC src/gtk_host.c src/gtk_host_paint.c)
    add_library(Nocturne::gtk_host ALIAS nocturne_gtk_host)
    target_link_libraries(nocturne_gtk_host PUBLIC Nocturne::nocturne PkgConfig::NocturneGtk4)
    target_include_directories(nocturne_gtk_host PRIVATE src)
    target_compile_options(nocturne_gtk_host PRIVATE -Wall -Wextra -Wpedantic -Werror)
    # GLib macros used by the GTK host can expand to C11 static assertions.
    set_target_properties(nocturne_gtk_host PROPERTIES EXPORT_NAME gtk_host
                          C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                          POSITION_INDEPENDENT_CODE ON)
    install(TARGETS nocturne_gtk_host EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/gtk_host.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_WINDOWS_HOST)
    if(NOT WIN32)
        message(FATAL_ERROR "NOCTURNE_BUILD_WINDOWS_HOST requires Windows")
    endif()
    add_library(nocturne_windows_host STATIC src/windows_host.c)
    add_library(Nocturne::windows_host ALIAS nocturne_windows_host)
    target_link_libraries(nocturne_windows_host PUBLIC Nocturne::nocturne)
    if(NOT MSVC)
        target_compile_options(nocturne_windows_host PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    set_target_properties(nocturne_windows_host PROPERTIES EXPORT_NAME windows_host
                          C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    install(TARGETS nocturne_windows_host EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/windows_host.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_GRAPH)
    add_library(nocturne_graph STATIC src/graph_layout.c src/graph_view.c src/scene_graph.c)
    add_library(Nocturne::graph ALIAS nocturne_graph)
    target_link_libraries(nocturne_graph PUBLIC Nocturne::nocturne)
    set_target_properties(nocturne_graph PROPERTIES EXPORT_NAME graph
                          C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                          POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(nocturne_graph PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    install(TARGETS nocturne_graph EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/graph.h include/nocturne/scene_graph.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_SPATIAL)
    add_library(nocturne_spatial STATIC src/spatial.c src/spatial_path.c src/spatial_exact.c
                src/spatial_projection.c src/spatial_clip.c src/spatial_pick.c
                src/spatial_mesh.c src/spatial_obj.c src/spatial_polygon.c src/spatial_raster.c src/model_view.c
                src/spatial_surface_pose.c src/spatial_contact.c
                src/camera_rig.c src/camera_flight.c src/backdrop.c src/backdrop_view.c src/layer_raster.c src/spatial_ribbon.c
                src/window_background_warp.c src/weather.c src/weather_kinetic.c src/weather_atelier.c
                src/weather_observatory.c src/weather_studio.c src/weather_world.c src/weather_thermal.c
                src/weather_volume.c src/weather_field.c src/weather_arc.c src/sky.c src/stage_background.c
                src/graph_spatial_layout.c src/graph_spatial_view.c src/layer_view.c src/scene_spatial.c)
    add_library(Nocturne::spatial ALIAS nocturne_spatial)
    target_link_libraries(nocturne_spatial PUBLIC Nocturne::nocturne)
    set_target_properties(nocturne_spatial PROPERTIES EXPORT_NAME spatial
                          C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                          POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(nocturne_spatial PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(nocturne_spatial PRIVATE -frounding-math)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        # Camera poses, backdrop cells and weather must not depend on FMA contraction.
        set_property(SOURCE src/camera_rig.c src/camera_flight.c src/backdrop.c src/window_background_warp.c
                     src/weather.c src/weather_kinetic.c src/weather_atelier.c src/weather_observatory.c
                     src/weather_studio.c src/weather_world.c src/weather_thermal.c src/weather_volume.c
                     src/weather_field.c src/weather_arc.c src/sky.c src/stage_background.c
                     APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)
    endif()
    install(TARGETS nocturne_spatial EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/spatial.h include/nocturne/spatial_mesh.h include/nocturne/spatial_surface.h
            include/nocturne/model_view.h include/nocturne/camera_rig.h include/nocturne/backdrop.h
            include/nocturne/layer_raster.h include/nocturne/spatial_ribbon.h include/nocturne/graph_spatial.h
            include/nocturne/layer_view.h include/nocturne/scene_spatial.h include/nocturne/window_background_warp.h
            include/nocturne/weather.h include/nocturne/sky.h include/nocturne/stage_background.h
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

if(NOCTURNE_BUILD_SIMULATION)
    add_library(nocturne_simulation STATIC src/simulation_wave.c src/simulation_flow.c src/simulation_contact.c src/simulation_spray.c
                src/simulation_transport.c src/simulation_hull.c src/simulation_immersion.c
                src/simulation_hull_measure.c src/simulation_response.c src/simulation_coupling.c
                src/simulation_body.c src/simulation_wide.c src/simulation_surface.c
                src/simulation_view.c src/simulation_view_draw.c src/simulation_view_capture.c src/scene_simulation.c)
    add_library(Nocturne::simulation ALIAS nocturne_simulation)
    target_link_libraries(nocturne_simulation PUBLIC Nocturne::spatial)
    set_target_properties(nocturne_simulation PROPERTIES EXPORT_NAME simulation
                          C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF
                          POSITION_INDEPENDENT_CODE ON)
    if(NOT MSVC)
        target_compile_options(nocturne_simulation PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endif()
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(nocturne_simulation PRIVATE -frounding-math)
    endif()
    install(TARGETS nocturne_simulation EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES include/nocturne/simulation.h include/nocturne/simulation_view.h include/nocturne/scene_simulation.h DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nocturne)
endif()

# Assets, materials and deterministic math. The bundled fdlibm makes the
# transcendental functions identical on every platform; contraction off
# and no fast-math keep every other expression rounding the same way.
set(NOCTURNE_FDLIBM_SOURCES
    src/fdlibm/k_sin.c src/fdlibm/k_cos.c src/fdlibm/k_tan.c src/fdlibm/e_rem_pio2.c
    src/fdlibm/k_rem_pio2.c src/fdlibm/s_sin.c src/fdlibm/s_cos.c src/fdlibm/s_tan.c
    src/fdlibm/s_atan.c src/fdlibm/e_atan2.c src/fdlibm/e_exp.c src/fdlibm/s_expm1.c
    src/fdlibm/e_log.c src/fdlibm/s_log1p.c src/fdlibm/e_pow.c src/fdlibm/e_hypot.c
    src/fdlibm/s_cbrt.c)
target_sources(nocturne PRIVATE ${NOCTURNE_FDLIBM_SOURCES} src/cell_art.c src/cell_art_ansi.c
               src/paint_material.c src/palette.c src/page_palette.c src/tdf.c src/outline_font.c src/outline_cff.c)
if(NOT MSVC)
    set_property(SOURCE ${NOCTURNE_FDLIBM_SOURCES} APPEND PROPERTY COMPILE_OPTIONS
                 -Wno-parentheses -Wno-sign-compare -Wno-unused-variable -Wno-unused-but-set-variable)
endif()
foreach(nocturne_library IN ITEMS nocturne nocturne_graph nocturne_spatial nocturne_simulation)
    if(TARGET ${nocturne_library})
        if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
            target_compile_options(${nocturne_library} PRIVATE -ffp-contract=off -fno-fast-math)
        elseif(MSVC)
            target_compile_options(${nocturne_library} PRIVATE /fp:precise)
        endif()
    endif()
endforeach()
install(FILES src/fdlibm/NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/nocturne RENAME fdlibm-NOTICE.txt)
if(BUILD_TESTING)
    add_executable(nocturne_numeric tests/consumer/numeric.c)
    target_link_libraries(nocturne_numeric PRIVATE Nocturne::nocturne)
    add_test(NAME numeric COMMAND nocturne_numeric)
    add_executable(nocturne_cell_art tests/consumer/cell_art.c)
    target_link_libraries(nocturne_cell_art PRIVATE Nocturne::nocturne)
    add_test(NAME cell_art COMMAND nocturne_cell_art)
    add_executable(nocturne_material tests/consumer/material.c)
    target_link_libraries(nocturne_material PRIVATE Nocturne::nocturne)
    add_test(NAME material COMMAND nocturne_material)
    add_executable(nocturne_component_color tests/consumer/component_color.c)
    target_link_libraries(nocturne_component_color PRIVATE Nocturne::nocturne)
    add_test(NAME component_color COMMAND nocturne_component_color)
    add_executable(nocturne_prompt_material tests/consumer/prompt_material.c)
    target_link_libraries(nocturne_prompt_material PRIVATE Nocturne::nocturne)
    add_test(NAME prompt_material COMMAND nocturne_prompt_material)
    add_executable(nocturne_pattern_material tests/consumer/pattern_material.c)
    target_link_libraries(nocturne_pattern_material PRIVATE Nocturne::nocturne)
    add_test(NAME pattern_material COMMAND nocturne_pattern_material)
    add_executable(nocturne_color_reduction tests/consumer/color_reduction.c)
    target_link_libraries(nocturne_color_reduction PRIVATE Nocturne::nocturne)
    add_test(NAME color_reduction COMMAND nocturne_color_reduction)
    add_executable(nocturne_stage_look tests/consumer/stage_look.c)
    target_link_libraries(nocturne_stage_look PRIVATE Nocturne::nocturne)
    add_test(NAME stage_look COMMAND nocturne_stage_look)
    add_executable(nocturne_widget_look tests/consumer/widget_look.c)
    target_link_libraries(nocturne_widget_look PRIVATE Nocturne::nocturne)
    add_test(NAME widget_look COMMAND nocturne_widget_look)
    add_executable(nocturne_prompt_pointer tests/consumer/prompt_pointer.c)
    target_link_libraries(nocturne_prompt_pointer PRIVATE Nocturne::nocturne)
    add_test(NAME prompt_pointer COMMAND nocturne_prompt_pointer)
    add_executable(nocturne_prompt_words tests/consumer/prompt_words.c)
    target_link_libraries(nocturne_prompt_words PRIVATE Nocturne::nocturne)
    add_test(NAME prompt_words COMMAND nocturne_prompt_words)
    add_executable(nocturne_scene_input tests/consumer/scene_input.c)
    target_link_libraries(nocturne_scene_input PRIVATE Nocturne::nocturne)
    add_test(NAME scene_input COMMAND nocturne_scene_input)
    add_executable(nocturne_scene_pages tests/consumer/scene_pages.c)
    target_link_libraries(nocturne_scene_pages PRIVATE Nocturne::nocturne)
    add_test(NAME scene_pages COMMAND nocturne_scene_pages)
    add_executable(nocturne_scene_schedule tests/consumer/scene_schedule.c)
    target_link_libraries(nocturne_scene_schedule PRIVATE Nocturne::nocturne)
    add_test(NAME scene_schedule COMMAND nocturne_scene_schedule)
    add_executable(nocturne_scene_undo tests/consumer/scene_undo.c)
    target_link_libraries(nocturne_scene_undo PRIVATE Nocturne::nocturne)
    add_test(NAME scene_undo COMMAND nocturne_scene_undo)
    add_executable(nocturne_palette tests/consumer/palette.c)
    target_link_libraries(nocturne_palette PRIVATE Nocturne::nocturne)
    add_test(NAME palette COMMAND nocturne_palette)
    add_test(NAME palettes_shipped COMMAND nocturne_palette --shipped "${CMAKE_CURRENT_SOURCE_DIR}/palettes/nocturne.json")
    add_executable(nocturne_page_palette tests/consumer/page_palette.c)
    target_link_libraries(nocturne_page_palette PRIVATE Nocturne::nocturne)
    add_test(NAME page_palette COMMAND nocturne_page_palette)
    add_executable(nocturne_tdf tests/consumer/tdf.c)
    target_link_libraries(nocturne_tdf PRIVATE Nocturne::nocturne)
    add_test(NAME tdf COMMAND nocturne_tdf)
    add_executable(nocturne_outline_font tests/consumer/outline_font.c)
    target_link_libraries(nocturne_outline_font PRIVATE Nocturne::nocturne)
    add_test(NAME outline_font COMMAND nocturne_outline_font)
endif()

if(BUILD_TESTING)
    find_package(Threads QUIET)
    add_executable(nocturne_abi_conformance tests/consumer/abi_conformance.c)
    target_compile_definitions(nocturne_abi_conformance PRIVATE NOCTURNE_ABI_TEST_MAIN)
    set_target_properties(nocturne_abi_conformance PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_link_libraries(nocturne_abi_conformance PRIVATE Nocturne::nocturne)
    add_test(NAME abi_conformance COMMAND nocturne_abi_conformance)
    if(TARGET Nocturne::simulation)
        add_executable(nocturne_surface_flow_contract tests/consumer/surface_flow.c)
        target_link_libraries(nocturne_surface_flow_contract PRIVATE Nocturne::simulation)
        add_test(NAME surface_flow COMMAND nocturne_surface_flow_contract)
        add_executable(nocturne_surface_transport_contract tests/consumer/surface_transport.c)
        target_link_libraries(nocturne_surface_transport_contract PRIVATE Nocturne::simulation)
        add_test(NAME surface_transport COMMAND nocturne_surface_transport_contract)
        add_executable(nocturne_hull_immersion_contract tests/consumer/hull_immersion.c)
        target_link_libraries(nocturne_hull_immersion_contract PRIVATE Nocturne::simulation)
        add_test(NAME hull_immersion COMMAND nocturne_hull_immersion_contract)
        add_executable(nocturne_fluid_coupling_contract tests/consumer/fluid_coupling.c)
        target_link_libraries(nocturne_fluid_coupling_contract PRIVATE Nocturne::simulation)
        add_test(NAME fluid_coupling COMMAND nocturne_fluid_coupling_contract)
        add_executable(nocturne_surface_response_contract tests/consumer/surface_response.c)
        target_link_libraries(nocturne_surface_response_contract PRIVATE Nocturne::simulation)
        add_test(NAME surface_response COMMAND nocturne_surface_response_contract)
        add_executable(nocturne_simulation_view tests/consumer/simulation_view.c)
        target_link_libraries(nocturne_simulation_view PRIVATE Nocturne::simulation Nocturne::spatial)
        add_test(NAME simulation_view COMMAND nocturne_simulation_view)
        add_executable(nocturne_surface_contact_contract tests/consumer/surface_contact.c)
        target_link_libraries(nocturne_surface_contact_contract PRIVATE Nocturne::simulation Nocturne::spatial)
        add_test(NAME surface_contact COMMAND nocturne_surface_contact_contract)
        if(Threads_FOUND AND CMAKE_USE_PTHREADS_INIT)
            foreach(contract IN ITEMS surface_transport hull_immersion fluid_coupling)
                target_compile_definitions(nocturne_${contract}_contract PRIVATE NOCTURNE_TEST_PTHREAD)
                target_link_libraries(nocturne_${contract}_contract PRIVATE Threads::Threads)
            endforeach()
        endif()
    endif()
    if(TARGET Nocturne::spatial)
        add_executable(nocturne_spatial_contract tests/consumer/spatial.c)
        target_link_libraries(nocturne_spatial_contract PRIVATE Nocturne::spatial)
        add_test(NAME spatial COMMAND nocturne_spatial_contract)
        add_executable(nocturne_spatial_projection_contract tests/consumer/spatial_projection.c)
        target_link_libraries(nocturne_spatial_projection_contract PRIVATE Nocturne::spatial)
        add_test(NAME spatial_projection COMMAND nocturne_spatial_projection_contract)
        add_executable(nocturne_spatial_mesh_contract tests/consumer/spatial_mesh.c)
        target_link_libraries(nocturne_spatial_mesh_contract PRIVATE Nocturne::spatial)
        add_test(NAME spatial_mesh COMMAND nocturne_spatial_mesh_contract)
        add_executable(nocturne_layer_raster_contract tests/consumer/layer_raster.c)
        target_link_libraries(nocturne_layer_raster_contract PRIVATE Nocturne::spatial)
        add_test(NAME layer_raster COMMAND nocturne_layer_raster_contract)
        add_executable(nocturne_spatial_quick tests/consumer/spatial_quick.c)
        target_link_libraries(nocturne_spatial_quick PRIVATE Nocturne::spatial)
        add_test(NAME spatial_quick COMMAND nocturne_spatial_quick)
        add_executable(nocturne_spatial_ribbon_contract tests/consumer/spatial_ribbon.c)
        target_link_libraries(nocturne_spatial_ribbon_contract PRIVATE Nocturne::spatial)
        add_test(NAME spatial_ribbon COMMAND nocturne_spatial_ribbon_contract)
        add_executable(nocturne_spatial_surface_contract tests/consumer/spatial_surface.c)
        target_link_libraries(nocturne_spatial_surface_contract PRIVATE Nocturne::spatial)
        add_test(NAME spatial_surface COMMAND nocturne_spatial_surface_contract)
        add_executable(nocturne_model_view tests/consumer/model_view.c)
        target_link_libraries(nocturne_model_view PRIVATE Nocturne::spatial)
        add_test(NAME model_view COMMAND nocturne_model_view)
        add_executable(nocturne_camera_rig_contract tests/consumer/camera_rig.c)
        target_link_libraries(nocturne_camera_rig_contract PRIVATE Nocturne::spatial)
        add_test(NAME camera_rig COMMAND nocturne_camera_rig_contract)
        add_executable(nocturne_camera_flight_golden tests/consumer/camera_flight_golden.c)
        target_link_libraries(nocturne_camera_flight_golden PRIVATE Nocturne::spatial)
        add_test(NAME camera_flight_golden COMMAND nocturne_camera_flight_golden)
        add_executable(nocturne_backdrop_view tests/consumer/backdrop_view.c)
        target_link_libraries(nocturne_backdrop_view PRIVATE Nocturne::spatial)
        add_test(NAME backdrop_view COMMAND nocturne_backdrop_view)
        add_executable(nocturne_backdrop_contract tests/consumer/backdrop.c)
        target_link_libraries(nocturne_backdrop_contract PRIVATE Nocturne::spatial)
        add_test(NAME backdrop COMMAND nocturne_backdrop_contract)
        add_executable(nocturne_window_background tests/consumer/window_background.c)
        target_link_libraries(nocturne_window_background PRIVATE Nocturne::spatial)
        add_test(NAME window_background COMMAND nocturne_window_background)
        add_executable(nocturne_weather tests/consumer/weather.c)
        target_link_libraries(nocturne_weather PRIVATE Nocturne::spatial)
        add_test(NAME weather COMMAND nocturne_weather)
        find_package(Python3 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_test(NAME packs_current COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/packs/make_packs.py" --check)
            # The agent skills: frontmatter, links and the index (skills/README.md). Their example
            # documents are rendered by the same script with --runner, once the scene runner is built.
            add_test(NAME skills_current COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/skills/check_skills.py")
        endif()
        add_executable(nocturne_scene_vocabulary_dump tests/consumer/scene_vocabulary_dump.c)
        target_link_libraries(nocturne_scene_vocabulary_dump PRIVATE Nocturne::spatial)
        if(Python3_Interpreter_FOUND)
            # docs/PACK-CONTENTS.md is generated by tools/packs/contents.py from the packs and the library's own vocabulary.
            add_test(NAME pack_vocabulary COMMAND nocturne_scene_vocabulary_dump "${CMAKE_CURRENT_BINARY_DIR}/scene-vocabulary.json")
            add_test(NAME pack_contents_current COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/packs/contents.py"
                     --vocabulary "${CMAKE_CURRENT_BINARY_DIR}/scene-vocabulary.json" --markdown "${CMAKE_CURRENT_SOURCE_DIR}/docs/PACK-CONTENTS.md" --check)
            set_tests_properties(pack_vocabulary PROPERTIES FIXTURES_SETUP pack_vocabulary)
            set_tests_properties(pack_contents_current PROPERTIES FIXTURES_REQUIRED pack_vocabulary)
        endif()
        add_executable(nocturne_scene_pack_shipped tests/consumer/scene_pack_shipped.c)
        target_link_libraries(nocturne_scene_pack_shipped PRIVATE Nocturne::spatial)
        target_compile_definitions(nocturne_scene_pack_shipped PRIVATE NOCTURNE_PACKS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/packs")
        add_test(NAME scene_pack_shipped COMMAND nocturne_scene_pack_shipped)
        add_executable(nocturne_sky tests/consumer/sky.c)
        target_link_libraries(nocturne_sky PRIVATE Nocturne::spatial)
        add_test(NAME sky COMMAND nocturne_sky)
        add_executable(nocturne_stage_background tests/consumer/stage_background.c)
        target_link_libraries(nocturne_stage_background PRIVATE Nocturne::spatial)
        add_test(NAME stage_background COMMAND nocturne_stage_background)
        add_executable(nocturne_graph_spatial tests/consumer/graph_spatial.c)
        target_link_libraries(nocturne_graph_spatial PRIVATE Nocturne::spatial)
        add_test(NAME graph_spatial COMMAND nocturne_graph_spatial)
        add_executable(nocturne_graph_scene tests/consumer/graph_scene.c)
        target_link_libraries(nocturne_graph_scene PRIVATE Nocturne::spatial)
        add_test(NAME graph_scene COMMAND nocturne_graph_scene)
        add_executable(nocturne_scene_model_view tests/consumer/scene_model_view.c)
        target_link_libraries(nocturne_scene_model_view PRIVATE Nocturne::spatial)
        add_test(NAME scene_model_view COMMAND nocturne_scene_model_view)
        add_executable(nocturne_scene_model_flight tests/consumer/scene_model_flight.c)
        target_link_libraries(nocturne_scene_model_flight PRIVATE Nocturne::spatial)
        add_test(NAME scene_model_flight COMMAND nocturne_scene_model_flight)
        add_executable(nocturne_sky_motion tests/consumer/sky_motion.c)
        target_link_libraries(nocturne_sky_motion PRIVATE Nocturne::spatial)
        add_test(NAME sky_motion COMMAND nocturne_sky_motion)
    endif()
    add_executable(nocturne_particles tests/consumer/particles.c)
    target_link_libraries(nocturne_particles PRIVATE Nocturne::nocturne)
    add_test(NAME particles COMMAND nocturne_particles)
    add_executable(nocturne_deposits tests/consumer/deposits.c)
    target_link_libraries(nocturne_deposits PRIVATE Nocturne::nocturne)
    add_test(NAME deposits COMMAND nocturne_deposits)
    add_executable(nocturne_particle_effects tests/consumer/particle_effects.c)
    target_link_libraries(nocturne_particle_effects PRIVATE Nocturne::nocturne)
    add_test(NAME particle_effects COMMAND nocturne_particle_effects)
    add_executable(nocturne_cell_layer tests/consumer/cell_layer.c)
    target_link_libraries(nocturne_cell_layer PRIVATE Nocturne::nocturne)
    add_test(NAME cell_layer COMMAND nocturne_cell_layer)
    add_executable(nocturne_particle_program tests/consumer/particle_program.c)
    target_link_libraries(nocturne_particle_program PRIVATE Nocturne::nocturne)
    add_test(NAME particle_program COMMAND nocturne_particle_program)
    add_executable(nocturne_particle_tiles tests/consumer/particle_tiles.c)
    target_link_libraries(nocturne_particle_tiles PRIVATE Nocturne::nocturne)
    add_test(NAME particle_tiles COMMAND nocturne_particle_tiles)
    add_executable(nocturne_fields tests/consumer/fields.c)
    target_link_libraries(nocturne_fields PRIVATE Nocturne::nocturne)
    add_test(NAME fields COMMAND nocturne_fields)
    add_executable(nocturne_window tests/consumer/window.c)
    target_link_libraries(nocturne_window PRIVATE Nocturne::nocturne)
    add_test(NAME window COMMAND nocturne_window)
    add_executable(nocturne_notification tests/consumer/notification.c)
    target_link_libraries(nocturne_notification PRIVATE Nocturne::nocturne)
    add_test(NAME notification COMMAND nocturne_notification)
    if(TARGET Nocturne::graph)
        add_executable(nocturne_graph_layout tests/consumer/graph_layout.c)
        target_link_libraries(nocturne_graph_layout PRIVATE Nocturne::graph)
        add_test(NAME graph_layout COMMAND nocturne_graph_layout)
        add_executable(nocturne_graph_view tests/consumer/graph_view.c)
        target_link_libraries(nocturne_graph_view PRIVATE Nocturne::graph)
        add_test(NAME graph_view COMMAND nocturne_graph_view)
        add_executable(nocturne_scene_graph tests/consumer/scene_graph.c)
        target_link_libraries(nocturne_scene_graph PRIVATE Nocturne::graph)
        add_test(NAME scene_graph COMMAND nocturne_scene_graph)
        add_executable(nocturne_graph_workflow tests/consumer/graph_workflow.c)
        target_link_libraries(nocturne_graph_workflow PRIVATE Nocturne::graph)
        add_test(NAME graph_workflow COMMAND nocturne_graph_workflow)
    endif()
    add_executable(nocturne_plot tests/consumer/plot.c)
    target_link_libraries(nocturne_plot PRIVATE Nocturne::nocturne)
    add_test(NAME plot COMMAND nocturne_plot)
    add_executable(nocturne_plot_ground tests/consumer/plot_ground.c)
    target_link_libraries(nocturne_plot_ground PRIVATE Nocturne::nocturne)
    add_test(NAME plot_ground COMMAND nocturne_plot_ground)
    add_executable(nocturne_state_update tests/consumer/state_update.c)
    target_link_libraries(nocturne_state_update PRIVATE Nocturne::nocturne)
    add_test(NAME state_update COMMAND nocturne_state_update)
    add_executable(nocturne_event_rules tests/consumer/event_rules.c)
    target_link_libraries(nocturne_event_rules PRIVATE Nocturne::nocturne)
    add_test(NAME event_rules COMMAND nocturne_event_rules)
    add_executable(nocturne_style tests/consumer/style.c)
    target_link_libraries(nocturne_style PRIVATE Nocturne::nocturne)
    add_test(NAME style COMMAND nocturne_style)
    add_executable(nocturne_binding tests/consumer/binding.c)
    target_link_libraries(nocturne_binding PRIVATE Nocturne::nocturne)
    add_test(NAME binding COMMAND nocturne_binding)
    add_executable(nocturne_property_provider tests/consumer/property_provider.c)
    target_link_libraries(nocturne_property_provider PRIVATE Nocturne::nocturne)
    add_test(NAME property_provider COMMAND nocturne_property_provider)
    add_executable(nocturne_panel_transform tests/consumer/panel_transform.c)
    target_link_libraries(nocturne_panel_transform PRIVATE Nocturne::nocturne)
    add_test(NAME panel_transform COMMAND nocturne_panel_transform)
    add_executable(nocturne_panel_plain tests/consumer/panel_plain.c)
    target_link_libraries(nocturne_panel_plain PRIVATE Nocturne::nocturne)
    add_test(NAME panel_plain COMMAND nocturne_panel_plain)
    add_executable(nocturne_glyph_quick tests/consumer/glyph_quick.c)
    target_link_libraries(nocturne_glyph_quick PRIVATE Nocturne::nocturne)
    add_test(NAME glyph_quick COMMAND nocturne_glyph_quick)
    add_executable(nocturne_text_effect tests/consumer/text_effect.c)
    target_link_libraries(nocturne_text_effect PRIVATE Nocturne::nocturne)
    add_test(NAME text_effect COMMAND nocturne_text_effect)
    add_executable(nocturne_text_effect_options tests/consumer/text_effect_options.c)
    target_link_libraries(nocturne_text_effect_options PRIVATE Nocturne::nocturne)
    add_test(NAME text_effect_options COMMAND nocturne_text_effect_options)
    add_executable(nocturne_prompt_look tests/consumer/prompt_look.c)
    target_link_libraries(nocturne_prompt_look PRIVATE Nocturne::nocturne)
    add_test(NAME prompt_look COMMAND nocturne_prompt_look)
    add_executable(nocturne_text_transition tests/consumer/text_transition.c)
    target_link_libraries(nocturne_text_transition PRIVATE Nocturne::nocturne)
    add_test(NAME text_transition COMMAND nocturne_text_transition)
    add_executable(nocturne_window_transition tests/consumer/window_transition.c)
    target_link_libraries(nocturne_window_transition PRIVATE Nocturne::nocturne)
    add_test(NAME window_transition COMMAND nocturne_window_transition)
    add_executable(nocturne_transition_clusters tests/consumer/transition_clusters.c)
    target_link_libraries(nocturne_transition_clusters PRIVATE Nocturne::nocturne)
    add_test(NAME transition_clusters COMMAND nocturne_transition_clusters)
    add_executable(nocturne_timeline tests/consumer/timeline.c)
    target_link_libraries(nocturne_timeline PRIVATE Nocturne::nocturne)
    add_test(NAME timeline COMMAND nocturne_timeline)
    add_executable(nocturne_spring tests/consumer/spring.c)
    target_link_libraries(nocturne_spring PRIVATE Nocturne::nocturne)
    add_test(NAME spring COMMAND nocturne_spring)
    add_executable(nocturne_contracts tests/contracts.c)
    target_link_libraries(nocturne_contracts PRIVATE Nocturne::nocturne)
    add_test(NAME component_contracts COMMAND nocturne_contracts)
    add_executable(nocturne_unicode_grapheme tests/unicode_grapheme.c)
    target_link_libraries(nocturne_unicode_grapheme PRIVATE Nocturne::nocturne)
    add_test(NAME unicode_grapheme COMMAND nocturne_unicode_grapheme
             "${CMAKE_CURRENT_SOURCE_DIR}/unicode/17.0.0/GraphemeBreakTest.txt")
    add_executable(nocturne_unicode_analysis tests/unicode_analysis.c)
    target_link_libraries(nocturne_unicode_analysis PRIVATE Nocturne::nocturne)
    add_test(NAME unicode_analysis COMMAND nocturne_unicode_analysis
             "${CMAKE_CURRENT_SOURCE_DIR}/unicode/17.0.0/LineBreakTest.txt"
             "${CMAKE_CURRENT_SOURCE_DIR}/unicode/17.0.0/BidiTest.txt"
             "${CMAKE_CURRENT_SOURCE_DIR}/unicode/17.0.0/BidiCharacterTest.txt")
    add_executable(nocturne_text_analysis_contracts tests/text_analysis_contracts.c)
    target_link_libraries(nocturne_text_analysis_contracts PRIVATE Nocturne::nocturne)
    add_test(NAME text_analysis_contracts COMMAND nocturne_text_analysis_contracts)
    add_executable(nocturne_text_layout tests/text_layout.c)
    target_link_libraries(nocturne_text_layout PRIVATE Nocturne::nocturne)
    add_test(NAME text_layout COMMAND nocturne_text_layout)
    add_executable(nocturne_text_storage tests/text_storage.c)
    target_link_libraries(nocturne_text_storage PRIVATE Nocturne::nocturne)
    add_test(NAME text_storage COMMAND nocturne_text_storage)
    add_executable(nocturne_paint_sampling tests/paint_sampling.c)
    target_link_libraries(nocturne_paint_sampling PRIVATE Nocturne::nocturne)
    add_test(NAME paint_sampling COMMAND nocturne_paint_sampling)
    add_executable(nocturne_surface tests/surface.c)
    target_link_libraries(nocturne_surface PRIVATE Nocturne::nocturne)
    add_test(NAME surface COMMAND nocturne_surface)
    add_executable(nocturne_blend tests/blend.c)
    target_link_libraries(nocturne_blend PRIVATE Nocturne::nocturne)
    add_test(NAME blend COMMAND nocturne_blend)
    add_executable(nocturne_srgb_tables tests/srgb_tables.c)
    target_link_libraries(nocturne_srgb_tables PRIVATE Nocturne::nocturne)
    # The test evaluates the library's own formulas, so it is compiled as the library is.
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(nocturne_srgb_tables PRIVATE -ffp-contract=off -fno-fast-math)
    elseif(MSVC)
        target_compile_options(nocturne_srgb_tables PRIVATE /fp:precise)
    endif()
    add_test(NAME srgb_tables COMMAND nocturne_srgb_tables)
    add_executable(nocturne_canvas tests/canvas.c)
    target_link_libraries(nocturne_canvas PRIVATE Nocturne::nocturne)
    add_test(NAME canvas COMMAND nocturne_canvas)
    add_executable(nocturne_presentation tests/presentation.c)
    target_link_libraries(nocturne_presentation PRIVATE Nocturne::nocturne)
    add_test(NAME presentation COMMAND nocturne_presentation)
    add_executable(nocturne_present_diff tests/present_diff.c)
    target_link_libraries(nocturne_present_diff PRIVATE Nocturne::nocturne)
    add_test(NAME present_diff COMMAND nocturne_present_diff)
    # A benchmark, not a gate: run it by hand.
    add_executable(nocturne_present_bench tests/bench/present_bench.c)
    target_link_libraries(nocturne_present_bench PRIVATE Nocturne::nocturne)
    add_executable(nocturne_component_lifecycle tests/component_lifecycle.c)
    target_link_libraries(nocturne_component_lifecycle PRIVATE Nocturne::nocturne)
    if(Threads_FOUND AND CMAKE_USE_PTHREADS_INIT)
        target_compile_definitions(nocturne_component_lifecycle PRIVATE NOCTURNE_TEST_PTHREAD)
        target_link_libraries(nocturne_component_lifecycle PRIVATE Threads::Threads)
    endif()
    add_test(NAME component_lifecycle COMMAND nocturne_component_lifecycle)
    add_executable(nocturne-bench tests/bench/render_bench.c)
    target_link_libraries(nocturne-bench PRIVATE Nocturne::nocturne)
    if(TARGET Nocturne::spatial)
        target_link_libraries(nocturne-bench PRIVATE Nocturne::spatial)
        target_compile_definitions(nocturne-bench PRIVATE NT_BENCH_SPATIAL)
    endif()
    # The benchmark's counts are checked here; its times are read on a measuring machine, never by a test.
    # A quiet screen publishes, paints, allocates and copies nothing after its two warm frames.
    add_test(NAME render_bench_quiet COMMAND nocturne-bench quiet 50)
    set_tests_properties(render_bench_quiet PROPERTIES PASS_REGULAR_EXPRESSION
        "\"screen\":\"quiet\",\"frames\":50,.*\"publishes\":0,\"nodes_painted\":0,\"allocations\":0,\"full_frame_copies\":0,\"cells_copied\":0,")
    # A bar that moves at each frame of a 200-column screen: one node and its 200 cells, not the screen.
    add_test(NAME render_bench_dashboard COMMAND nocturne-bench dashboard 50)
    set_tests_properties(render_bench_dashboard PROPERTIES PASS_REGULAR_EXPRESSION
        "\"publishes\":50,\"nodes_painted\":50,.*\"partial\":50,\"cells_painted\":10000,")
    # One node changes at each frame (of seventeen; of a thousand), only that one is painted and no text is measured.
    foreach(screen bar scroll button choice large)
        add_test(NAME render_bench_${screen} COMMAND nocturne-bench ${screen} 50)
        set_tests_properties(render_bench_${screen} PROPERTIES PASS_REGULAR_EXPRESSION
            "\"publishes\":50,\"nodes_painted\":50,.*\"partial\":50,.*\"leaves_measured\":0,")
    endforeach()
    # One label gets another text at each frame: one label is measured.
    add_test(NAME render_bench_label COMMAND nocturne-bench label 50)
    set_tests_properties(render_bench_label PROPERTIES PASS_REGULAR_EXPRESSION
        "\"publishes\":50,.*\"leaves_measured\":50,")
    # A refused argument is answered with the usage text (a crash would not print it).
    add_test(NAME render_bench_bad_input COMMAND nocturne-bench quiet 0)
    add_test(NAME render_bench_bad_screen COMMAND nocturne-bench nowhere)
    set_tests_properties(render_bench_bad_input render_bench_bad_screen PROPERTIES
        PASS_REGULAR_EXPRESSION "^usage: nocturne-bench quiet")
    add_executable(nocturne_render_cpu tests/render_cpu.c)
    target_link_libraries(nocturne_render_cpu PRIVATE Nocturne::nocturne)
    add_test(NAME render_cpu COMMAND nocturne_render_cpu)
    # The frame comparison (tools/render/compare_frames.py) unpacks a source archive of each commit: what it
    # writes and what it refuses, on archives the test makes itself.
    if(UNIX AND Python3_Interpreter_FOUND)
        add_test(NAME frame_comparison_archive COMMAND "${Python3_EXECUTABLE}" -I
                 "${CMAKE_CURRENT_SOURCE_DIR}/tools/render/test_compare_frames.py")
    endif()
    add_executable(nocturne_tree_damage tests/tree_damage.c)
    target_link_libraries(nocturne_tree_damage PRIVATE Nocturne::nocturne)
    add_test(NAME tree_damage COMMAND nocturne_tree_damage)
    add_executable(nocturne_partial_paint tests/partial_paint.c)
    target_link_libraries(nocturne_partial_paint PRIVATE Nocturne::nocturne)
    add_test(NAME partial_paint COMMAND nocturne_partial_paint)
    add_executable(nocturne_publish_reuse tests/publish_reuse.c)
    target_link_libraries(nocturne_publish_reuse PRIVATE Nocturne::nocturne)
    add_test(NAME publish_reuse COMMAND nocturne_publish_reuse)
    add_executable(nocturne_box_layout tests/box_layout.c)
    target_link_libraries(nocturne_box_layout PRIVATE Nocturne::nocturne)
    add_test(NAME box_layout COMMAND nocturne_box_layout)
    add_executable(nocturne_viewport tests/consumer/viewport.c)
    target_link_libraries(nocturne_viewport PRIVATE Nocturne::nocturne)
    add_test(NAME viewport COMMAND nocturne_viewport)
    add_executable(nocturne_composition tests/consumer/composition.c tests/consumer/indicator.c)
    target_link_libraries(nocturne_composition PRIVATE Nocturne::nocturne)
    add_test(NAME composition COMMAND nocturne_composition)
    add_executable(nocturne_input tests/consumer/input.c)
    target_link_libraries(nocturne_input PRIVATE Nocturne::nocturne)
    add_test(NAME input COMMAND nocturne_input)
    add_executable(nocturne_routing tests/consumer/routing.c)
    target_link_libraries(nocturne_routing PRIVATE Nocturne::nocturne)
    add_test(NAME routing COMMAND nocturne_routing)
    add_executable(nocturne_editor tests/consumer/editor.c)
    target_link_libraries(nocturne_editor PRIVATE Nocturne::nocturne)
    add_test(NAME editor COMMAND nocturne_editor)
    add_executable(nocturne_editor_history tests/consumer/editor_history.c)
    target_link_libraries(nocturne_editor_history PRIVATE Nocturne::nocturne)
    add_test(NAME editor_history COMMAND nocturne_editor_history)
    add_executable(nocturne_controls tests/consumer/controls.c)
    target_link_libraries(nocturne_controls PRIVATE Nocturne::nocturne)
    add_test(NAME controls COMMAND nocturne_controls)
    add_executable(nocturne_json tests/consumer/json.c)
    target_link_libraries(nocturne_json PRIVATE Nocturne::nocturne)
    add_test(NAME json COMMAND nocturne_json)
    add_executable(nocturne_expression tests/consumer/expression.c)
    target_link_libraries(nocturne_expression PRIVATE Nocturne::nocturne)
    add_test(NAME expression COMMAND nocturne_expression)
    add_executable(nocturne_scene_pack tests/consumer/scene_pack.c)
    target_link_libraries(nocturne_scene_pack PRIVATE Nocturne::nocturne)
    add_test(NAME scene_pack COMMAND nocturne_scene_pack)
    add_executable(nocturne_scene_import tests/consumer/scene_import.c)
    target_link_libraries(nocturne_scene_import PRIVATE Nocturne::nocturne)
    target_compile_definitions(nocturne_scene_import PRIVATE NOCTURNE_IMPORT_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/import"
                               NOCTURNE_SOURCE_ROOT="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME scene_import COMMAND nocturne_scene_import)
    # Run the wall-clock checks independently of the other CTest cases.
    set_tests_properties(json scene_import PROPERTIES RUN_SERIAL TRUE)
    add_test(NAME scene_import_memory COMMAND nocturne_scene_import --memory)
    add_test(NAME scene_import_fuzz COMMAND nocturne_scene_import --fuzz)
    add_executable(nocturne_scene_feed tests/consumer/scene_feed.c)
    target_link_libraries(nocturne_scene_feed PRIVATE Nocturne::nocturne)
    add_test(NAME scene_feed COMMAND nocturne_scene_feed)
    add_executable(nocturne_scene_long_run tests/consumer/scene_long_run.c)
    target_link_libraries(nocturne_scene_long_run PRIVATE Nocturne::nocturne)
    add_test(NAME scene_long_run COMMAND nocturne_scene_long_run)
    add_executable(nocturne_scene_motion tests/consumer/scene_motion.c)
    target_link_libraries(nocturne_scene_motion PRIVATE Nocturne::nocturne)
    add_test(NAME scene_motion COMMAND nocturne_scene_motion)
    add_executable(nocturne_scene tests/consumer/scene.c)
    target_link_libraries(nocturne_scene PRIVATE Nocturne::nocturne)
    add_test(NAME scene COMMAND nocturne_scene)
    add_executable(nocturne_scene_mix_choices tests/consumer/scene_mix_choices.c)
    target_link_libraries(nocturne_scene_mix_choices PRIVATE Nocturne::nocturne)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(nocturne_scene_mix_choices PRIVATE -ffp-contract=off)
    endif()
    add_test(NAME scene_mix_choices COMMAND nocturne_scene_mix_choices)
    add_executable(nocturne_scene_layer tests/consumer/scene_layer.c)
    target_link_libraries(nocturne_scene_layer PRIVATE Nocturne::nocturne)
    add_test(NAME scene_layer COMMAND nocturne_scene_layer)
    add_executable(nocturne_skin tests/consumer/skin.c)
    target_link_libraries(nocturne_skin PRIVATE Nocturne::nocturne)
    add_test(NAME skin COMMAND nocturne_skin)
    add_executable(nocturne_stage tests/consumer/stage.c)
    target_link_libraries(nocturne_stage PRIVATE Nocturne::nocturne)
    add_test(NAME stage COMMAND nocturne_stage)
    add_executable(nocturne_depth tests/consumer/depth.c)
    target_link_libraries(nocturne_depth PRIVATE Nocturne::nocturne)
    add_test(NAME depth COMMAND nocturne_depth)
    add_executable(nocturne_mix tests/consumer/mix.c)
    target_link_libraries(nocturne_mix PRIVATE Nocturne::nocturne)
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(nocturne_mix PRIVATE -ffp-contract=off)
    endif()
    add_test(NAME mix COMMAND nocturne_mix)
    add_executable(nocturne_paint_mix tests/consumer/paint_mix.c)
    target_link_libraries(nocturne_paint_mix PRIVATE Nocturne::nocturne)
    add_test(NAME paint_mix COMMAND nocturne_paint_mix)
    add_executable(nocturne_prompt tests/consumer/prompt.c)
    target_link_libraries(nocturne_prompt PRIVATE Nocturne::nocturne)
    add_test(NAME prompt COMMAND nocturne_prompt)
    add_executable(nocturne_status_area tests/consumer/status_area.c)
    target_link_libraries(nocturne_status_area PRIVATE Nocturne::nocturne)
    add_test(NAME status_area COMMAND nocturne_status_area)
    add_executable(nocturne_panel_mesh tests/consumer/panel_mesh.c)
    target_link_libraries(nocturne_panel_mesh PRIVATE Nocturne::nocturne)
    add_test(NAME panel_mesh COMMAND nocturne_panel_mesh)
    add_executable(nocturne_shade tests/consumer/shade.c)
    target_link_libraries(nocturne_shade PRIVATE Nocturne::nocturne)
    add_test(NAME shade COMMAND nocturne_shade)
    add_executable(nocturne_modal tests/consumer/modal.c)
    target_link_libraries(nocturne_modal PRIVATE Nocturne::nocturne)
    add_test(NAME modal COMMAND nocturne_modal)
    add_executable(nocturne_window_chrome tests/consumer/window_chrome.c)
    target_link_libraries(nocturne_window_chrome PRIVATE Nocturne::nocturne)
    add_test(NAME window_chrome COMMAND nocturne_window_chrome)
    add_executable(nocturne_modal_edit tests/consumer/modal_edit.c)
    target_link_libraries(nocturne_modal_edit PRIVATE Nocturne::nocturne)
    add_test(NAME modal_edit COMMAND nocturne_modal_edit)
    if(TARGET Nocturne::windows_host)
        add_executable(nocturne_windows_console tests/consumer/windows_host.c)
        target_link_libraries(nocturne_windows_console PRIVATE Nocturne::windows_host)
        add_test(NAME windows_console COMMAND nocturne_windows_console)
    endif()
    if(TARGET Nocturne::posix_host)
        find_package(Python3 QUIET COMPONENTS Interpreter)
        if(Python3_Interpreter_FOUND)
            add_executable(nocturne_posix_probe tests/consumer/posix_host.c)
            target_link_libraries(nocturne_posix_probe PRIVATE Nocturne::posix_host)
            add_test(NAME posix_terminal COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/posix_host.py" $<TARGET_FILE:nocturne_posix_probe>)
            add_executable(nocturne_window_terminal tests/consumer/window_terminal.c)
            target_link_libraries(nocturne_window_terminal PRIVATE Nocturne::posix_host)
            add_test(NAME window_terminal COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/window_terminal.py" $<TARGET_FILE:nocturne_window_terminal>)
            add_executable(nocturne_panel_editor tests/consumer/panel_editor.c)
            target_link_libraries(nocturne_panel_editor PRIVATE Nocturne::posix_host)
            add_test(NAME panel_editor COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/panel_editor.py" $<TARGET_FILE:nocturne_panel_editor>)
            if(TARGET Nocturne::graph)
                add_executable(nocturne_visual_terminal tests/consumer/visual_terminal.c)
                target_link_libraries(nocturne_visual_terminal PRIVATE Nocturne::posix_host Nocturne::graph)
                add_test(NAME visual_terminal COMMAND "${Python3_EXECUTABLE}"
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/visual_terminal.py" $<TARGET_FILE:nocturne_visual_terminal>)
            endif()
            add_executable(nocturne_terminal_profile tests/consumer/terminal_profile.c)
            target_link_libraries(nocturne_terminal_profile PRIVATE Nocturne::posix_host)
            add_test(NAME terminal_profiles COMMAND "${Python3_EXECUTABLE}"
                     "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/terminal_profile.py"
                     $<TARGET_FILE:nocturne_terminal_profile>)
            if(TARGET nocturne_web_host_test)
                # The web host's tests: a C probe (unit checks, and a host
                # the Python driver steps over pipes) and the page generator.
                # They use loopback TCP only.
                add_executable(nocturne_web_host_probe tests/consumer/web_host.c)
                target_link_libraries(nocturne_web_host_probe PRIVATE nocturne_web_host_test Nocturne::posix_host)
                target_include_directories(nocturne_web_host_probe PRIVATE src)
                add_test(NAME web_host_unit COMMAND nocturne_web_host_probe unit)
                add_test(NAME web_host_wire COMMAND "${Python3_EXECUTABLE}" -I
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/web_host.py" $<TARGET_FILE:nocturne_web_host_probe>)
                set_tests_properties(web_host_wire PROPERTIES TIMEOUT 300)
                add_test(NAME web_host_page COMMAND "${Python3_EXECUTABLE}" -I
                         "${CMAKE_CURRENT_SOURCE_DIR}/tools/web_host_page.py" --check)
            endif()
            if(TARGET Nocturne::gtk_host AND TARGET Nocturne::spatial)
                # The GTK host's tests: a probe the Python driver steers over pipes,
                # in a private Xvfb, with XTest for input. They skip (status 77)
                # without Xvfb and the X libraries.
                add_executable(nocturne_gtk_host_probe tests/consumer/gtk_host.c)
                target_link_libraries(nocturne_gtk_host_probe PRIVATE Nocturne::gtk_host Nocturne::posix_host Nocturne::spatial)
                target_include_directories(nocturne_gtk_host_probe PRIVATE src)
                target_compile_options(nocturne_gtk_host_probe PRIVATE -Wall -Wextra -Werror)
                set_target_properties(nocturne_gtk_host_probe PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
                foreach(group IN ITEMS unit render input close resize mirror lifetime speed queue idle extra text paint)
                    add_test(NAME gtk_host_${group} COMMAND "${Python3_EXECUTABLE}" -I
                             "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/gtk_host.py" $<TARGET_FILE:nocturne_gtk_host_probe> ${group})
                    set_tests_properties(gtk_host_${group} PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
                endforeach()
                # The gtk-mirror example, built here against the tree: a pty and a private X server show that its loop wakes
                # for the tree's own updates.
                add_executable(nocturne_gtk_mirror_example examples/gtk-mirror/main.c)
                target_link_libraries(nocturne_gtk_mirror_example PRIVATE Nocturne::gtk_host Nocturne::posix_host)
                target_compile_options(nocturne_gtk_mirror_example PRIVATE -Wall -Wextra -Wpedantic -Werror)
                set_target_properties(nocturne_gtk_mirror_example PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
                add_test(NAME gtk_host_example COMMAND "${Python3_EXECUTABLE}" -I
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/gtk_host.py" $<TARGET_FILE:nocturne_gtk_mirror_example> example)
                set_tests_properties(gtk_host_example PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
                # The same render group with a cache of two shaped glyphs: it must evict and go on drawing.
                add_test(NAME gtk_host_render_small_cache COMMAND "${Python3_EXECUTABLE}" -I
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/gtk_host.py" $<TARGET_FILE:nocturne_gtk_host_probe> render
                         -- --layout-cache 2)
                set_tests_properties(gtk_host_render_small_cache PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
                # And with a cache of one: every glyph evicts the one before it.
                add_test(NAME gtk_host_render_cache_one COMMAND "${Python3_EXECUTABLE}" -I
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/gtk_host.py" $<TARGET_FILE:nocturne_gtk_host_probe> render
                         -- --layout-cache 1)
                set_tests_properties(gtk_host_render_cache_one PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
            endif()
            find_program(NOCTURNE_TEST_TMUX tmux)
            if(NOCTURNE_TEST_TMUX)
                add_test(NAME terminal_profiles_tmux COMMAND "${Python3_EXECUTABLE}"
                         "${CMAKE_CURRENT_SOURCE_DIR}/tests/consumer/terminal_profile.py"
                         $<TARGET_FILE:nocturne_terminal_profile> "${NOCTURNE_TEST_TMUX}")
            endif()
        endif()
    endif()
endif()
if(BUILD_TESTING)
    # The vocabulary test reads every public header of the libraries built.
    set(nocturne_header_directory "${CMAKE_CURRENT_SOURCE_DIR}/include/nocturne")
    file(GLOB nocturne_vocabulary_headers RELATIVE "${nocturne_header_directory}"
         "${nocturne_header_directory}/*.h")
    set(nocturne_vocabulary_skip posix_host.h windows_host.h web_host.h gtk_host.h)
    if(NOT TARGET nocturne_graph)
        list(APPEND nocturne_vocabulary_skip graph.h scene_graph.h)
    endif()
    if(NOT TARGET nocturne_spatial)
        list(APPEND nocturne_vocabulary_skip spatial.h spatial_mesh.h spatial_surface.h model_view.h camera_rig.h backdrop.h
             layer_raster.h spatial_ribbon.h graph_spatial.h layer_view.h scene_spatial.h window_background_warp.h
             weather.h sky.h stage_background.h)
    endif()
    if(NOT TARGET nocturne_simulation)
        list(APPEND nocturne_vocabulary_skip simulation.h simulation_view.h scene_simulation.h)
    endif()
    list(REMOVE_ITEM nocturne_vocabulary_headers ${nocturne_vocabulary_skip})
    add_executable(nocturne_scene_vocabulary tests/consumer/scene_vocabulary.c)
    target_link_libraries(nocturne_scene_vocabulary PRIVATE Nocturne::nocturne)
    foreach(library IN ITEMS graph spatial simulation)
        if(TARGET nocturne_${library} AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/include/nocturne/scene_${library}.h)
            target_link_libraries(nocturne_scene_vocabulary PRIVATE Nocturne::${library})
            string(TOUPPER ${library} upper)
            target_compile_definitions(nocturne_scene_vocabulary PRIVATE NOCTURNE_TEST_${upper})
        endif()
    endforeach()
    add_test(NAME scene_vocabulary COMMAND nocturne_scene_vocabulary ${nocturne_vocabulary_headers}
             WORKING_DIRECTORY "${nocturne_header_directory}")

    # Every public header in one C99 translation unit and one C++11
    # translation unit, warning-free, and no name declared by two headers.
    file(GLOB nocturne_public_headers CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}/include/nocturne
         ${CMAKE_CURRENT_SOURCE_DIR}/include/nocturne/*.h)
    set(nocturne_public_includes "")
    foreach(header IN LISTS nocturne_public_headers)
        string(APPEND nocturne_public_includes "#include <nocturne/${header}>\n")
    endforeach()
    file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/public_headers.c
         CONTENT "${nocturne_public_includes}int main(void) { return 0; }\n")
    add_executable(nocturne_public_headers_c ${CMAKE_CURRENT_BINARY_DIR}/public_headers.c)
    set_target_properties(nocturne_public_headers_c PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    target_include_directories(nocturne_public_headers_c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    add_test(NAME public_headers_c COMMAND nocturne_public_headers_c)
    include(CheckLanguage)
    check_language(CXX)
    if(CMAKE_CXX_COMPILER)
        enable_language(CXX)
        file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/public_headers.cpp
             CONTENT "${nocturne_public_includes}int main() { return 0; }\n")
        add_executable(nocturne_public_headers_cpp ${CMAKE_CURRENT_BINARY_DIR}/public_headers.cpp)
        set_target_properties(nocturne_public_headers_cpp PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED ON
                              CXX_EXTENSIONS OFF)
        target_include_directories(nocturne_public_headers_cpp PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        add_test(NAME public_headers_cpp COMMAND nocturne_public_headers_cpp)
    endif()
    if(NOT MSVC)
        target_compile_options(nocturne_public_headers_c PRIVATE -Wall -Wextra -Wpedantic -Werror)
        if(TARGET nocturne_public_headers_cpp)
            target_compile_options(nocturne_public_headers_cpp PRIVATE -Wall -Wextra -Wpedantic -Werror)
        endif()
    endif()
    add_executable(nocturne_public_names tests/consumer/public_names.c)
    set_target_properties(nocturne_public_names PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
    add_test(NAME public_names COMMAND nocturne_public_names ${CMAKE_CURRENT_SOURCE_DIR}/include/nocturne
             ${nocturne_public_headers})
endif()

if(NOCTURNE_BUILD_EXAMPLES)
    add_executable(nocturne_motion examples/motion.c)
    target_link_libraries(nocturne_motion PRIVATE Nocturne::nocturne)
endif()

install(TARGETS nocturne EXPORT NocturneTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
        PATTERN "posix_host.h" EXCLUDE
        PATTERN "web_host.h" EXCLUDE
        PATTERN "gtk_host.h" EXCLUDE
        PATTERN "windows_host.h" EXCLUDE
        PATTERN "graph.h" EXCLUDE
        PATTERN "scene_graph.h" EXCLUDE
        PATTERN "spatial.h" EXCLUDE
        PATTERN "spatial_mesh.h" EXCLUDE
        PATTERN "model_view.h" EXCLUDE
        PATTERN "graph_spatial.h" EXCLUDE
        PATTERN "spatial_surface.h" EXCLUDE
        PATTERN "camera_rig.h" EXCLUDE
        PATTERN "backdrop.h" EXCLUDE
        PATTERN "layer_raster.h" EXCLUDE
        PATTERN "spatial_ribbon.h" EXCLUDE
        PATTERN "layer_view.h" EXCLUDE
        PATTERN "scene_spatial.h" EXCLUDE
        PATTERN "window_background_warp.h" EXCLUDE
        PATTERN "weather.h" EXCLUDE
        PATTERN "sky.h" EXCLUDE
        PATTERN "stage_background.h" EXCLUDE
        PATTERN "scene_simulation.h" EXCLUDE
        PATTERN "simulation_view.h" EXCLUDE
        PATTERN "simulation.h" EXCLUDE)
install(EXPORT NocturneTargets NAMESPACE Nocturne:: DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
configure_package_config_file(cmake/NocturneConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/NocturneConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/NocturneConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/NocturneConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/NocturneConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
install(FILES LICENSE NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/nocturne)
# The component packs (docs/PACKS.md), for any host to register.
install(DIRECTORY packs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/nocturne/packs FILES_MATCHING PATTERN "*.json")
# The named palettes (docs/areas/assets.md), for any host to decode.
install(DIRECTORY palettes/ DESTINATION ${CMAKE_INSTALL_DATADIR}/nocturne/palettes FILES_MATCHING PATTERN "*.json")
# The agent skills (skills/README.md), for any agent to load from an installed SDK.
install(DIRECTORY skills/ DESTINATION ${CMAKE_INSTALL_DATADIR}/nocturne/skills USE_SOURCE_PERMISSIONS)
install(FILES unicode/17.0.0/LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/nocturne
        RENAME Unicode-License.txt)
