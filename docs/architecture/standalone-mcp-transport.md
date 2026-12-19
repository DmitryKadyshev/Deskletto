# Standalone MCP transport: provisional P0 decision

Date: 2026-12-11. Status: provisional; comparative device PoC still required.

The branch workflow builds Tess with the modified Mascot face in place of the
tesseract. Plush is deprecated for Standalone MCP.

Retain the compact JSON-only transport while repairing P0. Separate portable
wire validation, RPC dispatch, schemas and HTTP header/auth helpers from the
ESP HTTP/NVS/app adapter. This creates a tested boundary for a later SDK swap.
It does not establish that the custom implementation is smaller than the SDK.

## Sources inspected

- [MCP 2025-11-25 transport](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports):
  one endpoint, optional SSE, required Accept/Origin behavior, optional sessions,
  protocol header rejection. No-SSE GET and stateless DELETE may return 405.
- [Espressif mcp-c-sdk 2.2.0](https://components.espressif.com/components/espressif/mcp-c-sdk/versions/2.2.0/readme):
  primarily MCP 2025-11-25; Xiaozhi 2026-07-28 is a discovery/tools subset,
  not generic modern MCP HTTP or Events compatibility.
- [Manifest](https://github.com/espressif/esp-iot-solution/blob/master/components/mcp-c-sdk/idf_component.yml)
  declares IDF >=5.4, cmake_utilities 0.*, and espressif/cjson 1.*.
  The Kubik build pins IDF 5.5.1 and already uses its json component.
- [Kconfig](https://github.com/espressif/esp-iot-solution/blob/master/components/mcp-c-sdk/Kconfig),
  reviewed blob `f9b33ad377cbf132726b1731017953d3789744c7`, includes SSE
  client/queue/history limits, task stacks, a recent-ID cache, optional Bearer
  auth and OAuth/JWT scaffolding. Bearer auth defaults off and its default token
  comes from build configuration, unlike Kubik's per-device NVS token.

The SDK offers a custom transport boundary, which deserves a comparison with
the tested Kubik HTTP adapter. Registry README and repository Kconfig expose
different degrees of SSE support; pin and inspect the actual release sources
before drawing a capability or memory conclusion. JWT scaffolding must never
be treated as verified authentication merely because its option is enabled.

## Compatibility boundary

P0 deliberately speaks the older initialization-based HTTP profile with three
supported 2025 versions. It offers 2025-11-25 on unknown initialize versions;
clients must accept that version or stop. Requests explicitly claiming another
HTTP protocol version are rejected. There is no 2026-07-28 metadata interface,
no Events capability and no claim that SSE alone activates an agent.

P1 must inspect and test the actual target agent's Events wire contract before
implementing subscriptions/callbacks. This decision introduces no required
Gateway, npm adapter or polling LLM on the host.

## Required follow-up comparison

Build both implementations on the same IDF/character/config, with SDK auth
before dispatch, matching body/depth/Origin/time limits, runtime NVS credentials
and no unused capabilities. Check duplicate cJSON/component symbols, ownership
and error paths. Measure binary size, before/after/min/largest heap, stack,
request latency and repeated connect/stop/restart. Validate a real MCP client.
Use the SDK if it meets those constraints. Keep measured results and source
commit/release IDs here; none have been fabricated in this provisional decision.

## P0 negotiation probe (2026-12-18)

Keep the Kubik adapter for P0. In [Espressif 2.2.1 source](https://github.com/espressif/esp-iot-solution/blob/4c36ce8d37a84ece8a6d79df0efa7b2a0da1192f/components/mcp-c-sdk/src/esp_mcp_engine.c),
esp_mcp_validate_initialize_params rejects a well-formed unknown date
(2099-01-01) via esp_mcp_reply_invalid_params. Kubik mcp_rpc.c offers
2025-11-25 instead. A direct engine replacement fails this requirement.
An adapter could normalize versions after validation. Revisit before P1 Events.
This finding is from source inspection, not a device measurement.

Run `idf.py -C tools/p0-sdk set-target esp32c6` then
`idf.py -C tools/p0-sdk build size` under IDF 5.5.1. Use only a spare C6
for flash/monitor: this standalone application replaces the running firmware.
Record dependencies.lock, size and P0 serial lines. Each of 100 cycles
creates an engine, negotiates once, frees the response and destroys the engine.
Check the three supported dates for an exact echo and the fourth for fallback.
Missing replies are failures. Compare post-destroy heap after warmup.
The engine-only timing excludes HTTP and network. Do not compare it directly
to p0-check.py round trips or subtract probe image size from Tess size.
The matched Tess integration and real-board measurements above remain open.

### Tess integration decision

Retain the Kubik adapter for the current Tess tool set. The pinned SDK also
unconditionally advertises resources, prompts and logging in its initialize
response. Tess advertises tools only. An integration would need to control
capability discovery as well as version negotiation before replacing the
working endpoint. Reassess when a required feature justifies that work.

On the ESP32-C6 running the merged Tess application, all 100 fresh HTTP
connections completed (median 67.70 ms, p95 155.82 ms, maximum 1036.24 ms).
The native adapter passed the official TypeScript client 1.25.3 checks.
The isolated SDK probe built under IDF 5.5.1 from the pinned component
(image file 0x413e0 bytes). SDK runtime heap and latency remain unmeasured.
