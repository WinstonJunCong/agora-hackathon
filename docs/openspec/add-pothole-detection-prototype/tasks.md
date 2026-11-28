# Tasks

Time budget is about 2 hours 20 minutes (the camera-first screen added about 20). Each group ends on something you can demo, so stopping early still leaves a working prototype.

## 1. Accounts, model choice, and project scaffold (~15 min)

- [x] 1.1 Fix serial access permanently (add the user to `uucp` or add a udev rule for `303a:4002`, then re-login). Verify `python mosaico.py iris device-status` reads live identity without a manual `chmod`
- [x] 1.2 Confirm the earlier `my_app` install is healthy (`iris device-status` shows the app running, not `outcome_unknown`). Verify the boot ID changed and firmware mode is the application
- [x] 1.3 Get a Roboflow API key and `curl` 2–3 Universe pothole models with 3 demo images (pothole and no-pothole). Verify by recording the chosen `model/version` and threshold in `projects/pothole_cam/README.md`
- [x] 1.4 Create an Agora project (testing mode, or note that it needs a temporary token) and record its App ID only in the gitignored `web/config.js`. Verify `git status` doesn't list `config.js`
- [x] 1.5 Run `python mosaico.py project init pothole_cam --dry-run`, then without `--dry-run`. Verify `projects/pothole_cam` exists with its own git repo and the template's `partitions.csv` unchanged
- [x] 1.6 Add `.gitignore` entries for `components/pothole_detector/secrets.h` and `web/config.js`, plus tracked `secrets.example.h` and `config.example.js` placeholders. Verify `git check-ignore` matches both secret paths

## 2. UI controller and simulator (~35 min)

- [x] 2.1 Rename `app_hello` to `app_pothole` and author the camera-first scene `ui/main.json` per design D7: a full-screen 480×480 Canvas image (`codec: "lossless"`, `bind: "camera"`, dark placeholder PNG), a "Camera not detected" label, and a bottom status strip (semi-opaque `rect`, amber alert variant) with the state headline, count + confidence %, event total, error reason, lane-dash strip, and debug line, all inside the R60 visible area. Verify `python mosaico.py project sim --project projects/pothole_cam --headless --duration 3` exits 0
- [x] 2.2 Implement the pure `pothole_state` machine (states, 2 s hold time, event counter counting only cleared→active edges, threshold filtering). Verify with host unit tests covering every `pothole-alert-ui` scenario (single/multiple pothole, one missed frame within hold, clear after hold, sustained pothole counts once, error, offline)
- [x] 2.3 Implement the GSP binding: a 100 ms timer reads `pothole_source_read()`, feeds the state machine, and applies the state, debug readout (fps, model ms or a dash), and lane-dash step to the scene. Verify `app_pothole_read()` reports no `last_error` after a simulator run
- [ ] 2.4 Implement the host mock source in `host/platform_pc.c` that plays the scripted sequence from design D4, plus a Canvas draw callback that renders bundled mock road frames at about 15 fps with `pothole_overlay_draw()` boxes (design D7). Verify interactively (`project sim --interactive`) that each state appears over the moving preview with the right count, %, and boxes, and capture a screenshot for the README
- [x] 2.5 Implement the pure `pothole_overlay_draw()` (RGB565 box outlines + confidence tag, model-frame → preview coordinate mapping with center-crop, clipping at edges, 3 s staleness) with host unit tests for mapping, clipping, threshold filtering, and stale results. Verify the tests pass on the host

## 3. Device networking, preview, and detection (~45 min)

