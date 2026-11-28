# Spec Delta

## Purpose

Gives the person holding the Vision Combo Kit an at-a-glance view on the 480×480 screen of what the camera sees, whether a pothole is in view, and whether the system is working, using the same UI logic in the device and in the desktop simulator.

## ADDED Requirements

### Requirement: Full-screen live camera preview
The screen SHALL show the live camera image across the full 480×480 display at no less than 10 frames per second, whenever the camera is running, regardless of network or model state.

#### Scenario: Preview while offline
- **WHEN** the camera is running and Wi-Fi is unconfigured
- **THEN** the live camera image still fills the screen, and the status overlay shows Offline

#### Scenario: Preview while the model fails
- **WHEN** inference requests are timing out
- **THEN** the live camera image keeps updating, and the status overlay shows Error

#### Scenario: Camera missing
- **WHEN** the camera can't be opened (module absent or failing)
- **THEN** the preview area shows a dark background with "Camera not detected", and the status overlay keeps working

### Requirement: Detection boxes on the preview
The preview SHALL draw a box around each pothole in the latest result that meets the threshold, positioned to match the camera image, with its confidence as a percentage. Boxes SHALL disappear when that result is older than a staleness limit (default 3 seconds) or contains no potholes.

#### Scenario: Box matches the pothole
- **WHEN** the latest result has one pothole at 0.83 confidence covering the lower middle of the camera frame
- **THEN** a box labelled 83% is drawn over the lower middle of the preview

#### Scenario: Stale result
- **WHEN** no new result has arrived for more than 3 seconds
- **THEN** no boxes are drawn, even if the last result had potholes

### Requirement: Status overlay readable over the preview
The status (state, alert, event total) SHALL be drawn in an overlay strip over the preview, with all text and indicators inside the display's rounded-corner visible area and readable against any camera image.

#### Scenario: Bright camera image
- **WHEN** the camera shows a bright, white scene
- **THEN** the overlay text keeps enough contrast to read, because the strip has its own background

### Requirement: Debug readout
The overlay SHALL show the live preview frame rate and the response time of the most recent model request in milliseconds, so a tester can tell the camera and the model are both working.

#### Scenario: Normal operation
- **WHEN** the preview runs at 15 fps and the last model request took 640 ms
- **THEN** the overlay shows "15 fps" and "model 640 ms"

#### Scenario: Before the first model response
- **WHEN** no model request has completed yet
- **THEN** the overlay shows the frame rate and a dash in place of the model time

### Requirement: Status screen states
The device screen SHALL always show exactly one of these states: Connecting, Scanning, Pothole detected, Offline, or Error.

#### Scenario: Starting up
- **WHEN** the application has started but Wi-Fi or the first inference has not completed
- **THEN** the screen shows Connecting

#### Scenario: Clear road
- **WHEN** the latest result has zero potholes above threshold and the device is online
- **THEN** the screen shows Scanning

#### Scenario: Offline
- **WHEN** Wi-Fi is unconfigured or disconnected
- **THEN** the screen shows Offline with a hint to configure Wi-Fi in Vibe Mode

#### Scenario: Error
- **WHEN** inference is failing (timeout, unreachable, or rejected key)
- **THEN** the screen shows Error with a short human-readable reason

### Requirement: Pothole alert presentation
When a pothole is detected, the screen SHALL show a prominent alert containing the pothole count and the highest confidence as a percentage.

#### Scenario: Single pothole
- **WHEN** the latest result contains one pothole at 0.83 confidence
- **THEN** the screen shows the alert with count 1 and confidence 83%

#### Scenario: Multiple potholes
- **WHEN** the latest result contains three potholes
- **THEN** the screen shows count 3 and the highest of their confidences

### Requirement: Alert hold time
The pothole alert SHALL stay visible for a minimum hold time (default 2 seconds) after the last positive result, so that single missed frames do not make the screen flicker.

#### Scenario: One negative frame between positives
- **WHEN** a positive result is followed by one negative result within the hold time and then another positive
- **THEN** the alert stays visible the whole time

#### Scenario: Road clears
- **WHEN** no positive result arrives for longer than the hold time
- **THEN** the screen returns to Scanning

### Requirement: Detection counter
The screen SHALL show a running total of pothole events detected since boot, counting a new event only when the alert goes from cleared to active.

#### Scenario: Sustained pothole counts once
- **WHEN** the same pothole stays in view across many consecutive positive results
- **THEN** the event total goes up by exactly one

### Requirement: Simulator parity
The screen states, alert behavior, preview with boxes, and debug readout SHALL be reproducible in the workspace's native simulator by feeding mocked camera frames and mocked detection results, without camera, Wi-Fi, or the hosted model.

#### Scenario: Mocked frames with a box in simulator
- **WHEN** the simulator plays a mocked road frame with a mocked pothole result
- **THEN** the simulated screen shows that frame full-screen with a labelled box over the pothole

#### Scenario: Mocked positive in simulator
- **WHEN** the simulator controller is fed a mocked result with one pothole at 0.9 confidence
- **THEN** the simulated screen shows the alert with count 1 and 90%, exactly as the device would

#### Scenario: Mocked error in simulator
- **WHEN** the simulator controller is fed a mocked inference error
- **THEN** the simulated screen shows the Error state
