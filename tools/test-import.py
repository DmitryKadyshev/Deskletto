"""Deskletto standalone build boundaries and verified local model input."""
import io
from pathlib import Path
import runpy
import subprocess
import tempfile

from model import TARGET, verify

ROOT = Path(__file__).resolve().parents[1]
tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT, text=True).split("\0")
for name in tracked:
    assert not name.startswith(("backup/", "dist/", "firmware/build/", "firmware/managed_components/",
                                "openclaw-kubik/", "hermes-kubik/", "firmware/assets/sfx/")), name
    assert not name.endswith((".tflite", ".bin", ".elf", ".pem", ".key", ".bundle")), name
    assert "node_modules" not in Path(name).parts, name
for name in ["NOTICE", "LICENSE", "licenses/Tessa-model-notice.txt", "firmware/dependencies.lock",
             "tools/package-lock.json", "firmware/assets/wake/source.json"]:
    assert name in tracked, name
subprocess.run(["git", "check-ignore", "-q", str(TARGET)], cwd=ROOT, check=True)
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "model"
    for data in [None, b"wrong model"]:
        if data:
            path.write_bytes(data)
        try:
            verify(path)
        except SystemExit as error:
            assert ("SHA-256" if data else "Missing") in str(error)
        else:
            raise AssertionError("Invalid model accepted")
print("Standalone checkout and model guards passed")

# Compare with a standard CRC-8/SMBUS test vector and check the reply filter.
usb = runpy.run_path(str(ROOT / "tools/device-info.py"))
assert usb['checksum'](b'123456789') == 0xf4


class Port(io.BytesIO):
    def write(self, request):
        assert request[2] == 0x21 and request[5:-1] == b'{"cmd":"info"}'
        assert request[-1] == usb['checksum'](request[5:-1])

    def read_until(self, marker, limit):
        return self.read(2)


body = b'{"ok":true,"mcp_only":true,"setup_pass":"example","wake_listening":false}'
packet = b'\xa5\x5a\x22' + len(body).to_bytes(2, 'little') + body
crc = usb['checksum'](body)
assert usb['info'](Port(packet + bytes([crc]))) == {"mcp_only": True, "wake_listening": False}
try:
    usb['info'](Port(packet + bytes([crc ^ 1])))
except ValueError:
    pass
else:
    raise AssertionError("Corrupt USB response accepted")
