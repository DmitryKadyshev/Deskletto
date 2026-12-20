# Deskletto voice and live events

Enable Standalone MCP over USB and sign in at `http://KUBIK_IP:8080/`.
Use the numeric station IP on a trusted LAN. Owner tokens and settings,
including new keys, travel in cleartext on this local HTTP connection.
Deskletto saves the provider settings in NVS. A device owner with physical flash
access can recover them. Do not forward the port to the internet.

## Voice settings

Choose providers independently under **Voice**. OpenAI selects
`https://api.openai.com/v1`. For an OpenAI-compatible provider, enter the
base including any path prefix (such as `http://SERVER:8000/v1`).
Use a server reachable from Deskletto itself. Localhost refers to the device.
HTTPS uses the firmware CA bundle. Redirects are disabled.

Enter model names, optional two-letter recognition language, voice and playback
speed (0.25–4). Select **Save voice settings**. Empty key fields preserve saved
keys. To change the destination, supply a new key or check **Remove saved key**.
For keyless servers leave the field blank. The API returns only a saved-key indicator.

Clear **Enable STT** or **Enable TTS** and save to pause either service without
losing its settings. The respective test button is disabled. KEY shows “STT is off”
when recognition is off. No microphone capture or transcription request starts.
KEY still cancels an active reply.

With synthesis off, `say` and `speak` type text locally at about 14 characters
per second. Long text scrolls up one row at a time. This overrides `show_card`
and suppresses `notify`, including at zero speech volume. No provider, storage
or speaker is used. Status changes from `displaying` to `displayed` or `cancelled`.
An enabled provider failure remains an error. Direct audio packets are independent.

- **Test STT** subscribes to voice events and wakes the screen. Hold KEY to
  capture and release to submit. A short press latches capture until another
  press or a tap. Only latched capture stops after speech followed by 0.8 seconds of quiet.
  Capture uses MIC1 only. A 30-frame queue buffers up to 1.2 seconds between
  capture and the recording worker. An overflow fails the recording.
  Hold KEY to dictate through pauses. Check diag.capture_ms, capture_end and storage in kubik_voice_status.
  The limit is 60 seconds with writable SD storage or 8 seconds in RAM. The last
  successful transcript appears on the screen and is readable by authorized
  clients until replacement or reboot. Sleep or menu entry cancels recording.
- **Test TTS** sends the test phrase to the saved provider. Wake the screen,
  exit menus and set Speech to at least 20 first. Audio is AI-generated.
  Provider calls may incur charges. The device does not synthesize or
  recognize speech offline. No LLM conversation or automatic reply is implied.
- **Check status** shows the last voice operation. A network error, authentication
  error, rate limit, invalid transcript and playback error are reported separately.

## Sign-in and notification diagnostics

While Deskletto checks the password, **Signing in…** indicates that the request is
in progress. Under **Standard phrases**, **Sign-in error audio** shows the saved
ON/OFF state. Switch it on for cached audio. The default is off. Reopen this
section to see the last outcome for each event since boot.

A password or token error can wake the screen after automatic sleep. PWR
sleep stays locked. Password and token notices share a 60-second cooldown
starting with the first displayed frame. A busy screen can delay a notice by
up to five seconds. Network and recognition notices do not wake Deskletto.

## Local diagnostics

Use **Device** for brightness and volume. **Voice** has separate STT and TTS switches. Expand **Provider settings** to edit the server, model or key. **Access** manages the password and MCP token. **System** shows network details, voice diagnostics and live events.

