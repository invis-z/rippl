add_library(rippl_sound STATIC equalizer_fit_file.c equalizer_fit_file_write.c equalizer_text.c)
target_include_directories(rippl_sound PUBLIC include)
target_link_libraries(rippl_sound
    PUBLIC rippl_core rippl_dsp
    PRIVATE rippl_options rippl_compact rippl_lto
)
