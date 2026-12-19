#!/usr/bin/env python3
"""Exercise Wi-Fi and server settings.c pairs against fault-injecting NVS stubs."""
import os
from pathlib import Path
from native_sources import INCLUDES
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix="kubik-settings-") as tmp:
    exe = str(Path(tmp) / "settings-test")
    subprocess.run([
        os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra",
        "-Wno-unused-parameter", "-Wno-unused-variable", "-fsanitize=address,undefined",
        "-pthread", "-DAPP_NVS_TEST_LOCK", "-DAPP_NVS_TEST_HOOKS",
        "-Dcalloc=settings_test_calloc",
        "-Itests/settings_stubs", *INCLUDES, "tests/settings_test.c",
        "tests/settings_tess_progress_test.c",
        "tests/settings_connection_test.c",
        "tests/settings_persistence_test.c",
        "firmware/components/settings/settings.c", "firmware/components/settings/connection_record.c",
        "firmware/components/settings/connection_store.c",
        "firmware/components/settings/app_nvs.c", "firmware/components/settings/muse_store.c", "-o", exe,
    ], cwd=ROOT, check=True)
    subprocess.run([exe], cwd=ROOT, check=True)
