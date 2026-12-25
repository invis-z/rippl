find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(RIPPL_DEMO_DIR ${CMAKE_CURRENT_BINARY_DIR}/demo)
set(RIPPL_DEMO_FILES ${RIPPL_DEMO_DIR}/library.db ${RIPPL_DEMO_DIR}/covers.bin)
add_custom_command(
    OUTPUT ${RIPPL_DEMO_FILES}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/demo_library.py
        --output ${RIPPL_DEMO_DIR}
    DEPENDS ${PROJECT_SOURCE_DIR}/tools/demo_library.py
        ${PROJECT_SOURCE_DIR}/tools/tide/library.py
        ${PROJECT_SOURCE_DIR}/tools/tide/art.py
    COMMENT "Writing the demo library"
    VERBATIM
)
add_custom_target(rippl_demo_library DEPENDS ${RIPPL_DEMO_FILES})

set(RIPPL_WEB_FACE_PATHS "")
set(RIPPL_WEB_FACE_FILES "")
foreach(face_file ${RIPPL_GLYPH_FACE_FILES})
    get_filename_component(face_name ${face_file} NAME)
    list(APPEND RIPPL_WEB_FACE_PATHS /fonts/${face_name})
    list(APPEND RIPPL_WEB_FACE_FILES "--embed-file=${face_file}@/fonts/${face_name}")
endforeach()
string(REPLACE ";" "|" RIPPL_WEB_FACE_PATHS "${RIPPL_WEB_FACE_PATHS}")

add_executable(rippl_preview
    preview.c
    scene_trace.c
    ${PROJECT_SOURCE_DIR}/platform/sim/sim_glyphs.c
    ${PROJECT_SOURCE_DIR}/tests/app/fake_hal.c
    ${PROJECT_SOURCE_DIR}/tests/library/fixture_library.c
    ${PROJECT_SOURCE_DIR}/tests/library/memory_source.c
)
add_dependencies(rippl_preview rippl_demo_library)
target_include_directories(rippl_preview PRIVATE
    ${PROJECT_SOURCE_DIR}/platform/sim
    ${PROJECT_SOURCE_DIR}/tests/app
    ${PROJECT_SOURCE_DIR}/tests/library
    ${PROJECT_SOURCE_DIR}/src/app
)
set_source_files_properties(${PROJECT_SOURCE_DIR}/platform/sim/sim_glyphs.c PROPERTIES
    COMPILE_DEFINITIONS RIPPL_GLYPH_FACE_PATHS="${RIPPL_WEB_FACE_PATHS}")
set_source_files_properties(${PROJECT_SOURCE_DIR}/tests/library/fixture_library.c PROPERTIES
    COMPILE_DEFINITIONS RIPPL_FIXTURE_DIR="")
target_link_libraries(rippl_preview PRIVATE
    rippl_app rippl_builtin_themes rippl_library_scan rippl_options)
target_link_options(rippl_preview PRIVATE
    --no-entry
    -sMODULARIZE=1
    -sEXPORT_NAME=RipplPreview
    -sSINGLE_FILE=1
    -sENVIRONMENT=web,node
    -sALLOW_MEMORY_GROWTH=1
    -sSTACK_SIZE=1048576
    -sEXPORTED_FUNCTIONS=_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAP32,UTF8ToString
    "--embed-file=${RIPPL_DEMO_DIR}@/demo"
    ${RIPPL_WEB_FACE_FILES}
)
set_target_properties(rippl_preview PROPERTIES
    SUFFIX .js
    LINK_DEPENDS "${RIPPL_DEMO_FILES};${RIPPL_GLYPH_FACE_FILES}")

