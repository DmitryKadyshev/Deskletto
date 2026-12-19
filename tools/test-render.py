#!/usr/bin/env python3
"""Run native renderer regressions with memory/undefined-behavior sanitizers."""
from pathlib import Path
from native_sources import INCLUDES, source_path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
RENDER = ['render', 'render_dots', 'render_output', 'render_pipeline', 'render_raster', 'render_scene', 'render_text', 'font', 'font_data']
FACE = ['event_journal', 'event_journal_draw', 'face', 'face_params', 'face_card', 'face_update', 'face_setup', 'face_menu', 'face_status', 'ui_kit', 'face_rub', 'tess_geometry', 'tess_growth', 'tess_games', 'tess_gather', 'tess_sky', 'tess_sky_stream', 'tess_sky_compose', 'tess_sky_plan', 'tess_sky_melody', 'tess_sky_touch', 'tess_sky_summon', 'tess_sky_sound', 'tess_sky_draw', 'tess_play_shape', 'tess_stretch', 'tess_temper', 'tess_motion', 'tess_rub', 'rub', 'tess_mood', 'mood', 'tess_feel', 'tess_gaze', 'tess_play', 'tess_touch', 'tess_scatter', 'tess_fall', 'tess_draw']

def face_sources(extra=(), omit=()):
    # Tests that include a .c for a private reference omit that translation unit.
    return [source for source in FACE + RENDER if source not in omit] + list(extra)

TESTS = {
    'mascot_layout': face_sources(extra=['face_mascot', 'face_mascot_layout']),
    'menu_layout': face_sources(extra=['face_mascot', 'face_mascot_layout']),
    'edge_overlay': ['render', 'render_dots', 'render_output', 'render_pipeline', 'render_raster', 'render_scene', 'render_text', 'font', 'font_data'],
}


def compile_object(build, source, flags, objects):
    # Reuse only inside this invocation, with identical source and compiler flags.
    key = (source, tuple(flags))
    if key not in objects:
        target = str(Path(build) / f"unit-{len(objects)}.o")
        subprocess.run([*flags, "-c", source, "-o", target], cwd=ROOT, check=True)
        objects[key] = target
    return objects[key]


def main():
    subprocess.run(['python3', 'tools/assets/render-sqrt-table.py', '--check'], cwd=ROOT, check=True)
    subprocess.run(['python3', 'tools/assets/scatter-material-table.py', '--check'], cwd=ROOT, check=True)
    with tempfile.TemporaryDirectory(prefix="kubik-render-") as build:
        objects = {}
        only = os.environ.get("KUBIK_RENDER_TEST")
        if only and only not in TESTS:
            raise ValueError(f"Unknown renderer test: {only}")
        runs = [(name, sources, []) for name, sources in TESTS.items() if not only or name == only]
        for name, sources, defines in runs:
            if "face" in sources:
                sources = [*sources, "profile", "character_frame", "agent_menu", "face_agent", "ui_text"]
            exe = str(Path(build) / (name + "".join(defines)))
            flags = [
                os.environ.get("CC", "cc"), "-std=c11", "-D_POSIX_C_SOURCE=200809L", "-O1", "-g", "-Wall", "-Wextra",
                "-Wno-unused-parameter", *defines, "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                "-Itests/present_stubs", *INCLUDES,
            ]
            units = [f"tests/{name}_test.c", *[source_path(f"{s}.c") for s in sources]]
            compiled = [compile_object(build, source, flags, objects) for source in units]
            subprocess.run([*flags, *compiled, "-lm", "-o", exe], cwd=ROOT, check=True)
            subprocess.run([exe], cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
