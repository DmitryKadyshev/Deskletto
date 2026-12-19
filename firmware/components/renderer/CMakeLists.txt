idf_component_register(
    SRCS
        render.c render_dots.c render_output.c render_pipeline.c render_raster.c
        render_scene.c render_text.c font.c font_data.c
    INCLUDE_DIRS "."
    PRIV_REQUIRES esp_timer
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        render_dots.c
    PROPERTIES COMPILE_OPTIONS "-O3")
