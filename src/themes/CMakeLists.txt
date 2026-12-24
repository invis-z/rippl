find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(RIPPL_BUILTIN_THEMES dark light high_contrast CACHE INTERNAL "themes in the firmware")
set(RIPPL_THEME_PACK_DIR ${CMAKE_BINARY_DIR}/themes/packs)
set(RIPPL_BUILTIN_THEME_FILES "")
set(RIPPL_THEME_PACK_SOURCES
    ${PROJECT_SOURCE_DIR}/tools/theme_pack.py
    ${PROJECT_SOURCE_DIR}/tools/scene_compile.py
)
file(GLOB RIPPL_THEME_DEF_FILES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/src/ui/include/ui/theme_*.def
    ${PROJECT_SOURCE_DIR}/src/np_faces/include/np_faces/scene_*.def
)
list(APPEND RIPPL_THEME_PACK_SOURCES ${RIPPL_THEME_DEF_FILES})
foreach(theme ${RIPPL_BUILTIN_THEMES})
    list(APPEND RIPPL_BUILTIN_THEME_FILES ${RIPPL_THEME_PACK_DIR}/${theme}.rippltheme)
    list(APPEND RIPPL_THEME_PACK_SOURCES ${PROJECT_SOURCE_DIR}/assets/themes/${theme}.toml)
endforeach()

set(RIPPL_BUILTIN_THEMES_C ${CMAKE_CURRENT_BINARY_DIR}/builtin_themes.c)
add_custom_command(
    OUTPUT ${RIPPL_BUILTIN_THEME_FILES} ${RIPPL_BUILTIN_THEMES_C}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/theme_pack.py
        --themes ${PROJECT_SOURCE_DIR}/assets/themes
        --definitions ${PROJECT_SOURCE_DIR}/src/ui/include/ui
        --output ${RIPPL_THEME_PACK_DIR}
        --c-output ${RIPPL_BUILTIN_THEMES_C}
        --builtin-order ${RIPPL_BUILTIN_THEMES}
    DEPENDS ${RIPPL_THEME_PACK_SOURCES}
    VERBATIM
)
add_custom_target(rippl_theme_packs ALL DEPENDS ${RIPPL_BUILTIN_THEME_FILES} ${RIPPL_BUILTIN_THEMES_C})
set(RIPPL_BUILTIN_THEME_FILES "${RIPPL_BUILTIN_THEME_FILES}" CACHE INTERNAL "built-in themes in theme order")

add_library(rippl_builtin_themes STATIC EXCLUDE_FROM_ALL ${RIPPL_BUILTIN_THEMES_C})
add_dependencies(rippl_builtin_themes rippl_theme_packs)
target_include_directories(rippl_builtin_themes PUBLIC include)
target_link_libraries(rippl_builtin_themes PUBLIC rippl_settings)

file(GLOB RIPPL_THEME_SOURCES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/assets/themes/*.toml ${PROJECT_SOURCE_DIR}/assets/themes/*.scene)
set(RIPPL_THEMES_STAMP ${CMAKE_BINARY_DIR}/themes/themes.stamp)
add_custom_command(
    OUTPUT ${RIPPL_THEMES_STAMP}
    COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tools/theme_pack.py
        --themes ${PROJECT_SOURCE_DIR}/assets/themes
        --definitions ${PROJECT_SOURCE_DIR}/src/ui/include/ui
        --output ${CMAKE_BINARY_DIR}/themes
    COMMAND ${CMAKE_COMMAND} -E touch ${RIPPL_THEMES_STAMP}
    DEPENDS ${RIPPL_THEME_SOURCES} ${PROJECT_SOURCE_DIR}/tools/theme_pack.py
        ${PROJECT_SOURCE_DIR}/tools/scene_compile.py
    COMMENT "Packing the themes"
)
add_custom_target(rippl_themes ALL DEPENDS ${RIPPL_THEMES_STAMP})
