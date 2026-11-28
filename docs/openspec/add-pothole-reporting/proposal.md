# Proposal

## Why

Detection alone doesn't help road authorities. The device has to report each pothole with a photo and location so it can be triaged and repaired. A parallel team is building that portal (`Docs/2026-11-28-pothole-portal-design.md`, repo `razifauzi/pothole-dashboard`). Its device API contract is defined, but the server isn't available to us yet. The portal's design also treats the accelerometer spike as the main real-world trigger. A bump alone is ambiguous (speed bump, manhole, pothole), so the device asks the rider by voice whether it was a pothole before reporting.

## What Changes

- **IMU bump trigger**: the on-board BMI270 watches for pothole-like vertical jolts (peak g above a threshold) and opens a confirmation prompt, with a cooldown so one bump doesn't trigger repeated prompts.
- **On-device voice confirmation**: the kit speaker plays a prerecorded English prompt ("Was that a pothole?"), and on-device English speech-command recognition (esp-sr `mn7_en`) listens for "yes"/"no" for a few seconds. The screen shows the same question with Yes/No buttons, so a tap works as a fallback. Yes → report; no or timeout → discard.
- **Camera-triggered reports**: a new pothole event from the camera detection in `add-pothole-detection-prototype` also files a report (trigger `VISION`), with no voice prompt.
- **Report submission per the portal's device contract**: each report has a stable UUID `clientReportId`, a JPEG photo from the moment of the trigger, `capturedAt` (SNTP time), `trigger`, `gps`, and `accel.peakG`. Reports are sent as multipart `POST /api/v1/device/reports` with `X-Device-Key` and handled per the contract's status codes (retry with the same id on 5xx/network errors, wait on 429, drop on 400/413, stop on 401). The device also sends a periodic heartbeat.
- **Mocked location for now**: the kit has no GPS, so reports use a fixed position set in build configuration (with optional jitter), clearly shown as "MOCK" on screen. It sits behind a single location source, so real GPS (for example from the rider's phone over its hotspot) can replace it later without touching report code.
- **Mock portal**: a laptop stub in Node/Express + TypeScript (the portal team's stack) implementing the same device contract (auth, Zod validation, dedupe, size and rate limits). It stores reports and shows them in a simple list with photo and map link. Switching to the real portal later only changes the base URL and device key.
- **Partition layout change in the application region**: a speech-model partition is carved out of `main_app`. The retained Vibe Mode prefix doesn't change, and the install goes through `system-update` (the documented method for layout changes).

## Capabilities

### New Capabilities

- `bump-confirmation`: IMU jolt detection, the voice + touch "was that a pothole?" confirmation flow, timeouts, cooldown, and the confirmation screen.
- `device-location`: the device's single location source for reports. For now it's a configurable mock position with optional jitter and an on-screen "MOCK" indicator.
- `pothole-reporting`: building reports, submitting them per the portal device contract, the in-order retry queue, idempotent ids, and heartbeat.
- `mock-portal`: the stand-in for the portal's device API, used for development and the demo until the real portal is reachable.

### Modified Capabilities

(none. This builds on `pothole-detection` and `pothole-alert-ui` from `add-pothole-detection-prototype`, which isn't archived yet, so there are no main specs to modify. The camera-event hook and the confirmation screen are specified here as new behavior.)

## Impact

- **Depends on** `add-pothole-detection-prototype` being implemented first: it provides the `projects/pothole_cam` app, camera capture buffer, Wi-Fi, GSP UI, and the camera pothole events.
- **Firmware** (`projects/pothole_cam`): new components for IMU trigger, voice prompt/recognition, location, and report client. GSP scene gets a confirmation panel. `partitions.csv` gets a `model` partition, and `main_app` shrinks to fit.
- **Dependencies**: `espressif/esp-sr` (AFE + MultiNet `mn7_en`), BSP ES8311 audio + BMI270 IMU, ESP-IDF SNTP, `esp_http_client` multipart.
- **New tooling**: `projects/pothole_cam/mock-portal/` (Node 22+ / Express / TypeScript / Zod / multer stub server + report list page, tested with Vitest + Supertest) on the presenter laptop.
- **Coordination**: the portal team owns the real contract. The device key is issued with their `device:create` CLI later. Camera detection confidence has no field in the contract today, which is an open item for that team.
- **Out of scope**: real geolocation (phone GPS over the hotspot, IP fallback), persistent offline queue (reports only survive while powered), pothole size measurement, the portal itself, and switching to the production portal.
