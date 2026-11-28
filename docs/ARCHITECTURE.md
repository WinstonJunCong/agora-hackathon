# Architecture overview

## System

```mermaid
flowchart LR
  subgraph Device["ESP-Mosaico CoreBoard V1.2 (ESP32-S31, 32 MB PSRAM)"]
    direction TB
    CAM[Camera module SC101IOT<br/>1280x720 UYVY] --> PPA[PPA: crop 640² → scale 480²<br/>rotate/mirror → RGB565]
    PPA -->|double buffer| CANVAS[GSP Canvas<br/>full-screen live preview]
    PPA -->|clean copy| JPEG[HW JPEG q60 ≈16-28 KB]
    JPEG --> INF[pothole_infer<br/>≥1 s interval, one in flight]
    INF -->|HTTPS + cert bundle| RF[(Roboflow serverless<br/>new-pothole-detection/1)]
    RF -->|predictions JSON| PARSE[roboflow_parse]
    PARSE --> STORE[pothole_detector<br/>latest-result store]
    STORE --> STATE[pothole_state<br/>threshold 0.5 · 2 s hold · event counter]
    STATE --> UI[GSP status strip + HUD]
    STORE --> OVL[pothole_overlay<br/>boxes + % tags]
    OVL --> CANVAS
    STORE --> HTTP[pothole_http<br/>/frame.jpg · /detections.json]
    NET[app_net<br/>Vibe Mode Wi-Fi creds] -.-> INF
  end
  HTTP -->|LAN / phone hotspot| RELAY
  subgraph Laptop["Presenter laptop (browser)"]
    RELAY[relay.html<br/>canvas: frame + boxes + banner<br/>WebAudio: mic + alert tone]
  end
  RELAY -->|"Agora RTC (host, live mode)<br/>custom video + audio tracks"| SDRTN((Agora SD-RTN))
  SDRTN -->|"Agora RTC (audience)"| VIEW[viewer.html<br/>remote inspectors, any network]
```

### Data flow and timing

| Stage | Rate or latency |
| --- | --- |
| Camera → screen | 13–15 fps |
| Frame → model → result | ~1 request/s; 0.8 s (venue Wi-Fi) to 1.5 s (phone hotspot) round trip |
| Alert | Shown on the first positive result; held 2 s after the last positive (no flicker); one event per sighting |
| Device → relay | Frames ~10 fps, detections 4 Hz over HTTP on the local network |
| Relay → Agora → viewer | Sub-second (Agora RTC) |

### Design choices

- **The model sees exactly what the screen shows.** Inference uses the same rotated, mirrored 480×480 preview frame as the screen, captured before boxes are drawn. So model coordinates map 1:1 onto the display, whatever way the camera is mounted.
- **One source of truth.** Every consumer (screen, overlay, HTTP endpoints) reads value copies from a single result store, and the UI reads it only on its own loop.
- **The same UI code runs on the device and in the simulator.** The state machine and overlay are pure C with host unit tests, and the simulator feeds scripted results and a synthetic road scene.
- **It fails soft.** If there's no network, no model, or a bad key, the screen shows the reason and the live camera keeps running. Vibe Mode recovery stays reachable, because the retained partition layout isn't touched.
- **Found on hardware:** the camera timed out whenever Wi-Fi was active. The cause was code running from PSRAM (`SPIRAM_XIP_FROM_PSRAM`), which competed with camera DMA. Running code from flash fixed it.

## How Agora is used

The **Agora RTC Web SDK** turns the device's local view into a **live, shareable broadcast**:

1. `relay.html` creates an `AgoraRTC` client in **live** mode as **host** and joins the team channel with an App ID and token.
2. It draws each device frame onto a 480×480 canvas with the detection boxes, confidence tags and a status banner. When detections are more than 3 s old, it marks them stale instead of drawing old boxes.
3. It publishes `createCustomVideoTrack(canvas.captureStream(15))`, plus a `createCustomAudioTrack` mixing the presenter's microphone with an alert tone. The tone fires on every new pothole (a clear-to-pothole edge), so remote viewers **hear** detections as well as see them.
4. `viewer.html` joins as **audience**, auto-plays when the host publishes, and works from any network. That's the remote inspector's view.
5. `healthcheck.html` joins the channel once to verify the App ID, token and channel. That's how we diagnosed a token issued for a different channel name.

## Next: Agora Conversational AI on the device

The workshop's reference firmware (`junlon2006/mybot-esp32s31`) includes a **prebuilt Agora RTSA SDK for ESP32-S31**, RTSA Lite v1.10.1 for riscv32. We inspected it: it provides audio send and receive, video send, data streams and RTM, and needs no license key beyond the App ID and token. Our plan (`docs/openspec`, change `add-device-voice-agent`, kept in the original planning repo):

- Link RTSA into this app, so the **device itself** joins the channel with its mic and speaker. Vibe Mode stays intact.
- Start an **Agora Conversational AI** agent (an Agent Studio pipeline) in the same channel through the REST API.
- On each new detection, call the agent's **speak** API: the device's speaker asks *"I think I see a pothole ahead. Is there a pothole?"*
- Read the person's spoken answer from the agent transcript (an RTC data stream) and mark the event **Confirmed** or **Dismissed**. That's human-in-the-loop verification before reporting to a city portal.

The reporting plan (`docs/openspec/add-pothole-reporting`) defines the device side of a portal contract: a photo, location, timestamp and trigger per report, with an idempotent retry queue.
