add_library(mod_github SHARED
    github_client.c
    github_module.c
)

target_compile_options(mod_github PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(mod_github PRIVATE fs_core PkgConfig::CURL PkgConfig::CJSON)
