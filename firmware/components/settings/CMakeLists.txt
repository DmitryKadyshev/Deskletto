idf_component_register(
    SRCS
        app_nvs.c connection_record.c connection_store.c settings.c muse_store.c
    INCLUDE_DIRS "."
    REQUIRES identity
    PRIV_REQUIRES lwip mbedtls nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        connection_store.c connection_record.c app_nvs.c muse_store.c settings.c
    PROPERTIES COMPILE_OPTIONS "-Os")
