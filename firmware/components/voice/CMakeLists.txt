idf_component_register(
    SRCS
        voice_config.c
    INCLUDE_DIRS "."
    REQUIRES json
    PRIV_REQUIRES settings nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
