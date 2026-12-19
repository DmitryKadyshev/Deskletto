idf_component_register(
    SRCS
        status_json.c owner_credentials.c owner_vault.c owner_pair.c
    INCLUDE_DIRS "."
    PRIV_REQUIRES mcp settings mbedtls nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        status_json.c
    PROPERTIES COMPILE_OPTIONS "-Os")
