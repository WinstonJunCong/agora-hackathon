# Tasks

Prerequisite: `add-pothole-detection-prototype` is implemented (`projects/pothole_cam` builds, installs, and shows camera detections). Paths below are relative to `esp-mosaico-vibe/projects/pothole_cam/` unless noted.

## 1. Mock portal (laptop, Node)

- [ ] 1.1 Scaffold `mock-portal/` (`package.json` with `type: module`, `tsconfig.json`, Express 5, multer 2, Zod 4, express-rate-limit, tsx, Vitest, Supertest; scripts `dev`, `test`, `device:create`) and `.gitignore` for `node_modules/` and `data/`. Verify `npm install` and `npm test` (empty suite) succeed, and `git check-ignore mock-portal/data` matches
- [ ] 1.2 Copy the portal's `DeviceReportData` / `HeartbeatData` Zod schemas verbatim from `Docs/2026-11-28-plan-1-backend-ingestion.md` Task 2 into `src/device-report.ts`, with its tests. Verify `npm test` passes the copied schema tests
- [ ] 1.3 Implement `npm run device:create -- --name NAME` (32-byte base64url key printed once, SHA-256 hash in `data/devices.json`) and `X-Device-Key` auth with a constant-time compare. Verify with a Supertest test: a known key passes, and a missing or unknown key gets 401 with the portal error format
- [ ] 1.4 Implement `POST /api/v1/device/reports` (multer 2 MB → 413, photo JPEG/PNG magic bytes, Zod validation → 400 `VALIDATION_ERROR` with `fields`, dedupe on `(device, clientReportId)` → 200 with the original ids, otherwise 201 `{reportId, potholeId, isNewPothole: true}`), `POST /api/v1/device/heartbeat` → 204, a 60/min/device limit → 429 with `Retry-After`, and JSONL + photo persistence in `data/`. Verify with Supertest tests covering every `mock-portal` spec scenario, including dedupe after a restart (new app instance on the same `data/`)
- [ ] 1.5 Add `POST /admin/outage?on=1|0` (reports → 503 while on), the viewer `GET /` (newest first, photo, trigger, time, coordinates ± accuracy, OpenStreetMap link, peak g, 3 s refresh from `GET /api/reports`), and `GET /photos/:id`. Verify with tests for outage mode, then manually: the Plan 1 smoke-test `curl` (port 8080) shows a report with a working photo and map link
- [ ] 1.6 Write `mock-portal/README.md` covering install, `npm run dev`, key creation, outage toggle, and a contract checklist mapped to `Docs/2026-11-28-pothole-portal-design.md` §5 for the later real-portal switch. Verify the README commands run as written on a clean checkout

## 2. Hardware bring-up for audio + IMU alongside the camera

- [ ] 2.1 Add `espressif/esp-sr` and the BSP audio/IMU dependencies, and change `partitions.csv` per design D4 (`main_app` 0x6F0000, `model` 0x900000/6 MB, prefix and `ui_apps` unchanged). Verify `idf.py reconfigure` succeeds and `idf.py partition-table` prints the new layout with the prefix identical to `product_contract.json`
- [ ] 2.2 Declare `srmodels.bin` as a System Update data label targeting `model` (`MOSAICO_SYSTEM_UPDATE_DATA_LABELS`, IMAGE/TARGET properties), with Kconfig selecting only `mn7_en` (no WakeNet). Verify the build output's `pothole_cam-system-update.irisfw` manifest (`--verbose`) lists the model image, and record its size against the 6 MB partition
- [ ] 2.3 Bring up the camera, ES8311 (play the embedded prompt clip), and BMI270 (±8 g at 200 Hz) together in the app, before any feature logic. Verify with `iris system-update`, then `iris device-status` healthy, and `iris logs` showing steady camera frames, audible prompt playback, and accel readings, all at the same time

## 3. Bump trigger and confirmation flow

