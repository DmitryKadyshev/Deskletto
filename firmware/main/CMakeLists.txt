set(CHARACTER_FILE "${CMAKE_BINARY_DIR}/character.txt")
if(NOT CMAKE_BUILD_EARLY_EXPANSION)
if(EXISTS "${CHARACTER_FILE}")
    file(STRINGS "${CHARACTER_FILE}" BUILT_CHARACTER)
    if(NOT BUILT_CHARACTER STREQUAL KUBIK_CHARACTER)
        message(FATAL_ERROR "Use a separate build directory for ${KUBIK_CHARACTER}; this one is ${BUILT_CHARACTER}")
    endif()
else()
    file(WRITE "${CHARACTER_FILE}" "${KUBIK_CHARACTER}\n")
endif()
endif()

idf_component_register(
    SRCS
        agent_io.c device_push.c voice_local.c voice_settings.c voice_http.c
        device_speech.c device_api.c standalone_mcp.c mascot_api.c frame_diagnostics.c
        app_game_probe.c input_probe.c app_status.c app_journal.c screen_lab.c
        screen_lab_draw.c screen_lab_fixture.c screen_lab_events.c app_lab.c main.c
        heap_probe.c link_usb.c input.c input_rub.c app.c
        app_protocol.c app_menu.c app_guide.c app_control.c app_events.c
        app_runtime.c app_speech.c phrase_job.c
    INCLUDE_DIRS "."
    PRIV_REQUIRES core identity mcp i18n settings renderer ui character board storage display audio network api voice
                  esp_partition esp_driver_gpio esp_timer esp_pm
                  nvs_flash esp_wifi esp_netif esp_event esp_driver_usb_serial_jtag app_update
                  esp_http_server esp_http_client json mbedtls lwip esp_system
)
set(web_dir "${PROJECT_DIR}/../web")
target_add_binary_data(${COMPONENT_LIB} "${web_dir}/dashboard.html" TEXT RENAME_TO "dashboard.html")
target_add_binary_data(${COMPONENT_LIB} "${web_dir}/dashboard.js" TEXT RENAME_TO "dashboard.js")
target_add_binary_data(${COMPONENT_LIB} "${web_dir}/dashboard.css" TEXT RENAME_TO "dashboard.css")
target_add_binary_data(${COMPONENT_LIB} "${web_dir}/phrases.js" TEXT RENAME_TO "phrases.js")
# Bound nesting on the actual ESP-IDF parser used by HTTP and MCP.
idf_component_get_property(json_lib json COMPONENT_LIB)
target_compile_definitions(${json_lib} PRIVATE CJSON_NESTING_LIMIT=16)

# Use the documented project hook; never mutate the global ESP-IDF checkout.
idf_component_get_property(lwip_lib lwip COMPONENT_LIB)
idf_component_get_property(lwip_dir lwip COMPONENT_DIR)
set_property(SOURCE "${lwip_dir}/lwip/src/core/tcp_out.c" TARGET_DIRECTORY ${lwip_lib}
    APPEND PROPERTY COMPILE_DEFINITIONS KUBIK_TCP_OUT_ALLOCATIONS=1)
target_include_directories(${lwip_lib} PRIVATE "${CMAKE_CURRENT_LIST_DIR}")
target_compile_definitions(${lwip_lib} PRIVATE ESP_IDF_LWIP_HOOK_FILENAME="lwip_hooks.h")

target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        app_control.c app_events.c app_runtime.c frame_diagnostics.c app_speech.c
        link_usb.c app_lab.c screen_lab_fixture.c screen_lab_events.c screen_lab.c
        app_protocol.c app_menu.c app_guide.c app_status.c
    PROPERTIES COMPILE_OPTIONS "-Os")

# Debug builds only: heap checkpoints with the lowest point between them (heap_probe.c).
if(KUBIK_HEAP_PROBE)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE KUBIK_HEAP_PROBE=1)
endif()
