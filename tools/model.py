"""Install or verify the local model required for this firmware build."""
import argparse
import hashlib
import json
from pathlib import Path

WAKE = Path(__file__).resolve().parents[1] / "firmware/assets/wake"
TARGET = WAKE / "tessa.tflite"


def verify(path=TARGET):
    if not path.is_file():
        raise SystemExit("Missing Tessa model. Run python3 tools/model.py /path/to/tessa.tflite")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != json.loads((WAKE / "source.json").read_text())["sha256"]:
        raise SystemExit("Wrong Tessa model SHA-256. Check firmware/assets/wake/source.json")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?", default=TARGET)
    model = verify(parser.parse_args().source)
    if not TARGET.exists():
        with TARGET.open("xb") as file:
            file.write(model)
    verify()
    print("Local Tessa model verified")
