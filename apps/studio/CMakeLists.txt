add_executable(nocturne-studio main.c studio.c stage.c desk.c timeline.c codegen.c project.c vocab.c sj.c)
target_link_libraries(nocturne-studio PRIVATE nocturne_kit Nocturne::graph Nocturne::simulation)
nocturne_app_program(nocturne-studio)
# The one-header runtime that C exports carry with them.
nocturne_embed(nocturne-studio embedded_nocturne_app_h ${CMAKE_CURRENT_SOURCE_DIR}/../players/c/nocturne_app.h)
