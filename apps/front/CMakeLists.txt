# The front: the wordmark and running exhibits a visitor meets first, in a
# terminal or as the top of the web page. In a terminal two exhibits run in
# this program. A page runs them beside it, each as nocturne-play, so the
# page's module has none in it and is quick to arrive.
if(NK_WEB_PAGE)
    add_executable(nocturne-front main.c page.c)
    target_link_libraries(nocturne-front PRIVATE nocturne_kit)
else()
    add_executable(nocturne-front main.c wall.c)
    target_link_libraries(nocturne-front PRIVATE nocturne_exhibits)
endif()
nocturne_app_program(nocturne-front)
if(NOT NK_WEB_PAGE AND Python3_Interpreter_FOUND)
    add_test(NAME front_featured
             COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/test/run.py --front $<TARGET_FILE:nocturne-front>)
    set_tests_properties(front_featured PROPERTIES TIMEOUT 1200)
endif()
