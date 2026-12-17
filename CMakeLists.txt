cmake_minimum_required(VERSION 3.16)
project(fsfs C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(FUSE3 REQUIRED IMPORTED_TARGET fuse3)

add_library(fs_core SHARED
    core/tree.c
    core/fuse.c
    core/utils.c
)

target_include_directories(fs_core PUBLIC include core)
target_compile_definitions(fs_core PUBLIC _POSIX_C_SOURCE=200809L)
target_compile_options(fs_core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(fs_core PUBLIC PkgConfig::FUSE3 Threads::Threads)

add_executable(fsfs cli/main.c cli/logger.c)
target_compile_options(fsfs PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(fsfs PRIVATE fs_core ${CMAKE_DL_LIBS})

pkg_check_modules(CURL IMPORTED_TARGET libcurl)
pkg_check_modules(CJSON IMPORTED_TARGET libcjson)
pkg_check_modules(LIBPQ IMPORTED_TARGET libpq)

if(CURL_FOUND AND CJSON_FOUND)
    add_subdirectory(modules/github)
endif()

if(LIBPQ_FOUND AND CJSON_FOUND)
    add_subdirectory(modules/postgres)
else()
    message(STATUS "libpq not found:
    skipping modules/postgres (install postgresql-libs)")
endif()
