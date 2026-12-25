add_library(rippl_app STATIC
    app.c
    app_usb.c
    app_channel.c
    app_clock.c
    app_draw.c
    app_library.c
    app_load_test.c
    app_notice.c
    app_power.c
    app_theme.c
    card_files.c
    clock_store.c
    app_screens.c
    bluetooth_link.c
    browse_screen.c
    cover_cache.c
    default_settings.c
    default_theme.c
    diagnostics_values.c
    diagnostics_rows.c
    diagnostics_menu.c
    equalizer_files.c
    equalizer_fits.c
    equalizer_fits_refresh.c
    equalizer_store.c
    frame_overlay.c
    home_art.c
    internal_files.c
    language_files.c
    library_rescan.c
    music_check.c
    library_store.c
    player.c
    rippl_log.c
    settings_screens.c
    settings_store.c
    theme_assets.c
    theme_store.c
    spoken_store.c
    screens/bluetooth_screen.c
    screens/charge_screen.c
    screens/cover_flow_screen.c
    screens/date_time_screen.c
    screens/equalizer_screen.c
    screens/folders_screen.c
    screens/live_folders_screen.c
    screens/now_playing_screen.c
    screens/up_next_screen.c
    screens/test_pattern_screen.c
)
if(NOT RIPPL_TARGET_DEVICE)
    target_sources(rippl_app PRIVATE dac_screen.c)
endif()
target_include_directories(rippl_app PUBLIC include PRIVATE .)
if(RIPPL_TARGET_DEVICE)
    target_compile_definitions(rippl_app PRIVATE RIPPL_DEVICE_SECTIONS)
endif()
target_link_libraries(rippl_app
    PUBLIC rippl_core rippl_gfx rippl_ui rippl_fonts rippl_library rippl_playback rippl_np_faces rippl_settings rippl_sound rippl_hal
    PRIVATE rippl_options rippl_compact rippl_lto
)
