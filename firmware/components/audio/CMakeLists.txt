idf_component_register(
    SRCS
        audio.c audio_board.c audio_output_profile.c audio_levels.c audio_signal.c
        audio_mic_io.c mic_capture.c mic_capture_task.c mic_delivery.c ima_adpcm.c
        audio_sfx.c tess_sound.c tess_sound_compose.c tess_sound_body.c tess_sound_sky.c
        tess_sound_rules.c
    INCLUDE_DIRS "."
    REQUIRES core
    PRIV_REQUIRES identity board network esp_timer esp_driver_i2s espressif__esp_codec_dev
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
