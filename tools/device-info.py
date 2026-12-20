#!/usr/bin/env python3
"""Read selected non-sensitive standalone diagnostics over a free USB port."""
import argparse
import json
import time

HEADER = b"\xa5\x5a"
FIELDS = ("fw", "uptime_ms", "mcp_only", "character", "standalone_mcp", "wifi_connected",
          "wifi_losses", "wifi_loss_reason", "wifi_reason", "wifi_attempts",
          "menu", "wifi_setup", "screen_sleeping", "screen_dimmed", "wake_listening",
          "auto_recording", "wake_inference_max_us", "heap", "heap_min", "heap_failures")


def checksum(payload):
    value = 0
    for byte in payload:
        value ^= byte
        for _ in range(8):
            value = ((value << 1) ^ (7 if value & 128 else 0)) & 255
    return value


def info(port):
    command = b'{"cmd":"info"}'
    frame = HEADER + b"\x21" + len(command).to_bytes(2, 'little') + command
    port.write(frame + bytes([checksum(command)]))
    deadline = time.monotonic() + 4
    while time.monotonic() < deadline:
        if not port.read_until(HEADER, 8192).endswith(HEADER):
            continue
        header = port.read(3)
        if len(header) != 3 or header[0] != 0x22:
            continue
        size = int.from_bytes(header[1:], "little")
        if not 0 < size < 6144:
            continue
        payload = port.read(size)
        if len(payload) != size or port.read(1) != bytes([checksum(payload)]):
            raise ValueError("Invalid USB response length or checksum")
        data = json.loads(payload)
        if data.get("ok") is not True or data.get("mcp_only") is not True:
            raise ValueError("Standalone diagnostics unavailable")
        return {key: data[key] for key in FIELDS if key in data}
    raise TimeoutError("No USB info response")


if __name__ == "__main__":
    import serial

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    args = parser.parse_args()
    with serial.Serial(args.port, 115200, timeout=0.6, write_timeout=1, exclusive=True) as device:
        print(json.dumps(info(device), sort_keys=True))
