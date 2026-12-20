#!/usr/bin/env python3
"""Compile the production MCP core against ESP-IDF's pinned cJSON."""
import os
from pathlib import Path
from native_sources import INCLUDES, source_path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent


def production_body(source):
    production = source_path(f"{source}.c").read_text()
    return "\n".join(line for line in production.splitlines() if not line.startswith("#include")
                     or line in ('#include "voice_capture.inc"', '#include "owner_http.h"', '#include "phrase_store.inc"', '#include "phrase_notice.inc"', '#include "phrase_events.inc"'))


def native_source(temporary, source, fixture, marker):
    production = production_body(source)
    template = (ROOT / f"tests/{fixture}.c").read_text()
    if source == "voice_config":
        production += "\n" + production_body("voice_settings")
    if source == "standalone_mcp":
        boot = source_path("main.c").read_text()
        production += "\n" + boot[boot.index("static void load_standalone("):boot.index("static void initialize_home_face(")]
        template = template.replace("/* PRODUCTION_DEVICE_PUSH */", production_body("device_push"))
    target = Path(temporary) / f"{fixture}.c"
    target.write_text(template.replace(marker, production))
    return str(target)


def main():
    subprocess.run([sys.executable, "tools/test-owner.py"], cwd=ROOT, check=True)
    idf = Path(os.environ.get("IDF_PATH", "."))
    json = Path(os.environ.get("CJSON_DIR", idf / "components/json/cJSON"))
    with tempfile.TemporaryDirectory(prefix="kubik-mcp-") as temporary:
        exe = str(Path(temporary) / "mcp-test")
        flags = [os.environ.get("CC", "cc"), "-std=c11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                 "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-fno-pie", "-no-pie",
                 "-DCJSON_NESTING_LIMIT=16", *INCLUDES, f"-I{json}"]
        catalog = ["firmware/components/i18n/phrases.c", "firmware/components/i18n/ui_text.c"]
        phrases = str(Path(temporary) / "phrases-test")
        subprocess.run([*flags, *catalog, "tests/phrases_test.c", "firmware/components/renderer/font.c",
                        "firmware/components/renderer/font_data.c", "-lm", "-o", phrases], cwd=ROOT, check=True)
        subprocess.run([phrases], cwd=ROOT, check=True)
        sources = ["tests/mcp_rpc_test.c", "firmware/components/mcp/mcp_json.c", "firmware/components/mcp/mcp_rpc.c",
                   "firmware/components/mcp/mcp_tools.c", "firmware/components/mcp/mcp_http.c", str(json / "cJSON.c")]
        subprocess.run([*flags, *sources, "-lm", "-o", exe], cwd=ROOT, check=True)
        subprocess.run([exe], cwd=ROOT, check=True)
        agent = native_source(temporary, "agent_io", "agent_io_test", "/* PRODUCTION_AGENT_IO */")
        http_exe = str(Path(temporary) / "mcp-http-test")
        sources[0] = native_source(temporary, "standalone_mcp", "mcp_http_test", "/* PRODUCTION_STANDALONE_MCP */")
        subprocess.run([*flags, *sources, "-DSDK_AGENT", agent, "firmware/components/i18n/ui_text.c", "-Itests", "-Itests/owner_stubs",
                        "-Itests/settings_stubs", "-D_POSIX_C_SOURCE=200809L",
                        "-DESP_ERR_INVALID_RESPONSE=201", "-DESP_ERR_NVS_OPEN_FAILED=202", "-DESP_ERR_NVS_READ=203",
                        "firmware/components/api/owner_pair.c", "firmware/components/api/owner_credentials.c",
                        "firmware/components/api/owner_vault.c", "-lcrypto", "-lm", "-o", http_exe], cwd=ROOT, check=True)
        subprocess.run([http_exe], cwd=ROOT, check=True)
        if os.environ.get("MCP_SDK_DIR"):
            subprocess.run(["python3", "tools/test-mcp-sdk.py", http_exe], cwd=ROOT, check=True)
        agent_exe = str(Path(temporary) / "agent-test")
        subprocess.run([*flags, agent, "firmware/components/i18n/ui_text.c", str(json / "cJSON.c"), "-lm", "-o", agent_exe], cwd=ROOT, check=True)
        subprocess.run([agent_exe], cwd=ROOT, check=True)
        local = native_source(temporary, "voice_local", "voice_local_test", "/* PRODUCTION_VOICE_LOCAL */")
        local_exe = str(Path(temporary) / "voice-local-test")
        subprocess.run([*flags, "-Itests", local, *catalog, "firmware/components/audio/ima_adpcm.c", str(json / "cJSON.c"),
                        "-lm", "-o", local_exe], cwd=ROOT, check=True)
        subprocess.run([local_exe], cwd=ROOT, check=True)
        sd = native_source(temporary, "storage_sd", "storage_test", "/* PRODUCTION_STORAGE */")
        Path(sd).write_text(Path(sd).read_text().replace("/* PRODUCTION_VOICE */", production_body("voice_http") + "\n" + production_body("phrase_job")))
        sd_exe = str(Path(temporary) / "sd-test")
        subprocess.run([*flags, "-Itests", "-Itests/settings_stubs", sd, *catalog, "-lcrypto", "firmware/components/audio/ima_adpcm.c", "firmware/components/mcp/mcp_json.c", str(json / "cJSON.c"), "-lm", "-o", sd_exe], cwd=ROOT, check=True)
        subprocess.run([sd_exe], cwd=temporary, check=True)
        voice = native_source(temporary, "voice_config", "voice_config_test", "/* PRODUCTION_VOICE_CONFIG */")
        voice_exe = str(Path(temporary) / "voice-config-test")
        subprocess.run([*flags, voice, str(json / "cJSON.c"), "-lm", "-o", voice_exe], cwd=ROOT, check=True)
        subprocess.run([voice_exe], cwd=ROOT, check=True)
        scheduler = native_source(temporary, "mascot_api", "mascot_api_test", "/* PRODUCTION_MASCOT_API */")
        scheduler_exe = str(Path(temporary) / "mascot-api-test")
        subprocess.run([*flags, scheduler, str(json / "cJSON.c"), "-lm", "-o", scheduler_exe], cwd=ROOT, check=True)
        subprocess.run([scheduler_exe], cwd=ROOT, check=True)


if __name__ == "__main__":
    main()
