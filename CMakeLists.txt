cmake_minimum_required(VERSION 4.3.0)
project(epub2pdf C)

set(CMAKE_C_STANDARD 23)

include_directories(
        .
        include
)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBZIP REQUIRED IMPORTED_TARGET libzip)
find_package(Threads REQUIRED)

add_executable(epub2pdf
        include/epub.h
        epub2pdf.c
        epub.c
        content_map.c
        include/content_map.h
        css_map.c
        include/css_map.h
        include/render.h
        render.c
        common/macros.h
        common/css_ops.c
        common/css_ops.h
        common/text_ops.c
        common/text_ops.h
        common/memory_ops.c
        common/memory_ops.h
        common/string_ops.c
        common/string_ops.h
        common/html_ops.c
        common/html_ops.h
        common/image_ops.c
        common/image_ops.h
        common/encoding.h
        include/pdf.h
        pdf.c
        include/draw_ops.h
        include/ops_queue.h
        ops_queue.c
        include/convert.h
        convert.c
        include/cleanup.h
        cleanup.c
        common/signal_ops.c
        common/signal_ops.h
)


target_link_libraries(epub2pdf PRIVATE PkgConfig::LIBZIP Threads::Threads)