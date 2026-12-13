cmake_minimum_required(VERSION 4.4)
project(epub2pdf C)

set(CMAKE_C_STANDARD 11)

include_directories(.)
find_package(PkgConfig REQUIRED)
pkg_check_modules(LIBZIP REQUIRED IMPORTED_TARGET libzip)

add_executable(epub2pdf
        epub.h
        epub2pdf.c
        epub.c
)

target_link_libraries(epub2pdf PRIVATE PkgConfig::LIBZIP)