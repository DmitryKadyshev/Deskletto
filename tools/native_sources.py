"""Locate the same translation units for native fixtures and ESP-IDF."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FIRMWARE = ROOT / "firmware"
DIRECTORIES = [FIRMWARE / "main", *sorted(p.parent for p in (FIRMWARE / "components").glob("*/CMakeLists.txt"))]
INCLUDES = [f"-I{path}" for path in [*DIRECTORIES, ROOT / "resources"]]


def source_path(name):
    matches = [path / name for path in DIRECTORIES if (path / name).is_file()]
    if len(matches) != 1:
        raise ValueError(f"Expected a single firmware source for {name}, got {matches}")
    return matches[0]
