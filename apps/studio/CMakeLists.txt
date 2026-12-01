add_executable(nocturne-studio main.c studio.c stage.c form.c layers.c library.c timeline.c codegen.c project.c vocab.c sj.c resources.c colors.c relations.c packs.c examples.c)
target_link_libraries(nocturne-studio PRIVATE nocturne_kit nocturne_exhibits Nocturne::graph Nocturne::simulation)
nocturne_app_program(nocturne-studio)
if(NK_WEB_PAGE)
    target_compile_definitions(nocturne-studio PRIVATE NK_WEB_PAGE)
endif()
# The one-header runtime that C exports carry with them.
nocturne_embed(nocturne-studio embedded_nocturne_app_h ${CMAKE_CURRENT_SOURCE_DIR}/../players/c/nocturne_app.h)
nocturne_embed(nocturne-studio embedded_nocturne_stock_h ${CMAKE_CURRENT_SOURCE_DIR}/../players/c/nocturne_stock.h)
nocturne_embed(nocturne-studio embedded_nocturne_feed_h ${CMAKE_CURRENT_SOURCE_DIR}/../players/c/nocturne_feed.h)
nocturne_embed(nocturne-studio embedded_starters_json ${CMAKE_CURRENT_SOURCE_DIR}/starters.json)
nocturne_embed(nocturne-studio embedded_samples_json ${CMAKE_CURRENT_SOURCE_DIR}/samples.json)
# The component packs that ship with the SDK (docs/PACKS.md).
foreach(pack operations writing sky windows motion interaction)
    nocturne_embed(nocturne-studio embedded_pack_${pack} ${CMAKE_CURRENT_SOURCE_DIR}/../../packs/${pack}.json)
endforeach()
target_include_directories(nocturne-studio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../players/c)

# Each test is test/NAME.script run in a fresh directory (HOME and
# XDG_DATA_HOME inside it), then checked by test/run.py.
if(NOT NK_WEB_PAGE AND Python3_Interpreter_FOUND)
    set(studio_tests select_cover keyed_select big_screen layout starters every_kind fields editors timeline interaction library demo logs inkin resources readable choices published packs pack_sheet examples gallery_sample)
    foreach(test ${studio_tests})
        add_test(NAME studio_${test}
                 COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test/run.py --studio $<TARGET_FILE:nocturne-studio>
                         --source ${CMAKE_CURRENT_SOURCE_DIR}/test --test ${test})
    endforeach()
    # The six samples, exported, built against the installed SDK and run without a terminal.
    add_test(NAME studio_samples
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test/run.py --studio $<TARGET_FILE:nocturne-studio>
                     --source ${CMAKE_CURRENT_SOURCE_DIR}/test --test samples --prefix "${CMAKE_PREFIX_PATH}")
    set_tests_properties(studio_samples PROPERTIES TIMEOUT 900)
    # A project file from anyone: its name stays inside the comment, the string and the heading it is written into.
    add_test(NAME studio_hostile_name
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test/run.py --studio $<TARGET_FILE:nocturne-studio>
                     --source ${CMAKE_CURRENT_SOURCE_DIR}/test --test hostile_name --prefix "${CMAKE_PREFIX_PATH}")
endif()
