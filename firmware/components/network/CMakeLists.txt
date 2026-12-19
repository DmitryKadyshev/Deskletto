idf_component_register(
    SRCS
        tls_mem.c wifi.c setup.c setup_dns.c qr.c
        setup_json.c setup_request.c
    INCLUDE_DIRS "."
    REQUIRES ui core settings
    PRIV_REQUIRES esp_event esp_wifi esp_netif esp_http_server esp_timer lwip mbedtls json espressif__qrcode
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        wifi.c setup.c setup_request.c setup_json.c
    PROPERTIES COMPILE_OPTIONS "-Os")
# The encoder ships its public header in the component root.
idf_component_get_property(qr_dir espressif__qrcode COMPONENT_DIR)
target_include_directories(${COMPONENT_LIB} PRIVATE "${qr_dir}")

set(web_dir "${PROJECT_DIR}/../web")
# Keep readable sources; store only gzip bytes and serve them directly to browsers.
idf_build_get_property(python PYTHON)
foreach(asset portal.html portal.css portal_tess.js)
    set(packed "${CMAKE_CURRENT_BINARY_DIR}/${asset}.gz")
    add_custom_command(OUTPUT "${packed}"
        COMMAND "${python}" "${PROJECT_DIR}/../tools/assets/compress-web.py"
                "${web_dir}/${asset}" "${packed}"
        DEPENDS "${web_dir}/${asset}" "${PROJECT_DIR}/../tools/assets/compress-web.py"
        VERBATIM)
    target_add_binary_data(${COMPONENT_LIB} "${packed}" BINARY RENAME_TO "${asset}")
endforeach()
