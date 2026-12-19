#!/usr/bin/env python3
"""Deskletto standalone acceptance for ESP-IDF v5.5.1."""
import argparse
from contextlib import nullcontext
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time
from unittest.mock import patch

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
from accept_idf import docker_command, idf_command, native_sources
from model import verify


def run(command, cwd=ROOT, timeout=600):
    print("\nRUN " + " ".join(map(str, command)), flush=True)
    started = time.monotonic()
    subprocess.run(command, cwd=cwd, check=True, timeout=timeout)
    print(f"PASS ({time.monotonic() - started:.1f} s): " + " ".join(map(str, command)), flush=True)



def preflight(level, docker):
    required = ["node", "uv", "uvx", "git"]
    if level != "lint":
        verify()
        required += ["npm", "cc", "openssl", "docker" if docker else "idf.py"]
    missing = [tool for tool in required if not shutil.which(tool)]
    if missing:
        raise RuntimeError("Missing required tools: " + ", ".join(missing))
    if level == "lint":
        return
    version = subprocess.check_output(idf_command(docker, "--version"), text=True, timeout=30)
    if "v5.5.1" not in version:
        raise RuntimeError("Activate ESP-IDF v5.5.1 before acceptance")
    run(idf_command(docker, "-C", "firmware", "-DKUBIK_CHARACTER=TESS", "reconfigure"))
    run(["npm", "ci", "--ignore-scripts", "--no-audit", "--no-fund"], ROOT / "tools")
    os.environ["MCP_SDK_DIR"] = str(ROOT / "tools")


def lint():
    run([sys.executable, "tools/test-lint.py"])
    run([sys.executable, "tools/test-import.py"])
    run(["uv", "run", "--with", "pyyaml==6.0.3", "python", "tools/lint-repo.py"])
    run(["uvx", "--from", "lizard==1.24.0", "python", "tools/check-shape.py"])


def build_image(docker):
    output = Path("firmware/build")
    build_dir = (Path("/project") if docker else ROOT) / output
    run(idf_command(docker, "-C", "firmware", "-B", str(build_dir),
                    "-DKUBIK_CHARACTER=TESS", "build"), timeout=1200)
    package = ["tools/test-package.py", "--character", "TESS"]
    run(docker_command("python3", *package) if docker else [sys.executable, *package])


def standalone(docker):
    lint()
    with native_sources(json_only=True) if docker else nullcontext():
        for name in ("standalone-mcp", "state", "navigation", "menu-hold", "settings"):
            run([sys.executable, f"tools/test-{name}.py"])
    run([sys.executable, "tools/test-wifi.py", "--diagnostic"])
    for name in ("mascot_layout", "edge_overlay", "menu_layout"):
        with patch.dict(os.environ, KUBIK_RENDER_TEST=name):
            run([sys.executable, "tools/test-render.py"])
    run(["node", "tools/test-owner-web.cjs"])
    build_image(docker)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("level", nargs="?", choices=("standalone", "lint"), default="standalone")
    parser.add_argument("--docker-idf", action="store_true")
    args = parser.parse_args()
    preflight(args.level, args.docker_idf)
    if args.level == "lint":
        lint()
    else:
        standalone(args.docker_idf)
    print("Deskletto acceptance passed:", args.level)
