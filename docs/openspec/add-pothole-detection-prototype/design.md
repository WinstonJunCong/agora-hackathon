# Design

## Context

- Motivation and scope: see `proposal.md`. Required behavior: see `specs/pothole-detection`, `specs/pothole-alert-ui`, and `specs/agora-live-relay`.
- Workspace: `esp-mosaico-vibe` with ESP-IDF pinned at `7b9cc1ac…` for `esp32s31`. A Hello World app (`projects/my_app`) already builds, runs in the GSP simulator, and was written to the board through `mosaico.py iris system-update`. That install ended `outcome_unknown` because the post-reboot health check couldn't be read: the serial permissions reset after the device re-enumerated.
- The template gives us: retained Vibe Mode partitions (`main_app` is 13 MB at `0x210000`), ESP-Iris on High-Speed USB plus TCP (deferred until a netif exists), Wi-Fi credentials from Vibe Mode via `app_config_load_wifi()`, a GSP UI with a portable C controller (`components/app_hello`), and a host adapter (`host/platform_pc.c`) for `project sim`.
- Camera: the BSP `mosaico_module_camera` claims the left slot and supports OV3640 or SC101IOT DVP sensors. The BSP `wifi_http_cam` example grabs UYVY frames and encodes them with the ESP32-S31 hardware JPEG encoder, which is the capture path we reuse. Camera D2 shares the USB Serial/JTAG pad, and the template already keeps the console off USJ.
- Hard limits: about 2 hours of development, a demo that points the camera at pothole images, venue internet needed for the hosted model and Agora.

## Goals / Non-Goals

**Goals:**
- Get one end-to-end demo path working early, then harden it: camera → hosted model → device screen → browser relay → Agora viewer.
- Keep the UI logic portable so screen states can be iterated in the simulator without hardware. This matches the workspace's simulator-first workflow.
- Make each piece testable on its own: the device HTTP endpoints with `curl`, the relay against any reachable device, and the viewer against any Agora publisher.

**Non-Goals:**
- Tuning model accuracy, offline fallback, persisting detections, or GPS.
- Running the relay anywhere other than the presenter's laptop browser.

## Decisions

### D1. Detection: hosted Roboflow model called from the device
The device POSTs a base64 JPEG to `https://serverless.roboflow.com/<model>/<version>?api_key=…&confidence=…` and parses `predictions[]`, where `x` and `y` are box centers in input-image pixels, plus `width`, `height`, `confidence`, and `class`. Its bodies are converted to top-left `{x,y,w,h}` boxes.
- **Why**: There's no pretrained ESP-DL pothole model, and training one is out of the time box. Several public pothole models on Roboflow Universe have a hosted API. Calling it from the device keeps the laptop out of the detection loop, so the device works on its own.
- **Alternatives**: Laptop-side YOLO, which is more accurate but means the device isn't doing detection. An on-device model trained with esp-detection takes too long. A vision LLM has higher latency and cost, and its boxes are less reliable.
- The model ID and version are a Kconfig string, so we can switch to a better Universe model without code changes. The default is picked during setup after testing 2–3 candidates on the demo images.

### D2. Agora: browser relay on the presenter laptop
`web/relay.html` polls the device's `/frame.jpg` (about 10 fps) and `/detections.json` (about 4 Hz). It draws frames and boxes on a `<canvas>`, then publishes `canvas.captureStream(15)` as `AgoraRTC.createCustomVideoTrack` and a mixed WebAudio track (mic + alert oscillator) as `createCustomAudioTrack`. It uses `mode: "live"`, role `host`. `web/viewer.html` joins the same channel as `audience`.
- **Why**: The Agora device SDKs don't support the ESP32-S31 yet: the IoT/RTSA prebuilt libraries have no S31 build, and `agora_demo` is audio-only and S3-only. The Web SDK supports custom video and audio tracks, and video + voice is what the user asked for.
- **Alternatives**: Porting Agora WHIP from esp-webrtc-solution to the S31 is audio-only and too slow to port. A Python server SDK relay adds a native SDK install for no demo benefit.
- **Credentials**: Use an Agora project in testing mode (App ID only) for the demo. If the project needs tokens, paste a temporary token from the Agora console into the relay and viewer pages. No App Certificate ever reaches the browser. Config comes from a gitignored `web/config.js` (with `config.example.js` tracked) or form inputs.
- **Serving**: `python3 -m http.server` on `localhost`. A localhost page is a secure context, so `getUserMedia` works, and both it and the device are plain HTTP, so there's no mixed-content blocking.

