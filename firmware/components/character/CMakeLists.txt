idf_component_register(
    SRCS
        character_frame.c
        event_journal.c event_journal_draw.c face.c face_mascot.c face_mascot_layout.c
        face_params.c face_card.c face_update.c face_setup.c face_menu.c
        face_status.c face_agent.c agent_menu.c agent_protocol.c face_rub.c
        tess_geometry.c tess_growth.c tess_games.c tess_gather.c tess_sky.c
        tess_sky_stream.c tess_sky_compose.c tess_sky_plan.c tess_sky_melody.c tess_sky_touch.c
        tess_sky_summon.c tess_sky_sound.c tess_sky_draw.c tess_play_shape.c tess_stretch.c
        tess_temper.c tess_motion.c tess_rub.c rub.c tess_mood.c
        mood.c tess_feel.c tess_gaze.c tess_play.c tess_touch.c
        tess_scatter.c tess_fall.c tess_draw.c
    INCLUDE_DIRS "."
    REQUIRES core ui renderer identity json
    PRIV_REQUIRES i18n settings
)
target_compile_options(${COMPONENT_LIB} PRIVATE -O2 -Wno-format-truncation -Wno-stringop-truncation)
set_source_files_properties(
        tess_geometry.c tess_play_shape.c tess_draw.c tess_sky_stream.c tess_sky_compose.c
        tess_sky_draw.c
    PROPERTIES COMPILE_OPTIONS "-O3")
set_source_files_properties(
        agent_menu.c agent_protocol.c
    PROPERTIES COMPILE_OPTIONS "-Os")