set(RIPPL_TIDE_WEB_DIR ${CMAKE_BINARY_DIR}/tide-web)
file(GLOB RIPPL_PACKER_FILES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/assets/themes/*.toml
    ${PROJECT_SOURCE_DIR}/assets/themes/*.scene
    ${PROJECT_SOURCE_DIR}/src/ui/include/ui/theme_*.def
    ${PROJECT_SOURCE_DIR}/src/np_faces/include/np_faces/scene_*.def
)
file(GLOB RIPPL_TIDE_WEB_FILES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/tide-web/*.html
    ${PROJECT_SOURCE_DIR}/tide-web/*.css
    ${PROJECT_SOURCE_DIR}/tide-web/*.js
)
list(APPEND RIPPL_TIDE_WEB_FILES
    ${PROJECT_SOURCE_DIR}/third_party/toml-patch/toml-patch.js
    ${PROJECT_SOURCE_DIR}/third_party/music-metadata/music-metadata.js
    ${PROJECT_SOURCE_DIR}/third_party/material-color-utilities/material-color.js
)
add_custom_command(
    OUTPUT ${RIPPL_TIDE_WEB_DIR}/sources.js
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/embed_sources.py
        --root ${PROJECT_SOURCE_DIR} --output ${RIPPL_TIDE_WEB_DIR}/sources.js
        ${RIPPL_PACKER_FILES}
    DEPENDS ${RIPPL_PACKER_FILES} ${PROJECT_SOURCE_DIR}/tools/embed_sources.py
    COMMENT "Embedding the themes and definitions"
    VERBATIM
)
add_custom_command(
    OUTPUT ${RIPPL_TIDE_WEB_DIR}/player_offers.js
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/embed_player_files.py
        --root ${PROJECT_SOURCE_DIR}
        --languages ${CMAKE_BINARY_DIR}/lang/packs
        --themes ${CMAKE_BINARY_DIR}/themes
        --builtin ${RIPPL_BUILTIN_THEMES}
        --output ${RIPPL_TIDE_WEB_DIR}/player_offers.js
    DEPENDS ${RIPPL_LANGUAGE_PACK_FILES} rippl_language_packs rippl_themes
        ${CMAKE_BINARY_DIR}/themes/themes.stamp
        ${PROJECT_SOURCE_DIR}/tools/embed_player_files.py
        ${PROJECT_SOURCE_DIR}/assets/lang/theme_names.json
    COMMENT "Embedding the languages and themes"
    VERBATIM
)
add_custom_command(
    OUTPUT ${RIPPL_TIDE_WEB_DIR}/index.html
    COMMAND ${CMAKE_COMMAND} -E copy ${RIPPL_TIDE_WEB_FILES} $<TARGET_FILE:rippl_preview>
        ${RIPPL_TIDE_WEB_DIR}
    DEPENDS ${RIPPL_TIDE_WEB_FILES} ${RIPPL_TIDE_WEB_DIR}/sources.js
        ${RIPPL_TIDE_WEB_DIR}/player_offers.js rippl_preview
    COMMENT "Building Tide for the web"
    VERBATIM
)
add_custom_target(rippl_tide_web ALL DEPENDS ${RIPPL_TIDE_WEB_DIR}/index.html)

set(RIPPL_LOAD_TEST_DIR ${CMAKE_BINARY_DIR}/load-test)
file(GLOB RIPPL_LOAD_TEST_FILES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/load-test/*.html
    ${PROJECT_SOURCE_DIR}/load-test/*.js
)
list(APPEND RIPPL_LOAD_TEST_FILES
    ${PROJECT_SOURCE_DIR}/tide-web/look.js
    ${PROJECT_SOURCE_DIR}/tide-web/player_link.js
    ${PROJECT_SOURCE_DIR}/tide-web/style.css
)
add_custom_command(
    OUTPUT ${RIPPL_LOAD_TEST_DIR}/index.html
    COMMAND ${CMAKE_COMMAND} -E make_directory ${RIPPL_LOAD_TEST_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy ${RIPPL_LOAD_TEST_FILES} ${RIPPL_LOAD_TEST_DIR}
    DEPENDS ${RIPPL_LOAD_TEST_FILES}
    COMMENT "Building the load test page"
    VERBATIM
)
add_custom_target(rippl_load_test ALL DEPENDS ${RIPPL_LOAD_TEST_DIR}/index.html)

add_executable(rippl_channel_test
    channel_test.c
    ${PROJECT_SOURCE_DIR}/platform/device/logic/usb_channel.c
    ${PROJECT_SOURCE_DIR}/src/app/internal_files.c
)
target_include_directories(rippl_channel_test PRIVATE
    ${PROJECT_SOURCE_DIR}/platform/device/logic/include
    ${PROJECT_SOURCE_DIR}/src/app
)
target_link_libraries(rippl_channel_test PRIVATE rippl_core rippl_hal rippl_options)
target_link_options(rippl_channel_test PRIVATE
    --no-entry
    -sMODULARIZE=1
    -sSINGLE_FILE=1
    -sENVIRONMENT=node
    -sALLOW_MEMORY_GROWTH=1
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,UTF8ToString
)

find_program(RIPPL_NODE node REQUIRED)
file(GLOB RIPPL_TIDE_WEB_TESTS CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/tide-web/test_*.mjs)
add_test(NAME test_tide_web COMMAND ${RIPPL_NODE} --test ${RIPPL_TIDE_WEB_TESTS})
set_tests_properties(test_tide_web PROPERTIES
    ENVIRONMENT "RIPPL_PREVIEW_JS=$<TARGET_FILE:rippl_preview>;RIPPL_CHANNEL_JS=$<TARGET_FILE:rippl_channel_test>;RIPPL_THEMES=${CMAKE_BINARY_DIR}/themes;RIPPL_PYTHON=${Python3_EXECUTABLE}")
add_test(NAME test_load_test
    COMMAND ${RIPPL_NODE} --test ${PROJECT_SOURCE_DIR}/load-test/test_load_test.mjs)
set_tests_properties(test_load_test PROPERTIES
    ENVIRONMENT "RIPPL_CHANNEL_JS=$<TARGET_FILE:rippl_channel_test>")
