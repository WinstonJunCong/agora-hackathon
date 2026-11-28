# Design

## Context

- Motivation and scope: see `proposal.md`. Required behavior: see the four specs in this change.
- **Builds on `add-pothole-detection-prototype`** (not yet implemented). That change provides `projects/pothole_cam`: the GSP UI controller with the simulator mock source, Wi-Fi STA from Vibe Mode credentials, the camera capture task with a PSRAM latest-JPEG double buffer, the camera pothole event (cleared → active edge), and the device HTTP server (`pothole_http`). This change adds to those pieces. It does not fork them.
- **Portal contract**: `Docs/2026-11-28-pothole-portal-design.md` §5 (device API) and `Docs/2026-11-28-plan-1-backend-ingestion.md` (Zod schema `DeviceReportData`, README firmware rules). The portal team works in parallel in `razifauzi/pothole-dashboard`. Their server isn't reachable yet, hence the mock.
- **Hardware facts from the BSP**:
  - BMI270 through `bsp_imu_init/start/get_accel()`, with a default config of 100 Hz ODR and ±4 g range. The `imu_gesture` example detects shakes with a 1.6 g delta.
  - ES8311 codec through `bsp_audio_init()`. The `voice_wake_cmd` example runs esp-sr AFE + MultiNet with a 6 MB `model` SPIFFS partition.
  - esp-sr supports the ESP32-S31, but its only English MultiNet model is `mn7_en`. esp-sr TTS is Chinese-only (Xiaole).
- **Partition contract**: `product_contract.json` fixes the immutable prefix (otadata..coredump, ending at 0x200000) and `application_region_start` = 0x200000. The app region (`nvs`, `main_app`, `ui_apps`) belongs to the app. Layout changes go through `iris system-update`, and extra data images are declared through `MOSAICO_SYSTEM_UPDATE_DATA_LABELS` with per-label IMAGE/TARGET properties (`application-integration.md`).
- **Connectivity**: the device's Vibe Mode Wi-Fi credentials point at the rider's phone hotspot (or the venue network the laptop is on). The device needs to reach the laptop running the mock portal over that network.
- **Tooling on this machine**: Node v26 / npm 11 are installed. The portal team targets Node 22, Express 5, TypeScript, Zod 4, multer 2, Vitest, and Supertest (Plan 1).

## Goals / Non-Goals

**Goals:**
- The firmware's report client is contract-exact from day one, so switching from the mock to the real portal only means changing the URL and key.
- The voice confirmation runs entirely on the device and offline, with touch as a fallback that always works.
- Every new piece can be exercised on its own: the IMU trigger by shaking the board, voice by speaking, reporting against the mock with failure injection, and the UI in the simulator.

**Non-Goals:**
- Real geolocation. Phone GPS over the hotspot (e.g. GPSLogger pushing to a device `/location` endpoint) and an IP-geolocation fallback were considered and deferred. The location-source interface (D5) is where they plug in later.
- A persistent (flash) report queue. The RAM queue survives offline periods but not reboots, which is noted for the portal team.
- Measuring pothole size (`measurement` is omitted), battery reporting if the BSP battery gauge isn't trivial to read, and the real portal's grouping, AI, and UI.

## Decisions

### D1. Mock portal in Node, mirroring the real contract
`projects/pothole_cam/mock-portal/` is a small Node 22+ / TypeScript package (run with `tsx`, no build step) using Express 5, `multer` 2 (in-memory uploads, 2 MB limit), Zod 4, and `express-rate-limit`. It serves:
- `POST /api/v1/device/reports` and `POST /api/v1/device/heartbeat`, per the portal contract
- `GET /` (viewer), `GET /api/reports` (JSON for the viewer), and `GET /photos/:id`
- `POST /admin/outage?on=1|0` (failure injection)

Storage is `data/reports.jsonl` plus `data/photos/` (gitignored). The `potholeId` is a fresh UUID per report (no grouping). Errors use the portal format `{error:{code,message,fields}}`.
- **Schema**: `src/device-report.ts` copies the portal's `DeviceReportData` and `HeartbeatData` Zod schemas verbatim from Plan 1 Task 2 (UUID `clientReportId`, `capturedAt` ISO with offset or null, `trigger` default `ACCEL_SPIKE`, gps ranges, `headingDeg` < 360, confidence 0–1). When the portal repo is reachable, replace the copy with their `@pothole/shared` package.
- **Keys**: `npm run device:create -- --name "Kit 1"` prints a 32-byte base64url key once and stores its SHA-256 hash in `data/devices.json`. Requests are checked with a constant-time compare. This mirrors the portal's `device:create` and key-hashing rules.
- **Tests**: Vitest + Supertest, matching the portal team's tooling. Run them with `npm test`.
- **Why**: The portal team is on Node/Express/TS/Zod. Sharing the stack (and the exact Zod schema) means validation matches theirs by construction, the code reads familiar to that team, and the later swap is trivial.
- **Alternatives**: A Python stdlib stub has zero install, but it duplicates the validation rules by hand and is a different stack from the portal. Running the portal team's Plan 1 server when it's ready is a later swap needing only the URL and key. A generic echo endpoint wouldn't exercise the device's retry, dedupe, and 429 logic.

