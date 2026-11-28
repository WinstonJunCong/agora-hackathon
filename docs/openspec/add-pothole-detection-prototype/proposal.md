# Proposal

## Why

For the Agora hackathon we need a working pothole-detection demo on the ESP-Mosaico Vision Combo Kit (ESP32-S31 + camera subboard + 480×480 AMOLED), with live video and voice shared through Agora — and only about 2 hours of build time. Research ruled out the two "native" paths in that time box: there is no pretrained pothole model for ESP-DL (training one with esp-detection + ESP-PPQ is too slow), and Agora's device SDKs don't cover this board yet (the IoT/RTSA SDK ships prebuilt libraries with no ESP32-S31 build, and Espressif's `agora_demo` is audio-only and targets ESP32-S3-Korvo only). This change scopes a prototype that uses only proven pieces.

## What Changes

- New ESP-Mosaico application `projects/pothole_cam`, created from the workspace Hello World template so it keeps the retained Vibe Mode partition contract and installs through `python mosaico.py`.
- The device captures camera frames (UYVY → hardware JPEG, the same as the BSP `wifi_http_cam` example), joins Wi-Fi in station mode using the credentials provisioned in Vibe Mode, and sends sampled frames over HTTPS to a hosted pothole model (Roboflow serverless inference).
- The device keeps the latest detection result (pothole count, top confidence, bounding boxes, timestamp) and shows it on a GSP screen: scanning / pothole detected / offline / error states. The UI controller is shared with the native simulator, so screen states can be checked with mocked results.
- The device serves the latest JPEG and detection JSON over its local HTTP server, with CORS headers so a browser can read them.
- New browser relay page (static HTML + Agora Web SDK, run on the presenter laptop). It pulls frames and detections from the device, draws boxes on a canvas, and publishes the annotated canvas as an Agora video track plus laptop-mic audio and an alert tone into an Agora RTC channel.
- A viewer page joins the same channel to watch the annotated stream and hear the audio remotely.
- Demo mode: the camera points at pothole images/video on a screen or in print. No GPS and no vehicle mounting.
- Secrets (Roboflow API key, Agora App ID/token) stay out of version control.

## Capabilities

### New Capabilities

- `pothole-detection`: Device-side frame capture, sampling, hosted-model inference over HTTPS, confidence filtering, and publishing the latest detection result (on-device state and local HTTP endpoints).
- `pothole-alert-ui`: The on-device GSP screen that shows detection status and alerts, including connectivity and error states, validated in the native simulator.
- `agora-live-relay`: The browser relay that turns device frames and detections into an annotated Agora RTC video + audio stream, plus the viewer page that receives it.

### Modified Capabilities

(none; no existing specs)

## Impact

- **New code**: `esp-mosaico-vibe/projects/pothole_cam/` (firmware, GSP scene, host simulator adapter) and a `web/` relay+viewer inside that project.
- **Dependencies**: BSP `mosaico_module_camera`; ESP-IDF `esp_http_client`, `esp_http_server`, `esp_wifi`, `cJSON`, mbedTLS certificate bundle; Agora Web SDK (`agora-rtc-sdk-ng`) loaded from a CDN in the relay page.
- **External services**: Roboflow serverless inference (free-tier API key, internet needed at the venue); Agora RTC (App ID; testing-mode App ID or temporary token).
- **Hardware/console**: Camera D2 shares the USB Serial/JTAG pad, so the console stays on UART. ESP-Iris keeps High-Speed USB for installation and logs.
- **Out of scope**: on-device ML inference, Agora SDK on the device, the Conversational AI agent, GPS/mapping, persistence of reports, and production security.
