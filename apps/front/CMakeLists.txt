# The front: the wordmark and running exhibits a visitor meets first, in a
# terminal or as the top of the web page.
add_executable(nocturne-front main.c)
target_link_libraries(nocturne-front PRIVATE nocturne_exhibits)
nocturne_app_program(nocturne-front)
