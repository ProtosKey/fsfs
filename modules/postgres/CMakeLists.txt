add_library(mod_pg SHARED
    pg_client.c
    pg_module.c
)

target_compile_options(mod_pg PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(mod_pg PRIVATE fs_core PkgConfig::LIBPQ PkgConfig::CJSON)
