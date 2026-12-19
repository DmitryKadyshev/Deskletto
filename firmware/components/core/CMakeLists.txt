idf_component_register(
    SRCS
        lift.c viewpoint.c app_state.c app_mailbox.c
    INCLUDE_DIRS "."
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        app_state.c
    PROPERTIES COMPILE_OPTIONS "-Os")