- [ ] 3.1 Implement the pure `confirm_state` machine (Idle → Prompting → Listening → Confirmed/Rejected/TimedOut → Cooldown) with host unit tests covering every `bump-confirmation` scenario (yes, no, tap, timeout, second bump during prompt, bump after cooldown, voice unavailable). Verify the tests pass on the host
- [ ] 3.2 Add the GSP confirmation overlay (question, Yes/No buttons, countdown, voice-unavailable hint, "Reported ✓" toast) and the simulator "inject bump" mock event. Verify in `project sim --interactive` that a mocked bump shows the prompt, a No click dismisses it, and a timeout dismisses it
- [ ] 3.3 Implement the `bump_trigger` sampler (|a| − 1 g ≥ threshold, peak g + axis, borrow the latest camera JPEG at trigger time). Verify by tapping or dropping the board onto a cushion: `iris logs` shows a bump event with peak g, and gentle handling below threshold shows none
- [ ] 3.4 Implement voice: play the prompt, then run AFE + MultiNet `mn7_en` with `yes/yeah` and `no/nope` for 6 s after playback ends, play the acknowledgement on yes, and fall back to touch if init fails. Verify on device that saying "yes" confirms, "no" rejects, and silence times out, each in 4 of 5 attempts at arm's length in a quiet room. Record the results in the README

## 4. Mock location

- [ ] 4.1 Implement the `location_source` interface (`location_get()` with lat, lng, accuracyM, optional heading/speed, and the `source` enum) and the mock implementation driven by Kconfig `POTHOLE_MOCK_LAT/LNG/ACCURACY_M/JITTER_M` (defaults 3.1390 / 101.6869 / 5 / 0) with range validation. Verify with host unit tests: default values are returned, 5 m jitter stays within radius and varies, and an invalid latitude is rejected
- [ ] 4.2 Add the "Location: MOCK" indicator to the GSP status area (and to the simulator mock source). Verify in `project sim` and on the device screen that the indicator is visible

## 5. Report client

- [ ] 5.1 Implement report building (UUID v4, `capturedAt` from SNTP or null, trigger, gps from `location_get()`, accel, firmwareVersion) and the bounded PSRAM queue (20, oldest-first, drop-oldest logged). Verify with host unit tests for queue order and overflow, and by POSTing a sample of the built JSON to the mock: 201, which proves it passes the portal's Zod schema
- [ ] 5.2 Implement the multipart submission and response handling per the spec (201/200 delivered, 400/413 drop, 401 pause + screen error, 429 `Retry-After`, 5xx/network backoff 2/5/15/30/60 s with the same `clientReportId`), plus a 5 min heartbeat. Verify against the mock: a confirmed bump appears in the viewer with the mock coordinates, outage mode keeps it queued, turning outage off delivers it once (no duplicate in the viewer), and a wrong key shows the device-key error
- [ ] 5.3 Hook up `VISION` reports on change 1's camera cleared → active edge (one per event). Verify that showing a pothole image for 10 s produces exactly one VISION report in the viewer
- [ ] 5.4 Check for secret leaks. Verify that `iris logs`, `curl` of all device endpoints, and `git grep` of tracked files contain no device key

## 6. End-to-end rehearsal

- [ ] 6.1 Run the full demo on the hotspot network: bump → spoken "yes" → report in the mock viewer with photo and mock location. Then camera pothole → VISION report. Then outage → recovery. Verify by running the sequence twice without restarts, and note any gaps in the README
- [ ] 6.2 Commit to the fork (`origin` = `WinstonJunCong/agora-hackathon`) with no keys, `data/`, or `node_modules/`. Verify `git status` is clean, and `git log -p` contains no device key or Roboflow key

## Workflow follow-up

- Share the contract checklist and open questions (detection confidence, rider-confirmed flag, flash queue) with the portal team (`razifauzi/pothole-dashboard`).
- Plan a follow-up change for real geolocation (phone GPS over the hotspot + IP fallback, per design D5's deferred notes) before sending reports to the real portal.
- When their Plan 1 server is reachable, swap the copied schema for `@pothole/shared`, switch `POTHOLE_PORTAL_BASE_URL` and `POTHOLE_DEVICE_KEY`, then re-run task 5.2's checks against it.
- Archive this change after the demo, once its specs reflect what was built.
