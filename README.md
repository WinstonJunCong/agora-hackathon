# Pothole Spotter: an AI dashcam that reports potholes

**Physical AI Hackathon Malaysia 2026: Conversational AI meets Physical AI**
**Track:** Social Impact · **Hardware:** ESP-Mosaico Vision Combo Kit (ESP32-S31 + camera module) · **Agora:** RTC (Web SDK) live broadcast, with Conversational AI voice designed as the next step

Potholes damage vehicles and injure riders, especially motorcyclists. Most still go unreported because reporting means stopping, taking a photo and filling in a form later. Pothole Spotter is an **AI dashcam**: mounted on a car's dashboard, it **sees potholes as you drive**. It **alerts the driver right away** and **streams the annotated view live over Agora**, so city authorities can watch what the car sees, with the detections drawn on, from anywhere. Findings feed the authorities' [Pothole Dashboard](https://github.com/razifauzi/pothole-dashboard), the consumer side of the system, where duplicate reports are grouped into repair tickets.

![Pothole detected on the device](docs/images/device-pothole-alert.png)

*Real device screen: live camera full-screen, a detection box with confidence, an amber "Pothole ahead" alert, an event counter, and a debug readout (camera fps and model latency).*

## What it does

1. **Sees:** the ESP-Mosaico camera module streams live video to the 480×480 screen at 13–15 fps.
2. **Detects:** about once a second the device JPEG-encodes the current frame in hardware and sends it to a hosted pothole-detection model (Roboflow `new-pothole-detection/1`, chosen after comparing six public models; see [model selection](projects/pothole_cam/README.md#pothole-model-hosted-roboflow)).
3. **Alerts:** a pothole turns the status strip hazard-amber with the count and confidence. A box is drawn exactly over the pothole, and an event counter tracks unique sightings.
4. **Shares live, over Agora:** a relay page publishes the annotated video and audio (alert tone plus presenter mic) into an **Agora RTC channel**. Any number of remote viewers watch it live from any network.

## How Agora is used

| Agora product | Where | What it does |
| --- | --- | --- |
| **Agora RTC, Web SDK** (`agora-rtc-sdk-ng` 4.23) | [`web/relay.html`](projects/pothole_cam/web/relay.html) | Joins the channel as **host** in live mode. Publishes a **custom video track** (the device camera frame with detection boxes and status banner drawn on a canvas) and a **custom audio track** (presenter mic mixed with an alert tone on every new pothole). |
| **Agora RTC, Web SDK** | [`web/viewer.html`](projects/pothole_cam/web/viewer.html) | Joins as **audience** and plays the annotated stream and alert audio. It's for a remote inspector or dispatcher, on any network. |
| **Token auth** | `web/config.js` (gitignored) | App ID plus a temporary RTC token. [`web/healthcheck.html`](projects/pothole_cam/web/healthcheck.html) verifies credentials and the channel in one click. |

**Why Agora:** the dashcam rides in a car on a phone hotspot, while the authorities who act on its findings sit in an office. Agora's network turns a moving sensor into a **shared live view with sub-second latency**. Without it, findings would stay on one dashboard screen.

**Next step, already researched and planned:** put the **Agora Conversational AI** voice agent on the device itself, using the prebuilt Agora RTSA SDK for ESP32-S31 from the workshop's reference firmware. Then the device would **ask "Is there a pothole?" through its own speaker** and record the spoken answer, as human-in-the-loop confirmation. The plan is in [`docs/openspec`](docs/openspec) and the [architecture notes](docs/ARCHITECTURE.md#next-agora-conversational-ai-on-the-device).

## Architecture

```mermaid
flowchart LR
  subgraph Device["ESP-Mosaico (ESP32-S31)"]
    CAM[Camera module<br/>SC101IOT] --> PPA[PPA crop/scale/mirror<br/>480x480 RGB565]
    PPA --> UI[GSP UI<br/>live preview + alert strip]
    PPA --> JPEG[HW JPEG]
    JPEG --> INF[Inference task<br/>1 req/s]
    INF -- HTTPS --> RF[(Roboflow hosted<br/>pothole model)]
    RF -- boxes --> STORE[Result store]
    STORE --> UI
    STORE --> HTTP["/frame.jpg<br/>/detections.json"]
  end
  HTTP -- Wi-Fi --> RELAY[relay.html<br/>Agora host]
  RELAY -- "Agora RTC<br/>video + audio" --> SDRTN((Agora SD-RTN))
  SDRTN --> VIEW[viewer.html<br/>remote viewers]
```

Details: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).

## Repository map

| Path | What |
| --- | --- |
| [`projects/pothole_cam/`](projects/pothole_cam) | **The firmware app** (ESP-IDF, GSP UI), plus the web relay and viewer |
| `…/components/app_pothole/` | Display state machine, box overlay and GSP controller (portable: runs on device and in the desktop simulator), with host unit tests |
| `…/components/camera_preview/` | Camera → PPA → full-screen preview, clean-frame JPEG capture |
| `…/components/pothole_infer/` | Hosted-model client (HTTPS, cert bundle, one request in flight) |
| `…/components/pothole_detector/` | Shared latest-result store, plus the Roboflow reply parser (host-tested) |
| `…/components/pothole_http/` | `/frame.jpg`, `/detections.json` (CORS, no secrets) |
| `…/components/app_net/` | Wi-Fi from Vibe Mode credentials, reconnect with backoff |
| `…/web/` | `relay.html`, `viewer.html`, `healthcheck.html`, a mock device for offline testing |
| [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) | Architecture overview and Agora explanation |
| [`docs/openspec/`](docs/openspec) | Spec-driven plans: detection prototype (built), reporting with voice confirmation (planned) |
| `README_UPSTREAM.md`, `submodule/` | ESP-Mosaico Vibe workspace this project is built on |

## Run it

**Device** (ESP-IDF pinned at `7b9cc1ac…`, board in Vibe Mode):

```sh
git submodule update --init submodule/esp-mosaico-utils submodule/esp-mosaico-bsp
cp projects/pothole_cam/components/pothole_infer/secrets.example.h projects/pothole_cam/components/pothole_infer/secrets.h   # add Roboflow key
python mosaico.py iris system-update --project projects/pothole_cam
```

Wi-Fi comes from Vibe Mode settings. Use a network that allows device-to-device traffic, such as a phone hotspot.

**Simulator** (no hardware): `python mosaico.py project sim --project projects/pothole_cam --interactive`

**Agora relay and viewer:**

```sh
cd projects/pothole_cam/web && cp config.example.js config.js   # App ID, token, channel, device address
python3 -m http.server 8765 --bind 127.0.0.1
# open http://127.0.0.1:8765/relay.html → Go live;  viewer: /viewer.html
```

## Verified on real hardware

- Live dashcam view on the device at 13–15 fps, with Wi-Fi and inference running at the same time.
- Hosted detection about once a second (0.8–1.5 s round trip), with boxes drawn exactly on the object.
- Device endpoints reachable over the hotspot, and secret-leak checks pass (logs, endpoints, tracked files).
- Relay live on Agora with the **real device feed**, and the viewer receiving 480×480 annotated video.
- Host tests: display state machine (13 checks), box overlay (10), Roboflow reply parser.

## Honest limits

- Detection runs in the cloud (Roboflow), so it needs internet. The model can be fooled by dark round objects; it flagged a ceiling vent.
- Video reaches Agora through a laptop relay, because ESP32-S31 support for Agora's device SDK is new and was out of scope for today.
- Guest and venue Wi-Fi often isolates devices from each other, so use a phone hotspot for the device and the relay laptop.

## Credits

Built on [ESP-Mosaico Vibe](https://github.com/esp-mosaico/esp-mosaico-vibe) (Espressif), ESP-GSP, Agora Web SDK, and Roboflow Universe (`new-pothole-detection/1` by Smartathon). Test photos are from Wikimedia Commons (CC BY / CC BY-SA) and aren't redistributed here.