### D2. Bump trigger on BMI270
Reconfigure the IMU to ±8 g at 200 Hz so pothole spikes don't clip at ±4 g and short impacts aren't missed at 100 Hz. A `bump_trigger` task samples the accelerometer and computes |a| − 1 g. A bump event fires when that crosses the threshold (default 1.8 g, configurable). The axis is the component with the largest deviation. At the trigger moment it borrows a copy of the latest camera JPEG from the capture double buffer (change 1). Cooldown and "prompt active" suppression live in the confirmation state machine, not in the sampler.
- **Alternatives**: The BMI270 hardware any-motion/high-g interrupt has lower power use but is harder to tune in the time available. Polling is enough for a powered device.

### D3. Voice: prerecorded prompt + esp-sr MultiNet `mn7_en`, no wake word
- **Prompt and acknowledgement**: two short 16 kHz mono PCM clips ("Was that a pothole? Say yes or no." and "Thanks, reported.", about 3 s and 1.5 s, roughly 150 KB) are embedded in the app with `EMBED_FILES` and played through the ES8311.
- **Recognition**: esp-sr AFE (with AEC, noise suppression, VAD) feeds MultiNet `mn7_en` with a two-command list: `yes` (plus alias `yeah`) and `no` (plus alias `nope`). WakeNet isn't loaded. The bump event itself starts a fixed listening window (default 6 s), and recognition starts after the prompt finishes playing so the device doesn't hear its own voice.
- **Why**: On-device is what the user chose. esp-sr English MultiNet is officially supported on the S31, while English TTS isn't available, so the prompt has to be recorded audio. Skipping WakeNet saves flash and RAM and makes the interaction simpler.
- **Alternatives**: Phone speech APIs, which the user rejected. Chinese TTS doesn't fit English users. Cloud ASR fails offline.
- **Failure behavior**: if the models or AFE fail to initialize, the confirmation flow keeps working with touch only, and the screen shows a "voice unavailable" hint (see the spec's touch fallback).

### D4. Partition layout for the speech model
Carve a `model` SPIFFS partition out of `main_app`, without touching anything below 0x200000 or the `ui_apps` partition:

| Name | Offset | Size |
| --- | --- | --- |
| nvs | 0x200000 | 0x10000 (unchanged) |
| main_app | 0x210000 | 0x6F0000 (≈7 MB, was 13 MB) |
| model | 0x900000 | 0x600000 (6 MB) |
| ui_apps | 0xF00000 | 0x100000 (unchanged) |

Declare the esp-sr generated `srmodels.bin` as a System Update data label targeting `model`. Then confirm the bundle manifest lists `partition-table.bin`, `ota_0.bin`, `ui_apps.bin`, and the model image before installing.
- **Why**: 6 MB matches the BSP voice example's sizing. A model set with only `mn7_en` (no WakeNet) should be smaller, but this leaves headroom. The app is about 1.3 MB today, and esp-sr libraries add maybe 1–2 MB, so 7 MB is enough.
- **Install**: the first install of this layout must be `iris system-update`, because `app-update` will refuse with `partition_layout_mismatch`, which is expected.

### D5. Location source: mock now, real GPS later
- **Interface**: a `location_source` component exposes one call, `location_get(location_fix_t *out)`, returning lat, lng, accuracyM, optional headingDeg and speedKmh, and a `source` enum (`MOCK` now; `PHONE_GPS` and `IP_ESTIMATE` reserved). The report builder (D6) and the UI indicator call only this.
- **Mock implementation**: Kconfig `POTHOLE_MOCK_LAT`, `POTHOLE_MOCK_LNG` (strings parsed at startup, validated against ±90 and ±180), `POTHOLE_MOCK_ACCURACY_M` (default 5), and `POTHOLE_MOCK_JITTER_M` (default 0, meaning off). Jitter adds a uniform random offset within the radius using `esp_random()`. Heading and speed are left unset. Invalid configuration logs an error and reports pause, matching the spec's invalid-configuration scenario.
- **Default coordinates**: the portal Docs' example point, Kuala Lumpur 3.1390, 101.6869, so reports land where the portal team's simulator and seed data also center (`--center 3.139,101.687`). Set it to the venue before the demo if you like.
- **Why**: The user asked to mock location for now. One interface keeps the report path final, so adding real GPS later is a new implementation of `location_get()` plus whatever ingest it needs, with no change to reporting.
- **Deferred design notes (for the follow-up)**: phone GPS via GPSLogger pushing `GET /location?lat&lng&acc&spd&dir` to the device over the hotspot (it avoids browser secure-context limits), and an IP-geolocation fallback reported with accuracyM ≥ 1000 so the portal marks it low-confidence (`gpsAccuracyM > 25`).

### D6. Report client
- **`report_queue`**: a bounded ring of 20 entries in PSRAM, each with the JSON data string and a JPEG copy (≤ 200 KB at q≈60). Oldest-first sending, with drop-oldest when full (logged).
- **`report_client` task**: takes the head of the queue → `esp_http_client` multipart POST (fixed boundary, `photo` part `image/jpeg` + `data` part `application/json`) → handles the status codes exactly as the spec says. Backoff is 2, 5, 15, 30, then 60 s (capped). 429 honors `Retry-After`. 401 pauses sending until reboot or reconfiguration.
- **IDs and time**: a UUID v4 from `esp_random()`, generated once when the report is created. SNTP (`pool.ntp.org`) starts once Wi-Fi is up, and `capturedAt` is null until time is synced.
- **Heartbeat**: every 5 min while online, with `{firmwareVersion, queuedReports}`.
- **Config**: Kconfig `POTHOLE_PORTAL_BASE_URL` (default placeholder `http://192.168.43.100:8080`, set per environment). The device key goes in the same gitignored `secrets.h` as the Roboflow key (change 1, D6), as `POTHOLE_DEVICE_KEY`.
- **HTTP vs HTTPS**: the mock runs plain HTTP on the laptop. The real portal will be HTTPS (Traefik + Let's Encrypt), and the client already uses the certificate bundle for HTTPS URLs, so no code change is needed when switching.

### D7. Confirmation state machine and UI
A pure C `confirm_state` (shared by the device and the simulator, same pattern as change 1's `pothole_state`) runs Idle → Prompting(audio playing) → Listening(countdown) → Confirmed/Rejected/Timed-out → Cooldown → Idle. Inputs are bump events, recognized words, taps, and ticks. Its outputs drive the GSP overlay panel (question, Yes/No buttons, countdown, voice-unavailable hint, "Reported ✓" toast) and emit `report_create(ACCEL_SPIKE, bump)` on confirmation.

Camera `VISION` reports skip this flow and are created directly on change 1's cleared → active edge.

The simulator host adapter gets an "inject bump" control, a scripted event in the mock source, so the overlay can be checked without hardware.

### D8. Concurrency and memory
Tasks: capture (change 1), inference (change 1), bump sampler, audio/AFE (fetch + detect), report client, HTTP server, and the GSP UI loop. Hand-off goes through small mutex-protected mailboxes or queues read by the UI timer, the same rule as change 1's D4.

esp-sr AFE + MultiNet buffers go in PSRAM. The audio pipeline starts only during a prompt (create AFE and MultiNet on the first bump, keep them alive afterwards) so it doesn't compete with TLS and camera buffers at boot.

## Risks / Trade-offs

- [`mn7_en` misrecognizes "yes"/"no" in noise, or the model doesn't fit] → Touch fallback is always on screen. Tune the MultiNet detection threshold. If the model image is over 6 MB, drop AFE features (keep only VAD + NS) before growing the partition.
- [Speaker audio leaks into the mic, causing a false "yes"] → Start listening only after playback ends. AEC is enabled in AFE.
- [Camera, ES8311 I2S, and IMU I2C contend for pins or DMA] → The first integration task brings all three up together in a minimal build and checks frames, audio, and accel at the same time before any feature logic. The BSP examples show each one working separately.
- [Shrinking `main_app` breaks an existing install] → Expected: `system-update` reinstalls the full layout, and Vibe Mode is untouched. Record the bundle manifest before installing.
- [Mock coordinates get mistaken for real data once the real portal is connected] → The screen shows "Location: MOCK". Before pointing at the real portal, either switch to a real location source or tell the portal team, so mock reports aren't mixed with field data.
- [The device can't reach the laptop's mock portal (client isolation, wrong IP)] → Use the phone hotspot for both. Show the configured portal URL and the last submit result on screen. The laptop's IP goes in `POTHOLE_PORTAL_BASE_URL`.
- [A RAM queue loses reports on reboot] → Accepted for the prototype. The portal contract recommends a flash queue, which is listed as a follow-up.
- [Contract drift while the portal team iterates] → The mock uses a verbatim copy of their `DeviceReportData` Zod schema. Re-sync it (or switch to `@pothole/shared`) before switching to the real portal, and keep a contract checklist in the mock README.
- [The device key lands in the firmware binary] → Same accepted risk as the Roboflow key in change 1. Rotate it after the hackathon.

## Migration Plan

1. Implement after `add-pothole-detection-prototype` is working.
2. The first install of the new layout uses `python mosaico.py iris system-update --project projects/pothole_cam`. Later code-only changes can use `app-update`.
3. To roll back, reinstall change 1's build with `system-update` (its original layout), or use Vibe Mode.
4. **Switch to the real portal**: change `POTHOLE_PORTAL_BASE_URL` and `POTHOLE_DEVICE_KEY` (key from the portal team's `device:create`), rebuild, then `app-update`.

## Open Questions

- Whether the portal team wants camera detection confidence or an explicit "rider confirmed" flag in the report (neither has a field today). Raise it with them. Until then the device sends contract fields only, so this doesn't block the work.
- Exact `srmodels.bin` size with only `mn7_en`. We'll measure it during the build. The 6 MB partition covers the expected range either way.
