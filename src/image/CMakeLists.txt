set(ECHO_MINIZ_DIR ${PROJECT_SOURCE_DIR}/third_party/miniz)
add_library(echo_miniz STATIC
    ${ECHO_MINIZ_DIR}/miniz_tinfl.c
)
target_include_directories(echo_miniz SYSTEM
    PUBLIC ${ECHO_MINIZ_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_definitions(echo_miniz PUBLIC
    MINIZ_NO_STDIO
    MINIZ_NO_TIME
    MINIZ_NO_ARCHIVE_APIS
    MINIZ_NO_ARCHIVE_WRITING_APIS
    MINIZ_NO_DEFLATE_APIS
    MINIZ_NO_ZLIB_APIS
    MINIZ_NO_ZLIB_COMPATIBLE_NAMES
    MINIZ_NO_MALLOC
    NDEBUG
)
target_compile_options(echo_miniz PRIVATE -w)
if(CMAKE_CROSSCOMPILING)
    target_compile_options(echo_miniz PRIVATE -Os -ffunction-sections -fdata-sections)
    target_include_directories(echo_miniz SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/libmad_libc)
endif()

add_library(echo_image STATIC
    cover_grid.c
    cover_image.c
    image_arena.c
    image_reader.c
    inflate.c
    jpeg.c
    jpeg_blocks.c
    jpeg_entropy.c
    png.c
)
target_include_directories(echo_image PUBLIC include)
target_link_libraries(echo_image
    PUBLIC echo_core
    PRIVATE echo_options echo_miniz
)
if(CMAKE_CROSSCOMPILING)
    target_compile_options(echo_image PRIVATE -Os)
endif()
