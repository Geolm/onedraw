add_executable(odscene
    ./odscene.c
    ./scene_table.c
    ./json_scene.c
    ../lib/onedraw.cpp
)

target_include_directories(odscene PRIVATE ../third_party)

if(TARGET build_lib)
    add_dependencies(odscene build_lib)
endif()

target_link_libraries(odscene
    "-framework Metal"
    "-framework Foundation"
)
