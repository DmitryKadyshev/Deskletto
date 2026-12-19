#!/usr/bin/env python3
"""Exercise the actual credentials translation unit with host OpenSSL and fake NVS."""
import os
from pathlib import Path
from native_sources import INCLUDES
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

with tempfile.TemporaryDirectory(prefix="kubik-owner-") as tmp:
    path = Path(tmp)
    exe = str(path / "owner-test")
    subprocess.run([os.environ.get("CC", "cc"), "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie",
                    "-DESP_ERR_INVALID_RESPONSE=201", "-DESP_ERR_NVS_OPEN_FAILED=202", "-DESP_ERR_NVS_READ=203",
                    "-Itests/owner_stubs", "-Itests/settings_stubs", *INCLUDES,
                    "firmware/components/api/owner_credentials.c", "firmware/components/api/owner_vault.c", "firmware/components/mcp/mcp_http.c", "tests/owner_credentials_test.c",
                    "-lcrypto", "-o", exe], cwd=ROOT, check=True)
    subprocess.run([exe], cwd=ROOT, check=True)
