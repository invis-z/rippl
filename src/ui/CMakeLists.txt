add_library(rippl_ui STATIC
    backdrop.c
    box.c
    choice_screen.c
    cover_flow.c
    fade.c
    slide.c
    header.c
    icons.c
    label.c
    list_navigation.c
    list_view.c
    marquee.c
    menu_screen.c
    message_screen.c
    navigation.c
    rippl_logo.c
    screen.c
    screen_stack.c
    status_bar.c
    text_wrap.c
    theme.c
    theme_package.c
    toast.c
)
if(NOT CMAKE_CROSSCOMPILING)
    target_sources(rippl_ui PRIVATE rippl_logo_data.c)
else()
    target_compile_definitions(rippl_ui PUBLIC RIPPL_EXTERNAL_ASSETS)
endif()
target_include_directories(rippl_ui PUBLIC include)
target_link_libraries(rippl_ui
    PUBLIC rippl_core rippl_gfx
    PRIVATE rippl_options rippl_compact rippl_lto
)
if(CMAKE_CROSSCOMPILING)
    set_source_files_properties(theme.c cover_flow.c PROPERTIES COMPILE_DEFINITIONS RIPPL_RESIDENT_TABLES)
endif()
