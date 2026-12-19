idf_component_register(
    SRCS
        ui_text.c phrases.c
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "../../../resources"
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
