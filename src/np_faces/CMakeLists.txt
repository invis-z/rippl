add_library(rippl_np_faces STATIC
    np_faces.c
    face_shapes.c
    face_text.c
    scene.c
)
target_include_directories(rippl_np_faces PUBLIC include PRIVATE .)
target_link_libraries(rippl_np_faces
    PUBLIC rippl_core rippl_gfx rippl_ui rippl_playback rippl_settings
    PRIVATE rippl_options rippl_compact rippl_lto
)
if(CMAKE_CROSSCOMPILING)
    set_source_files_properties(face_shapes.c scene.c PROPERTIES COMPILE_DEFINITIONS RIPPL_RESIDENT_TABLES)
endif()
