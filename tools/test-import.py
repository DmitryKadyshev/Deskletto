"""Deskletto standalone build boundaries."""
import io
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[1]
tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT, text=True).split("\0")
for name in tracked:
    assert not name.startswith(("backup/", "dist/", "firmware/build/", "firmware/managed_components/",
                                "openclaw-kubik/", "hermes-kubik/", "firmware/assets/sfx/")), name
    assert not name.endswith((".tflite", ".bin", ".elf", ".pem", ".key", ".bundle")), name
    assert "node_modules" not in Path(name).parts, name
for name in ["NOTICE", "LICENSE", "licenses/Tessa-model-notice.txt", "firmware/dependencies.lock",
             "tools/package-lock.json"]:
    assert name in tracked, name
lock = (ROOT / 'firmware/dependencies.lock').read_text()
for package in ('esp-tflite-micro', 'esp-sr', 'esp-dl', 'esp-nn'):
    assert f'espressif/{package}:' not in lock, package
print("Standalone checkout and dependency guards passed")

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
