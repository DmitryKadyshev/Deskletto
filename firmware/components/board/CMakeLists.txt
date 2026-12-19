idf_component_register(
    SRCS
        board.c
    INCLUDE_DIRS "."
    REQUIRES esp_driver_i2c esp_lcd
    PRIV_REQUIRES storage esp_driver_gpio esp_driver_spi waveshare__esp_lcd_touch_cst9217
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
