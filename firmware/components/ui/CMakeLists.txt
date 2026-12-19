idf_component_register(
    SRCS
        ui_kit.c
    INCLUDE_DIRS "."
    REQUIRES renderer
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
