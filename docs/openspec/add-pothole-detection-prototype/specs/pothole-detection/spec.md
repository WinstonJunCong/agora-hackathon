# Spec Delta

## Purpose

Lets the ESP-Mosaico Vision Combo Kit spot potholes in what its camera sees by sending sampled frames to a hosted pothole-detection model, and makes the latest result available to the on-device screen and to local network clients.

## ADDED Requirements

### Requirement: Network connection from provisioned credentials
The device SHALL join Wi-Fi in station mode using the shared credentials provisioned in Vibe Mode, and SHALL NOT require Wi-Fi credentials in source code or build configuration.

#### Scenario: Provisioned credentials present
- **WHEN** the application boots and Vibe Mode Wi-Fi credentials are stored on the device
- **THEN** the device connects to that network and reports itself online

#### Scenario: Credentials missing
- **WHEN** the application boots and no Wi-Fi credentials are stored
- **THEN** the device reports an offline state that tells the user to configure Wi-Fi in Vibe Mode, and it does not attempt inference

#### Scenario: Connection lost
- **WHEN** the Wi-Fi connection drops while running
- **THEN** the device reports offline, pauses inference requests, and resumes automatically once it reconnects

### Requirement: Periodic frame sampling
The device SHALL capture camera frames continuously and submit at most one frame at a time to the detection model, at an interval no shorter than a configurable minimum (default 1 second).

#### Scenario: Steady sampling
- **WHEN** the device is online and the camera is streaming
- **THEN** it submits a JPEG frame to the model, waits for the result, and submits the next frame no sooner than the configured minimum interval

#### Scenario: Slow model response
- **WHEN** a model request is still in progress at the next sampling time
- **THEN** the device skips that sample rather than queuing a second concurrent request

### Requirement: Hosted model inference
The device SHALL send sampled frames over HTTPS to a configured hosted pothole-detection model and SHALL interpret the response as a list of detections, each with a class label, confidence (0–1), and bounding box in frame pixel coordinates.

#### Scenario: Pothole in view
- **WHEN** the model returns one or more pothole detections
- **THEN** the device records them as the latest result with the frame's width and height

#### Scenario: No pothole in view
- **WHEN** the model returns no detections
- **THEN** the device records a latest result with zero detections, which clears any previous pothole alert

#### Scenario: Response time recorded
- **WHEN** a model request completes, successfully or not
- **THEN** the device records how long the request took in milliseconds alongside the latest result

#### Scenario: Server certificate verification
- **WHEN** the device connects to the model endpoint
- **THEN** it verifies the server's TLS certificate and refuses to send the frame if verification fails

### Requirement: Confidence threshold
The device SHALL treat a detection as a pothole only when its confidence is at or above a configurable threshold (default 0.5).

#### Scenario: Low-confidence detection
- **WHEN** the model returns a detection with confidence below the threshold
- **THEN** that detection is excluded from the pothole count and does not trigger an alert

### Requirement: Inference failure handling
The device SHALL keep running when an inference request fails, and SHALL report the failure without discarding the most recent successful result's timestamp.

#### Scenario: Model error or timeout
- **WHEN** the model endpoint times out, is unreachable, or returns a non-success status
- **THEN** the device reports an inference error state with a short reason, retries at the next sampling time, and never crashes or reboots because of it

#### Scenario: Invalid API key
- **WHEN** the model endpoint rejects the request as unauthorized
- **THEN** the device reports a configuration error that names the API key as the likely cause

### Requirement: Latest result over local HTTP
The device SHALL serve, on its local network address, the most recent captured JPEG frame and the most recent detection result as JSON, both readable cross-origin by a browser.

#### Scenario: Browser fetches detections
- **WHEN** a client on the same network requests the detection endpoint
- **THEN** it receives JSON containing the pothole count, the detections (label, confidence, box), the frame size, a result timestamp, and the current status (online, offline, or error)

#### Scenario: Browser fetches a frame
- **WHEN** a client requests the frame endpoint
- **THEN** it receives a current JPEG image with headers that prevent caching and allow cross-origin reads

#### Scenario: Cross-origin canvas use
- **WHEN** a web page served from another origin draws the frame onto a canvas
- **THEN** the canvas stays exportable (not tainted), because the device sends permissive CORS headers

### Requirement: Secret handling
The device SHALL read the model API key from local, untracked configuration and SHALL NOT expose the key through its HTTP endpoints, logs, or screen.

#### Scenario: Key not leaked
- **WHEN** any local HTTP endpoint, console log, or screen is inspected
- **THEN** the API key does not appear in it

#### Scenario: Key not committed
- **WHEN** the project's tracked files are inspected
- **THEN** no real API key is present; only a placeholder or example config is tracked

### Requirement: Recovery contract preserved
The application SHALL keep the workspace's retained Vibe Mode partition layout and SHALL be installable and updatable only through the workspace product CLI.

#### Scenario: Install through product CLI
- **WHEN** the application is installed with the workspace's system-update command
- **THEN** the install passes compatibility checks without changing the retained partition prefix, and Vibe Mode remains reachable afterwards