### D3. Device component split
New project `projects/pothole_cam`, created with `python mosaico.py project init pothole_cam`. Then:

| Component | Runs on | Responsibility |
| --- | --- | --- |
| `app_pothole` (replaces `app_hello`) | device + sim | GSP controller. A pure state machine (`pothole_state.c`, no GSP or IDF calls) handles states, hold time, and the event counter. A pure overlay drawer (`pothole_overlay.c`) draws boxes and labels into an RGB565 frame. A thin GSP binding pushes the state to the scene. |
| `camera_preview` | device | Preview producer: camera UYVY → PPA scale/crop/convert → 480×480 RGB565 double buffer → boxes drawn → `esp_gsp_canvas_try_push`. |
| `app_net` | device | Wi-Fi STA from `app_config_load_wifi()`, reconnect with backoff, and an online/offline flag. |
| `pothole_detector` | device | Camera capture task (UYVY → HW JPEG into a double buffer), a 1 Hz inference task (HTTPS + cJSON + threshold), and a mutex-protected "latest result" store. |
| `pothole_http` | device | `esp_http_server` endpoints `/frame.jpg` and `/detections.json`, with `Access-Control-Allow-Origin: *` and `Cache-Control: no-store`. |

`main.c` stays the composition root, following the template's pattern: Iris/OTA first, then the UI, then networking and the detector. A failure in any later stage logs and leaves Vibe Mode RPC reachable instead of aborting.

### D4. Cross-thread hand-off to the UI
The detector writes results into the store under a mutex. The GSP controller reads it from a 100 ms `esp_gsp_timer` on the UI loop and copies a value snapshot.
- **Why**: GSP callbacks and setters belong to the UI loop. A single owner per piece of state avoids locking inside the controller and follows the template's threading notes.
- **In the simulator**: the host adapter supplies a mock source with the same `pothole_source_read()` signature. It plays a scripted sequence (connecting → scanning → pothole 0.83 → miss → pothole → clear → error) on a loop, which covers the `pothole-alert-ui` scenarios without hardware.

### D5. Frame size and bandwidth
Capture at the sensor's default resolution, then encode JPEG at quality ~60. If the base64 payload goes above ~120 KB, take the next smaller sensor mode in sdkconfig (target ≤ 640×480). The latest-frame buffer is in PSRAM, about 2 × 100 KB.
- **Why**: Upload time per inference stays under ~1 s on venue Wi-Fi, and Roboflow resizes to the model's input anyway.

### D6. Secrets
`components/pothole_detector/secrets.h` is gitignored, and `secrets.example.h` is tracked. CMake fails with a clear message if `secrets.h` is missing. The key is never logged or served. The detector redacts the query string in error logs.
- **Why**: This is the fastest secret path to do correctly in a hackathon, and it satisfies the spec's "not committed / not leaked" scenarios. The trade-off is that the key ends up in the firmware binary, which is acceptable for a prototype and noted below.

