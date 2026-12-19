idf_component_register(
    SRCS
        present.c frame_store.c canvas.c
    INCLUDE_DIRS "."
    REQUIRES renderer
    PRIV_REQUIRES board esp_timer
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
