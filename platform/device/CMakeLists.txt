set(CMAKE_C_STANDARD_LIBRARIES "-lc_nano ${CMAKE_C_STANDARD_LIBRARIES}")

add_executable(rippl_device
    board/audio.c
    board/bluetooth.c
    board/clock.c
    board/clock_switch.c
    board/core1.c
    board/cru.c
    board/dac.c
    board/dmac.c
    board/display.c
    board/emmc.c
    board/glyphs.c
    board/gpio.c
    board/jack.c
    board/high_ram.c
    board/i2c.c
    board/language.c
    board/input.c
    board/main.c
    board/mmc.c
    board/overlay.c
    board/panic.c
    board/power.c
    board/rtc.c
    board/sd.c
    board/stack.c
    board/start_info.c
    board/watchdog.c
    board/startup.c
    board/storage.c
    board/system.c
    board/usb.c
    board/usb_shared.c
)
set(RIPPL_CORE1_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1.ld)
add_executable(rippl_core1
    core1/main.c
    core1/startup.c
)
set_target_properties(rippl_core1 PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_CORE1_LINKER_SCRIPT}
)
target_include_directories(rippl_core1 PRIVATE board)
target_link_libraries(rippl_core1 PRIVATE rippl_codec_plain rippl_device_logic_plain rippl_options)
target_link_options(rippl_core1 PRIVATE
    -fno-lto
    -T${RIPPL_CORE1_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_core1.map
)
add_executable(rippl_core1_mp3
    core1/mp3_main.c
    core1/startup.c
    core1/no_heap.c
)
set(RIPPL_CORE1_MP3_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1_mp3.ld)
set_target_properties(rippl_core1_mp3 PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_CORE1_MP3_LINKER_SCRIPT}
)
target_include_directories(rippl_core1_mp3 PRIVATE board)
target_link_libraries(rippl_core1_mp3 PRIVATE rippl_device_logic_plain rippl_libmad rippl_options gcc)
target_link_options(rippl_core1_mp3 PRIVATE
    -fno-lto
    -T${RIPPL_CORE1_MP3_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_core1_mp3.map
)
set(RIPPL_CORE1_MP3_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1_mp3.bin)
add_custom_command(
    OUTPUT ${RIPPL_CORE1_MP3_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:rippl_core1_mp3> core1_mp3.bin
    DEPENDS rippl_core1_mp3
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)
add_executable(rippl_core1_aac
    core1/aac_main.c
    core1/startup.c
)
set(RIPPL_CORE1_AAC_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1_aac.ld)
set_target_properties(rippl_core1_aac PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_CORE1_AAC_LINKER_SCRIPT}
)
target_include_directories(rippl_core1_aac PRIVATE board)
target_link_libraries(rippl_core1_aac PRIVATE rippl_device_logic_plain rippl_faad2 rippl_options gcc)
target_link_options(rippl_core1_aac PRIVATE
    -fno-lto
    -T${RIPPL_CORE1_AAC_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_core1_aac.map
)
set(RIPPL_CORE1_AAC_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1_aac.bin)
add_custom_command(
    OUTPUT ${RIPPL_CORE1_AAC_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:rippl_core1_aac> core1_aac.bin
    DEPENDS rippl_core1_aac
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)
add_executable(rippl_core1_opus
    core1/opus_main.c
    core1/startup.c
    core1/no_heap.c
)
set(RIPPL_CORE1_OPUS_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1_opus.ld)
set_target_properties(rippl_core1_opus PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_CORE1_OPUS_LINKER_SCRIPT}
)
target_include_directories(rippl_core1_opus PRIVATE board)
target_link_libraries(rippl_core1_opus PRIVATE rippl_device_logic_plain rippl_opus rippl_options gcc)
target_link_options(rippl_core1_opus PRIVATE
    -fno-lto
    -T${RIPPL_CORE1_OPUS_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_core1_opus.map
)
set(RIPPL_CORE1_OPUS_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1_opus.bin)
add_custom_command(
    OUTPUT ${RIPPL_CORE1_OPUS_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary -j .text $<TARGET_FILE:rippl_core1_opus> core1_opus.bin
    DEPENDS rippl_core1_opus
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)
add_executable(rippl_core1_fit
    core1/fit_main.c
    core1/startup.c
    ${PROJECT_SOURCE_DIR}/src/dsp/equalizer_fit.c
    ${PROJECT_SOURCE_DIR}/src/dsp/equalizer_band.c
)
set(RIPPL_CORE1_FIT_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/core1/core1_fit.ld)
set_target_properties(rippl_core1_fit PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_CORE1_FIT_LINKER_SCRIPT}
)
target_include_directories(rippl_core1_fit PRIVATE
    board
    ${PROJECT_SOURCE_DIR}/src/dsp
    $<TARGET_PROPERTY:rippl_dsp,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_device_logic_plain,INTERFACE_INCLUDE_DIRECTORIES>
)
target_compile_options(rippl_core1_fit PRIVATE -O2)
target_link_libraries(rippl_core1_fit PRIVATE rippl_options gcc)
target_link_options(rippl_core1_fit PRIVATE
    -fno-lto
    -T${RIPPL_CORE1_FIT_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_core1_fit.map
)
set(RIPPL_CORE1_FIT_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1_fit.bin)
add_custom_command(
    OUTPUT ${RIPPL_CORE1_FIT_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:rippl_core1_fit> core1_fit.bin
    DEPENDS rippl_core1_fit
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)
set(RIPPL_CORE1_BINARY ${CMAKE_CURRENT_BINARY_DIR}/core1.bin)
add_custom_command(
    OUTPUT ${RIPPL_CORE1_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:rippl_core1> core1.bin
    DEPENDS rippl_core1
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    VERBATIM
)

set(RIPPL_OVERLAY_IMPORTS
    EQUALIZER_FITS_FOLDER
    app
    app_change_setting
    app_dac_keys_start
    app_dac_keys_stop
    app_dac_next_key
    app_reload_internal_files
    app_remember_dac_volume
    app_set_clock
    app_show_dac
    app_show_notice
    app_show_now_playing
    app_show_usb_notice
    app_wake
    board_audio_stream_attenuation
    board_audio_stream_close
    board_audio_stream_open
    board_audio_stream_pause
    board_audio_stream_play
    board_audio_stream_position
    board_audio_stream_ring
    board_audio_volume_level
    board_card_present
    board_channel_data
    board_delay_ms
    board_display_service
    board_restart
    board_usb_interrupt_attach
    board_wait_for_key
    bookmark_record_decode
    EQUALIZER_MAP_PATH
    FONT_INTER_SEMIBOLD_48
    FONT_MONO_12
    bookmark_shard_path
    bookmark_write_slot
    canvas_fill_rect
    covers_open
    crc32_ieee
    crc32_update
    emmc_read
    emmc_start
    emmc_volume_read
    emmc_volume_trim
    emmc_volume_write
    emmc_write
    equalizer_curve_fittable
    equalizer_curve_key
    equalizer_files_next
    equalizer_files_open
    equalizer_fit_file_size
    equalizer_fits_open_slot
    equalizer_fits_slot_path
    equalizer_map_clear
    equalizer_map_put
    equalizer_map_seal
    equalizer_store_apply
    equalizer_store_file_curve
    equalizer_store_select_file
    fat_mount
    fat_open
    fat_read
    folder_roles_for_name
    folder_roles_key
    font_line_height
    frame_overlay_background
    hal_audio_service
    hal_audio_set_volume
    hal_audio_set_wide_equalizer
    hal_audio_stats
    hal_audio_status
    hal_clock_microseconds
    hal_clock_milliseconds
    hal_dir_close
    hal_dir_next
    hal_dir_open
    hal_display_set_power
    hal_file_close
    hal_file_grow
    hal_file_open
    hal_file_read
    hal_file_reserve
    hal_file_write
    hal_file_write_at
    hal_input_next_transition
    hal_power_battery
    hal_system_borrow_listing
    hal_system_clock_mhz
    hal_system_fit_poll
    hal_system_fit_start
    hal_system_keep_alive
    hal_system_version
    hash64_update
    hash_update
    header_draw
    i18n_format
    i18n_text
    image_crc_update
    label_centered_area
    label_draw
    library_album_key
    library_count
    library_open
    library_path_id
    library_read_album
    library_read_string
    library_read_track
    library_track_id
    memmove
    music_fingerprint_counts
    player_play_folder
    player_status
    player_toggle_pause
    sd_health
    sd_prepare
    sd_read
    sd_sector_count
    sd_write
    segment_store_path
    segment_store_read
    segment_store_read_sector
    spoken_kind_of
    storage_reset
    string_builder_append
    string_builder_append_char
    string_builder_append_unsigned
    string_builder_make
    rippl_log_debug
    text_draw
    text_width
    theme_content_area
    theme_is_portrait
    usb_power_down
    usb_power_up
    usb_silence_audio
    usb_vbus_present
    utf8_next
)
set(RIPPL_DEVICE_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/board/rippl_device.ld)
set_target_properties(rippl_device PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_DEVICE_LINKER_SCRIPT}
)
set_source_files_properties(board/startup.c PROPERTIES
    COMPILE_OPTIONS "-fno-builtin;-fno-tree-loop-distribute-patterns;-fno-lto"
)
if(CMAKE_CROSSCOMPILING)
    set_source_files_properties(
        board/audio.c
        board/bluetooth.c
        board/clock_switch.c
        board/core1.c
        board/dac.c
        board/dmac.c
        board/emmc.c
        board/glyphs.c
        board/high_ram.c
        board/i2c.c
        board/input.c
        board/jack.c
        board/language.c
        board/main.c
        board/overlay.c
        board/panic.c
        board/power.c
        board/rtc.c
        board/sd.c
        board/stack.c
        board/start_info.c
        board/storage.c
        board/system.c
        board/usb.c
        board/usb_dac_device.c
        board/usb_dac_session.c
        board/usb_shared.c
        board/usb_channel_device.c
        board/usb_session.c
        board/usb_stack.c
        PROPERTIES COMPILE_OPTIONS -Os
    )
endif()
target_link_libraries(rippl_device PRIVATE rippl_app rippl_device_logic rippl_options rippl_lto)
list(TRANSFORM RIPPL_OVERLAY_IMPORTS PREPEND "-Wl,--require-defined=" OUTPUT_VARIABLE
    RIPPL_OVERLAY_IMPORT_OPTIONS)
target_link_options(rippl_device PRIVATE
    -flto -flto-partition=one
    ${RIPPL_OVERLAY_IMPORT_OPTIONS}
    -T${RIPPL_DEVICE_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_device.map
)

set(RIPPL_OVERLAY_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/overlay.ld)
add_executable(rippl_rescan_overlay overlay/rescan_overlay.c)
set_target_properties(rippl_rescan_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${RIPPL_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:rippl_device>"
)
add_dependencies(rippl_rescan_overlay rippl_device)
target_link_libraries(rippl_rescan_overlay PRIVATE rippl_library_scan rippl_options gcc)
target_link_options(rippl_rescan_overlay PRIVATE
    -fno-lto
    -T${RIPPL_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:rippl_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_rescan_overlay.map
)

add_executable(rippl_fit_overlay
    overlay/fit_overlay.c
    ${PROJECT_SOURCE_DIR}/src/app/equalizer_fits_refresh.c
    ${PROJECT_SOURCE_DIR}/src/sound/equalizer_fit_file_write.c
    ${PROJECT_SOURCE_DIR}/src/dsp/equalizer_fit.c
    ${PROJECT_SOURCE_DIR}/src/dsp/equalizer_band.c
)
set_target_properties(rippl_fit_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${RIPPL_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:rippl_device>"
)
add_dependencies(rippl_fit_overlay rippl_device)
target_include_directories(rippl_fit_overlay PRIVATE
    ${PROJECT_SOURCE_DIR}/src/app
    ${PROJECT_SOURCE_DIR}/src/dsp
    $<TARGET_PROPERTY:rippl_app,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_sound,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_dsp,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_core,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_settings,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_library,INTERFACE_INCLUDE_DIRECTORIES>
)
target_compile_options(rippl_fit_overlay PRIVATE -Os)
target_link_libraries(rippl_fit_overlay PRIVATE rippl_options gcc)
target_link_options(rippl_fit_overlay PRIVATE
    -fno-lto
    -T${RIPPL_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:rippl_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_fit_overlay.map
)

set(RIPPL_TINYUSB_DIR ${PROJECT_SOURCE_DIR}/third_party/tinyusb/src)
function(rippl_add_tinyusb name)
    add_library(${name} STATIC
        ${RIPPL_TINYUSB_DIR}/tusb.c
        ${RIPPL_TINYUSB_DIR}/common/tusb_fifo.c
        ${RIPPL_TINYUSB_DIR}/device/usbd.c
        ${RIPPL_TINYUSB_DIR}/class/vendor/vendor_device.c
        ${CMAKE_CURRENT_SOURCE_DIR}/board/usb_dwc2.c
        ${ARGN}
    )
    target_include_directories(${name} SYSTEM
        PUBLIC ${RIPPL_TINYUSB_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/board
    )
    target_compile_definitions(${name} PRIVATE DWC2_PORT_HEADER="usb_dwc2_port.h")
    target_compile_options(${name} PRIVATE -w -Os -ffunction-sections -fdata-sections)
endfunction()
rippl_add_tinyusb(rippl_tinyusb
    ${RIPPL_TINYUSB_DIR}/class/msc/msc_device.c
    ${RIPPL_TINYUSB_DIR}/class/audio/audio_device.c
    ${RIPPL_TINYUSB_DIR}/class/hid/hid_device.c
)
rippl_add_tinyusb(rippl_tinyusb_channel)
target_compile_definitions(rippl_tinyusb_channel PUBLIC RIPPL_USB_CHANNEL_ONLY)
target_compile_options(rippl_tinyusb_channel PUBLIC -flto)

add_executable(rippl_usb_overlay
    overlay/usb_overlay.c
    board/usb_channel_device.c
    board/usb_dac_device.c
    board/usb_dac_session.c
    board/usb_session.c
    board/usb_stack.c
    board/usb_storage_device.c
    ${PROJECT_SOURCE_DIR}/src/app/dac_screen.c
)
set_target_properties(rippl_usb_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${RIPPL_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:rippl_device>"
)
add_dependencies(rippl_usb_overlay rippl_device)
target_include_directories(rippl_usb_overlay PRIVATE
    board
    ${PROJECT_SOURCE_DIR}/src/app
    $<TARGET_PROPERTY:rippl_app,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_ui,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_fonts,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_gfx,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_settings,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_playback,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_library,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(rippl_usb_overlay PRIVATE rippl_device_logic_plain rippl_tinyusb rippl_options gcc)
target_link_options(rippl_usb_overlay PRIVATE
    -fno-lto
    -T${RIPPL_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:rippl_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_usb_overlay.map
)

set(RIPPL_CHANNEL_DATA_BYTES 4608)
set_property(SOURCE board/overlay.c APPEND PROPERTY COMPILE_DEFINITIONS
    RIPPL_CHANNEL_DATA_BYTES=${RIPPL_CHANNEL_DATA_BYTES})
set(RIPPL_CHANNEL_OVERLAY_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/overlay/channel_overlay.ld)
add_executable(rippl_channel_overlay
    overlay/channel_overlay.c
    ${PROJECT_SOURCE_DIR}/src/app/app_load_test.c
    board/usb_channel_device.c
    board/usb_stack.c
)
set_target_properties(rippl_channel_overlay PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS "${RIPPL_CHANNEL_OVERLAY_LINKER_SCRIPT};$<TARGET_FILE:rippl_device>"
)
add_dependencies(rippl_channel_overlay rippl_device)
target_include_directories(rippl_channel_overlay PRIVATE
    board
    ${PROJECT_SOURCE_DIR}/src/app
    $<TARGET_PROPERTY:rippl_app,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(rippl_channel_overlay PRIVATE
    rippl_device_logic_plain rippl_tinyusb_channel rippl_options gcc)
target_link_options(rippl_channel_overlay PRIVATE
    -flto -Os -Wl,-u,CHANNEL_OVERLAY_ENTRY
    -Wl,--defsym=CHANNEL_DATA_BYTES=${RIPPL_CHANNEL_DATA_BYTES}
    -T${RIPPL_CHANNEL_OVERLAY_LINKER_SCRIPT}
    -Wl,--just-symbols=$<TARGET_FILE:rippl_device>
    -Wl,--allow-multiple-definition
    -Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/rippl_channel_overlay.map
)

set(RIPPL_ASSETS_LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/assets/assets.ld)
add_executable(rippl_assets ${PROJECT_SOURCE_DIR}/src/ui/rippl_logo_data.c)
set_target_properties(rippl_assets PROPERTIES
    SUFFIX .elf
    LINK_DEPENDS ${RIPPL_ASSETS_LINKER_SCRIPT}
)
target_include_directories(rippl_assets PRIVATE
    ${PROJECT_SOURCE_DIR}/src/ui
    $<TARGET_PROPERTY:rippl_ui,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_gfx,INTERFACE_INCLUDE_DIRECTORIES>
    $<TARGET_PROPERTY:rippl_core,INTERFACE_INCLUDE_DIRECTORIES>
)
target_link_libraries(rippl_assets PRIVATE rippl_options)
target_link_options(rippl_assets PRIVATE -fno-lto -T${RIPPL_ASSETS_LINKER_SCRIPT})
set(RIPPL_ASSETS_BINARY ${CMAKE_CURRENT_BINARY_DIR}/rippl_assets.bin)
add_custom_command(
    OUTPUT ${RIPPL_ASSETS_BINARY}
    COMMAND ${CMAKE_OBJCOPY} -O binary -j .assets $<TARGET_FILE:rippl_assets> ${RIPPL_ASSETS_BINARY}
    DEPENDS rippl_assets
    VERBATIM
)
add_custom_target(rippl_assets_bin DEPENDS ${RIPPL_ASSETS_BINARY})

set(RIPPL_FIRMWARE_VERSION "0.12.0" CACHE STRING "major.minor.patch written to the image")
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(RIPPL_DEVICE_IMAGE ${CMAKE_BINARY_DIR}/rippl.rbfw)
set(RIPPL_DEVICE_UF2 ${CMAKE_BINARY_DIR}/RIPPL.UF2)
set(RIPPL_GLYPH_FACE_ARGUMENTS "")
list(LENGTH RIPPL_GLYPH_FACE_FILES RIPPL_GLYPH_FACE_COUNT)
list(LENGTH RIPPL_BUILTIN_LANGUAGE_PACK_FILES RIPPL_BUILTIN_LANGUAGE_COUNT)
set_property(SOURCE board/glyphs.c APPEND PROPERTY COMPILE_DEFINITIONS
    RIPPL_GLYPH_FACE_COUNT=${RIPPL_GLYPH_FACE_COUNT}
    RIPPL_BUILTIN_LANGUAGE_COUNT=${RIPPL_BUILTIN_LANGUAGE_COUNT})
foreach(face_file ${RIPPL_GLYPH_FACE_FILES} ${RIPPL_BUILTIN_LANGUAGE_PACK_FILES} ${RIPPL_BUILTIN_THEME_FILES})
    list(APPEND RIPPL_GLYPH_FACE_ARGUMENTS --glyph-face ${face_file})
endforeach()
set(RIPPL_IMAGE_ARGUMENTS
    --version ${RIPPL_FIRMWARE_VERSION}
    --elf $<TARGET_FILE:rippl_device>
    --overlay $<TARGET_FILE:rippl_rescan_overlay>
    --usb-overlay $<TARGET_FILE:rippl_usb_overlay>
    --fit-overlay $<TARGET_FILE:rippl_fit_overlay>
    --channel-overlay $<TARGET_FILE:rippl_channel_overlay>
    --assets ${RIPPL_ASSETS_BINARY}
    --core1-mp3 ${RIPPL_CORE1_MP3_BINARY}
    --core1-flac ${RIPPL_CORE1_BINARY}
    --core1-aac ${RIPPL_CORE1_AAC_BINARY}
    --core1-opus ${RIPPL_CORE1_OPUS_BINARY}
    --core1-fit ${RIPPL_CORE1_FIT_BINARY}
)
set(RIPPL_IMAGE_DEPENDS rippl_device rippl_rescan_overlay rippl_usb_overlay rippl_fit_overlay rippl_channel_overlay rippl_assets_bin rippl_language_packs rippl_theme_packs
    ${RIPPL_CORE1_FIT_BINARY} ${RIPPL_CORE1_MP3_BINARY} ${RIPPL_CORE1_BINARY}
    ${RIPPL_CORE1_AAC_BINARY} ${RIPPL_CORE1_OPUS_BINARY}
    ${PROJECT_SOURCE_DIR}/tools/make_image.py
)

add_custom_target(rippl_device_image ALL
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/make_image.py
        ${RIPPL_IMAGE_ARGUMENTS}
        ${RIPPL_GLYPH_FACE_ARGUMENTS}
        --output ${RIPPL_DEVICE_IMAGE}
        --uf2 ${RIPPL_DEVICE_UF2}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/size_report.py
        --build ${CMAKE_BINARY_DIR} --summary --nm ${CMAKE_NM}
    BYPRODUCTS ${RIPPL_DEVICE_IMAGE} ${RIPPL_DEVICE_UF2}
    DEPENDS ${RIPPL_IMAGE_DEPENDS}
    VERBATIM
)

add_custom_target(rippl_size_report
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/size_report.py
        --build ${CMAKE_BINARY_DIR} --nm ${CMAKE_NM}
    DEPENDS rippl_device rippl_rescan_overlay rippl_usb_overlay rippl_fit_overlay rippl_channel_overlay
    VERBATIM
    USES_TERMINAL
)