### D7. Camera-first screen
The user wants the camera to be the main visual so testers can see it's actually working. The scene is a full-screen GSP **Canvas**: an `image` object of 480×480 at (0,0), with `codec: "lossless"` and `bind: "camera"`, and a dark placeholder PNG. Over it sits a status strip, a `rect` at the bottom with `opacity` about 200, opaque hazard amber during an alert. The strip holds the state headline, the lane-dash strip, and a debug line (preview fps, model ms). All text stays inside the R60 visible area.
- **Device producer**: a `camera_preview` task borrows each UYVY camera frame. The PPA SRM scales, center-crops, and converts it to RGB565 480×480 in one of two PSRAM buffers (2 × 460,800 B). The task then draws the current boxes with `pothole_overlay_draw()`, maps model-frame coordinates to preview coordinates, and calls `esp_gsp_canvas_try_push()`. The release callback returns the buffer, and a frame is dropped when both buffers are busy. The camera frame is returned before the PPA output is used, following the camera README's ownership rules. It shares the same camera stream as the JPEG capture for inference (one camera consumer, two outputs).
- **Boxes**: drawn into the pixels rather than as GSP objects. A variable number of boxes moving every frame is simpler and cheaper as a few rectangle fills, and it keeps boxes aligned with the frame they're drawn on. Boxes come from the latest result and are hidden after 3 s (staleness).
- **Simulator**: the host adapter registers a Canvas draw callback that renders bundled mock road frames (raw RGB565 assets compiled into the host build), with the same `pothole_overlay_draw()` boxes, at about 15 fps. This keeps preview, boxes, and overlay testable without hardware.
- **Alternatives**: Direct LCD drawing outside GSP (as in `camera_lcd_preview`) would fight GSP for the panel. GSP-object boxes would need a pool of positioned rects with per-frame position updates. A status-only screen was the original plan, but the user wants to see the camera.
- **Fallback**: if the camera fails to open, the Canvas keeps its dark placeholder and a "Camera not detected" label is shown.

## Risks / Trade-offs

- [Venue Wi-Fi isolates clients, so the laptop can't reach the device] → Use a phone hotspot for both the device and the laptop, and provision those credentials in Vibe Mode ahead of time.
- [No internet or a Roboflow outage at demo time] → Record a backup demo video early, once the end-to-end path works. The UI shows Error clearly instead of hanging.
- [Hosted model accuracy on printed/screen photos] → Test 2–3 Universe models in the first 15 minutes with `curl` on the actual demo images, keep the best one, and tune the threshold (default 0.5).
- [Camera module is SC101IOT, not OV3640, or Kconfig autodetect differs] → Copy the camera Kconfig block from `wifi_http_cam`, confirm the sensor in the boot log first, and fall back to the other sensor's Kconfig.
- [Preview frame rate too low with PPA, GSP compositing, and TLS all competing] → Accept 10 fps as the floor. Drop to 320×320 Canvas scaled ×1.5 if needed (GSP frame submission supports scaling). The debug line makes the frame rate visible.
- [Camera frames time out once Wi-Fi is up (observed on device)] → Resolved by disabling `CONFIG_SPIRAM_XIP_FROM_PSRAM` (the BSP `wifi_http_cam` example does the same): with code executing from PSRAM, Wi-Fi plus DVP DMA starved the camera. Verified: camera 13–15 fps with Wi-Fi online.
- [Inference input differs from the screen] → Implemented by JPEG-encoding the clean 480×480 preview frame (before boxes) instead of a separate raw-camera JPEG, so model boxes map 1:1 onto the screen despite the sensor's 270° mounting.
- [TLS memory pressure next to the camera and GSP] → Use the mbedTLS certificate bundle and put TLS buffers in PSRAM. Run one HTTPS request at a time (the spec already requires that).
- [Serial permissions reset after every device reboot, which breaks `mosaico.py` device checks] → Add a udev rule or `uucp` group membership before the session. The one-off `chmod` doesn't survive re-enumeration.
- [The API key is embedded in the firmware binary] → Accepted for the prototype. Rotate the key after the hackathon.
- [Canvas gets tainted and captureStream fails] → The device sends CORS headers, and the relay fetches with `mode: "cors"`, then uses `createImageBitmap` instead of a cross-origin `<img>`.
- [2-hour budget overruns] → Order the tasks so every milestone is demoable: (1) device detection with results on screen, (2) device endpoints + local relay preview, (3) Agora publish + viewer, (4) alert tone and polish.

## Migration Plan

New project only, nothing to migrate. Install with `python mosaico.py iris system-update --project projects/pothole_cam`. To roll back, run `system-update` with `projects/my_app`, or use Vibe Mode. The retained partition prefix doesn't change.

## Open Questions

- Which Roboflow Universe pothole model and version to use as the default. It's decided by quick testing during setup and only changes a Kconfig string.
- Whether the Agora project is in testing mode or needs a temporary token. Either way works with the relay's credential inputs.