Sign in and open **Storage → Standard phrases**. Use **Check recordings** and select
**Play cached phrase** beside a recording. This reads only that file. No
provider request is made. Use Speech ≥20 and enable TTS to hear it.
Ordinary agent speech uses temporary storage by default. See the [optional agent speech cache](standalone-storage.md#agent-speech-cache).

On the free Home screen, confirm **Test Wi-Fi loss**. Leave the access point on.
The device disconnects for 30 seconds. Expect a loss notice after 10 seconds
and a recovery notice after 5 seconds back online. The web session closes
and MCP is unavailable during the outage. Sign in again after reconnection.
Wait at least a minute before repeating. The test does not erase Wi-Fi credentials.

## API

Voice REST routes accept an [owner session or agent Bearer token](standalone-mcp.md).
Use JSON for POST. Session requests that change data require X-Kubik-CSRF.
The configuration route is restricted to REST. GET `/api/v1/voice` returns the
current settings. POST to the same URL with the complete configuration.
Omit `key` to retain it, send an empty string to remove it. Exclude read-only
`has_key`. A blank base means no provider. Each optional boolean `enabled` retains its saved value when omitted. On upgrade both default to true. Speed is in percent.

```json
{
  "stt":{"enabled":true,"base":"http://SERVER:8000/v1","model":"whisper-1"},
  "tts":{"enabled":true,"base":"http://SERVER:8000/v1","model":"tts-1"},
  "language":"ru","voice":"alloy","speed":100
}
```

POST `/api/v1/say` or call `kubik_say` with `{"text":"Hello"}` (up to 480 UTF-8
bytes). Acceptance queues the request. GET `/api/v1/voice/status` or call
`kubik_voice_status` for state, revision and last transcript. Only one voice
operation runs at once. Accepted TTS publishes `queued` before `speaking`.
`state` is the latest reported phase or outcome, not the admission lock.
`busy` and `engine_state` expose the actual local voice state
(`idle`, `config`, `prepared`, `record`, `stt`, `tts`, `finished`, `text_only`, `notice`).
After an error, wait for `busy: false` before another request. A false value
does not guarantee admission if menus, power, volume or external audio prevent it.
The microphone cannot be opened through a LAN request.

Deskletto sends a multipart POST to `/audio/transcriptions` with a mono 8 kHz
PCM16 WAV file, model and optional language. Return JSON with a nonempty
`text` (up to 1920 UTF-8 bytes, response up to 2048 bytes). For synthesis
it posts model, input, voice, speed and response_format=pcm to `/audio/speech`.
Return raw signed 16-bit little-endian mono PCM at 24 kHz with Content-Type
audio/pcm, audio/raw or application/octet-stream. Use content length or
chunked transfer. See the [STT](https://developers.openai.com/api/docs/guides/speech-to-text)
and [TTS](https://developers.openai.com/api/docs/guides/text-to-speech) contracts.

## Push

Select **Subscribe** or use a streaming HTTP client. For example, with
TOKEN already set in your shell:

```sh
curl -N -H "Authorization: Bearer $TOKEN" http://KUBIK_IP:8080/api/v1/events/stream
```

An owner session stream closes on logout, a new login, password change or
session timeout. Events do not extend the session. A Bearer subscription
stays open when the owner logs out.

One SSE subscription is supported. A second receives HTTP 503. Disconnect
the browser subscriber before opening another client. The stream sends
`ready`, then `input` (type and sequence) and `voice` (type is the new state).
After KEY recognition, `voice_input` carries `id`, `text` and `language`.
Voice status shows the latest transcript. Agents should drain the separate
four-message [queue](tess-agent.md) on connect and after each voice input.
`kubik_speak` wakes an automatically sleeping screen. Manual PWR blocks speech.
A comment keeps idle connections alive.
The newest 16 pending events fit in the queue. Older events may be lost under
backpressure. Reconnect after network loss and use GET /api/v1/events for the
last eight inputs. This is a separate REST stream. MCP /mcp stays stateless.

## Timed speech cards

With `show_card: true`, POST /api/v1/speak and `kubik_speak` wait for the first
played PCM frame before showing the caption. At 24 kHz mono PCM16, the SD file
size or a known HTTP body length gives the duration. Characters appear uniformly
over the first 90% of the track. Gaps pause the reveal. This is approximate,
without word timings. Unknown-length streams show the first page at playback
start. The speech card fades on completion, error or cancellation. A separate
`notify: true` plays an interface sound when preparation starts.

## Optional preload

In Auto and SD preferred modes a writable [microSD](standalone-storage.md)
receives the complete TTS response before the speaker starts. RAM mode and
devices without usable cards retain adaptive streaming. This applies to
`kubik_speak`, `kubik_say` and Test TTS. KEY still records in RAM.

## Playback diagnostics

After a provider request, read `diag` from `kubik_voice_status` or
`GET /api/v1/voice/status` before the next voice operation. The existing
state and transcript remain available. No provider response body or key
is included in diagnostics.

- `stage` identifies the last step. Check `send`, `headers` and `read`
  with `errno` and `tls`. Check `http` for the HTTP status (0 before headers).
  A zero error code means no code was recorded.
- `format`, `empty_pcm` and `odd_pcm` indicate invalid audio. `pcm_alloc`,
  `ring_alloc`, `ring_write` and `drain` describe local playback stages.
  Successful requests report `done`.
- `first_ms` measures time to the first PCM block. `window_ms` is the maximum
  buffered audio duration. `played_ms` counts decoded audio. `gaps` and
  `gap_ms` count interruptions followed by more audio and their total duration.
  `total_ms` covers the request through playback. Audio counters are zero for STT.

Only a failed connection before sending the POST can trigger a single retry.
`diag.retries` counts retries for this operation. Cancel is cooperative and can
take until the current blocking operation finishes. Cancel cannot undo charges.
TTS uses a 30-second network operation timeout. STT retains 10 seconds.
The worker checks a 60-second deadline between blocking network operations.
SD verification and local playback have independent 15- and 60-second budgets.
HTTPS TTS reserves a contiguous 17 KiB TLS receive workspace after the
handshake and releases it after cleanup. TLS code 32512 indicates an
allocation failure. The TTS window grows in RAM up to 1600 ms, subject to a 24 KiB reserve for
extra allocations. Fast streams start after 800 ms of audio. Slow streams
and underruns require a full window. EOF releases shorter buffered tails.

## TODO

- [ ] Stress-test long TTS replies and slow cards under simultaneous UI load.
- [ ] Verify minute-long STT with real microphone input and a slow card.

### STT recording capacity assessment

Classic standalone RAM capture keeps 200 frames of 40 ms in RAM.
Each independently decodable IMA frame takes 163 bytes. Eight seconds require
32,600 bytes of frame payload. Sixty seconds require 1,500 frames or 244,500
bytes on card. The existing upload expands these to 960,000 bytes of mono
8 kHz PCM and sends a WAV header and multipart fields in the same request.

Before opening the microphone, Deskletto checks the shared SD free-space threshold
and opens the temporary file exclusively. A 16-frame queue separates microphone
delivery from card writes. Queue overflow or a failed write ends capture with
an error. The upload worker verifies the file CRC before sending audio and
releases temporary storage after completion or cancellation. The transcript
limit is 1,920 UTF-8 bytes within a 2,048-byte provider JSON response.
