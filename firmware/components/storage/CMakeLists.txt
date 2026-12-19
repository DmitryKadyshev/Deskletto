idf_component_register(
    SRCS
        storage_sd.c
    INCLUDE_DIRS "."
    REQUIRES voice i18n
    PRIV_REQUIRES settings core fatfs esp_driver_sdspi sdmmc mbedtls nvs_flash
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
