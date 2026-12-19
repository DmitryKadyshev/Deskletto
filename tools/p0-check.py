"""Read-only HTTP checks for the native bridge or a trusted LAN Tess."""
import http.client
import json
import os
import statistics
import sys
import time

host = sys.argv[1]
port = int(sys.argv[2]) if len(sys.argv) > 2 else 8080
token = os.environ["KUBIK_TOKEN"]
if not token or not host or any(c in host for c in "/:@?#"):
    raise ValueError("Provide a hostname or IPv4 address and a nonempty token")


def send(method, params, number, expected=200, **extra):
    headers = {"Authorization": "Bearer " + token, "Content-Type": "application/json",
               "Accept": "application/json, text/event-stream", **extra}
    request = dict(jsonrpc="2.0", method=method, params=params)
    if number is not None:
        request["id"] = number
    conn = http.client.HTTPConnection(host, port, timeout=8)
    try:
        conn.request("POST", "/mcp", json.dumps(request), headers)
        res = conn.getresponse()
        data = res.read()
        if res.status != expected:
            raise RuntimeError(f"{method} #{number}: HTTP {res.status}, expected {expected}")
        if expected == 200:
            reply = json.loads(data)
            if reply.get("id") != number or "result" not in reply or "error" in reply:
                raise RuntimeError(f"RPC failure #{number}")
            return reply["result"]
    except (OSError, http.client.HTTPException) as exc:
        raise RuntimeError(f"{method} #{number} failed: {type(exc).__name__}") from exc
    finally:
        conn.close()


params = dict(clientInfo=dict(name="kubik-p0", version="1"), capabilities={})
send("initialize", params, 1, 401, Authorization="Bearer invalid")
send("initialize", params, 2, 403, Origin="https://invalid.example")
latest = "2025-11-25"
for i, version in enumerate(["2099-01-01", "2025-03-26", "2025-06-18", latest], 3):
    result = send("initialize", dict(params, protocolVersion=version), i)
    if result["protocolVersion"] != (latest if i == 3 else version):
        raise RuntimeError(f"Negotiation failed for {version}")
headers = {"MCP-Protocol-Version": latest}
send("notifications/initialized", {}, None, 202, **headers)
tools = send("tools/list", {}, 7, **headers)["tools"]
if "kubik_get_status" not in {t["name"] for t in tools}:
    raise RuntimeError("Missing status tool")
times = []
for number in range(8, 108):
    start = time.monotonic()
    value = send("tools/call", dict(name="kubik_get_status", arguments={}), number, 200, **headers)
    times.append((time.monotonic() - start) * 1000)
    if value.get("isError") or not json.loads(value["content"][0]["text"])["device"]:
        raise RuntimeError(f"Invalid status #{number}")
print(f"100 fresh connections, ms: median={statistics.median(times):.2f} "
      f"p95={sorted(times)[94]:.2f} max={max(times):.2f}")
