"""ESP-IDF v5.5.1 execution and native test sources for Docker acceptance."""
import os
from pathlib import Path
import subprocess
import tempfile
from contextlib import contextmanager

ROOT = Path(__file__).resolve().parents[1]
IMAGE = "espressif/idf:v5.5.1"


def docker_command(*args):
    return ["docker", "run", "--rm", "-e", "HOME=/tmp",
            "-e", "GIT_CONFIG_COUNT=1", "-e", "GIT_CONFIG_KEY_0=safe.directory",
            "-e", "GIT_CONFIG_VALUE_0=/project", "-v", f"{ROOT}:/project",
            "-w", "/project", IMAGE, *args]


def idf_command(docker, *args):
    command = ["idf.py", *args]
    if not docker:
        return command
    profile = "firmware/build/sdkconfig.mcp"
    if "-DKUBIK_CHARACTER=TESS" in args and (ROOT / profile).is_file():
        command.insert(-1, f"-DSDKCONFIG=/project/{profile}")
    return docker_command(*command)


@contextmanager
def native_sources(*, json_only=False):
    # docker cp gives the host caller ownership. No permanent SDK installation.
    with tempfile.TemporaryDirectory(prefix="kubik-idf-") as directory:
        target = Path(directory)
        source = "/opt/esp/idf/components"
        if json_only:
            source += "/json"
            target /= "components"
            target.mkdir()
        container = subprocess.check_output(["docker", "create", IMAGE, "true"], text=True, timeout=60).strip()
        try:
            subprocess.run(["docker", "cp", f"{container}:{source}", str(target)],
                           check=True, timeout=180)
        finally:
            subprocess.run(["docker", "rm", "-v", container], check=True, timeout=30, stdout=subprocess.DEVNULL)
        previous = os.environ.get("IDF_PATH")
        os.environ["IDF_PATH"] = directory
        try:
            yield
        finally:
            if previous is None:
                del os.environ["IDF_PATH"]
            else:
                os.environ["IDF_PATH"] = previous
