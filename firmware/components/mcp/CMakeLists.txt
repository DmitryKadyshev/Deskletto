idf_component_register(
    SRCS
        mcp_json.c mcp_rpc.c mcp_tools.c mcp_http.c
    INCLUDE_DIRS "."
    REQUIRES json
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
