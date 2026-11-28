# app_pothole

Owns the camera-first pothole screen: a full-screen camera Canvas, a status
strip (dark, or hazard amber during an alert), a debug HUD and the lane-dash
scan indicator. The same controller runs on the device and in the simulator.

- `pothole_state.c`: pure display state machine (states, 2 s alert hold,
  cleared-to-active event counter, threshold filtering). No GSP or IDF calls;
  the caller supplies time.
- `pothole_overlay.c`: pure RGB565 drawer for detection boxes and confidence
  tags, mapping model-frame boxes into the center-cropped preview, hidden after
  3 s without a fresh result.
- `app_pothole.c`: GSP controller. A 100 ms GSP timer on the UI loop reads
  `pothole_source_read()`, feeds the state machine and updates only changed
  scene bindings.
- `host/`: simulator adapter with a scripted mock source and a procedurally
  drawn road preview on the camera Canvas.

`pothole_source_read()` is declared in `include/pothole_source.h` and implemented
by the device detector (`components/pothole_detector`) or the Host adapter. It
returns a value copy and must be safe to call from the UI loop.

```c
app_pothole_handle_t controller = NULL;
esp_gsp_err_t err = app_pothole_create(ui, &controller);
/* Preview producers push 480x480 RGB565 frames to app_pothole_camera_bind(). */
```

Create once from the startup task with no concurrent create/destroy. The
controller borrows `ui`; destroy stops its timer, so quiesce GSP first and keep
`ui` alive. Errors from timer-driven setters are recorded in `last_error` of
`app_pothole_read()`. No functions are ISR-safe.

Host tests for the pure parts:

```sh
cmake -S components/app_pothole/test -B build-test -G Ninja
cmake --build build-test && ctest --test-dir build-test --output-on-failure
```