- [x] 3.1 Add the `mosaico_module_camera` dependency and the camera Kconfig block (from `wifi_http_cam`) to `sdkconfig.defaults`, keeping the console off USB Serial/JTAG. Verify `idf.py -C projects/pothole_cam -D IDF_TARGET=esp32s31 reconfigure` succeeds and the build logs show the camera component
- [x] 3.2 Implement `app_net`: STA connect from `app_config_load_wifi()`, reconnect with backoff, and an online/offline flag. Verify on device (`iris logs`) that it gets an IP, and that unconfigured Wi-Fi shows the Offline screen
- [x] 3.3 Implement the capture task (UYVY → HW JPEG q≈60 into a PSRAM double buffer, frame return discipline from the camera README). Verify the logs report a steady frame rate and JPEG size ≤ ~120 KB at the chosen resolution
- [x] 3.4 Implement the `camera_preview` producer (design D7): PPA scale/center-crop/convert UYVY → RGB565 480×480 into two PSRAM buffers, draw boxes with `pothole_overlay_draw()`, `esp_gsp_canvas_try_push()` with release-callback buffer return, drop frames when both buffers are busy, and fps measurement. Verify on device that `python mosaico.py iris screenshot <out.png> --json` shows the live camera full-screen, the debug line reads ≥10 fps, and unplugging the camera module shows "Camera not detected"
- [ ] 3.5 Implement the inference task: one in-flight HTTPS POST at most, ≥1 s interval, cert bundle verification, cJSON parse into top-left boxes, threshold filter, error classification (timeout / unreachable / unauthorized), and request time in ms. Verify in the logs that the demo pothole image yields count ≥1, the clear-road image yields 0, and a wrong key yields the "check API key" error with the key redacted
- [x] 3.6 Implement the real `pothole_source_read()` over the mutex-protected latest-result store and wire it into `main.c` after UI start (later-stage failures log and keep Vibe Mode reachable). Verify with `python mosaico.py iris system-update --project projects/pothole_cam`, then check that `iris device-status` shows the app healthy and the physical screen shows the live preview with a box over the pothole and switches Scanning ↔ Pothole when you show and hide the demo image
- [ ] 3.7 Record the backup demo video of the device screen reacting to the images (milestone 1 is demoable)

## 4. Device local HTTP endpoints (~15 min)

- [x] 4.1 Implement `pothole_http` with `/frame.jpg` and `/detections.json` (status, count, detections, frame size, timestamp) with `Access-Control-Allow-Origin: *` and `Cache-Control: no-store`. Verify `curl -i http://<device-ip>/detections.json` shows the JSON and CORS headers, and `curl -o f.jpg http://<device-ip>/frame.jpg` saves a valid JPEG
- [x] 4.2 Confirm no secret leaks. Verify that `curl` on both endpoints and a grep of `iris logs` output don't contain the API key

## 5. Agora relay and viewer (~25 min)

- [x] 5.1 Build `web/relay.html`: device address input with reachable/unreachable status and auto-retry, frame polling through `fetch` + `createImageBitmap`, canvas drawing of boxes, labels, and the status banner with a 3 s staleness rule. Verify with `python3 -m http.server` on localhost that boxes line up with the device detections and the banner goes stale when you unplug the device
- [x] 5.2 Add Agora publish: `createClient({mode:"live"})`, host role, `createCustomVideoTrack(canvas.captureStream(15))`, a mixed WebAudio audio track (mic + alert oscillator on cleared→active edges), Go Live / Stop controls, and error display. Verify that Go Live shows the live indicator, a bad App ID shows the Agora error, and Stop releases the mic (the browser mic indicator turns off)
- [x] 5.3 Build `web/viewer.html`: audience role, a waiting state, and autoplay when the host publishes. Verify on a second device (phone or another browser) that annotated video and audio arrive within a few seconds, including when the viewer joins before the relay
- [x] 5.4 Handle a denied microphone: publish video + alert tones only and show "mic unavailable". Verify by denying mic permission in the browser and confirming viewers still hear the tone

## 6. End-to-end rehearsal (~5 min)

- [ ] 6.1 Run the full demo on the hotspot network: device scans demo images → screen alerts → relay draws boxes → viewer on a phone sees and hears it. Verify by running through the demo script twice without restarting anything, and note any gaps in the README
- [ ] 6.2 Commit the tracked source to the fork (`origin` = `WinstonJunCong/agora-hackathon`), keeping secrets out. Verify `git status` is clean, and that `git log -p` doesn't contain the Roboflow key or the Agora App ID/token

## Workflow follow-up

- After the hackathon, rotate the Roboflow API key and the Agora credentials, since the key is embedded in the demo firmware.
- Archive this change after the demo once the specs reflect what was actually built.
