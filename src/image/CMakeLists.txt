set(RIPPL_MINIZ_DIR ${PROJECT_SOURCE_DIR}/third_party/miniz)
add_library(rippl_miniz STATIC
    ${RIPPL_MINIZ_DIR}/miniz_tinfl.c
)
target_include_directories(rippl_miniz SYSTEM
    PUBLIC ${RIPPL_MINIZ_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
)
target_compile_definitions(rippl_miniz PUBLIC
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
target_compile_options(rippl_miniz PRIVATE -w)
if(CMAKE_CROSSCOMPILING)
    target_compile_options(rippl_miniz PRIVATE -Os -ffunction-sections -fdata-sections)
    target_include_directories(rippl_miniz SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/libmad_libc)
endif()

add_library(rippl_image STATIC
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
target_include_directories(rippl_image PUBLIC include)
target_link_libraries(rippl_image
    PUBLIC rippl_core
    PRIVATE rippl_options rippl_miniz
)
if(CMAKE_CROSSCOMPILING)
    target_compile_options(rippl_image PRIVATE -Os)
endif()
