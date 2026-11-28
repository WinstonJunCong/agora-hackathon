# Spec Delta

## Purpose

Shares the device's pothole detection live with remote viewers over Agora RTC by turning the device's frames and detection results into an annotated video stream with audio, from a presenter's browser.

## ADDED Requirements

### Requirement: Device source configuration
The relay page SHALL let the presenter enter the device's local address and SHALL report whether the device's frame and detection endpoints are reachable.

#### Scenario: Device reachable
- **WHEN** the presenter enters a device address that serves frames and detections
- **THEN** the relay shows the device as connected and starts drawing frames

#### Scenario: Device unreachable
- **WHEN** the device address does not respond
- **THEN** the relay shows a device-unreachable message and keeps retrying without needing a reload

### Requirement: Annotated video composition
The relay SHALL draw each device frame with a box around every reported pothole, the confidence beside each box, and a banner showing the current status and pothole count.

#### Scenario: Pothole boxes drawn
- **WHEN** the latest detection result has two potholes
- **THEN** the composed frame shows two labelled boxes positioned to match the reported coordinates scaled to the drawn frame size

#### Scenario: Stale detections
- **WHEN** the latest detection result is older than a staleness limit (default 3 seconds)
- **THEN** the relay stops drawing boxes and marks the banner as stale

### Requirement: Publish to Agora channel
The relay SHALL join a configured Agora RTC channel and publish the composed video as a video track plus an audio track.

#### Scenario: Go live
- **WHEN** the presenter supplies a valid App ID (and token when the project requires one) and a channel name, then starts the broadcast
- **THEN** the relay joins the channel and publishes the annotated video and audio, and shows a live indicator

#### Scenario: Join failure
- **WHEN** joining fails (wrong App ID, expired or missing token, or no network)
- **THEN** the relay shows the Agora error reason and does not report itself as live

#### Scenario: Stop broadcast
- **WHEN** the presenter stops the broadcast
- **THEN** the relay unpublishes its tracks, leaves the channel, and releases the microphone

### Requirement: Audio content
The published audio SHALL carry the presenter's microphone, and SHALL add an audible alert tone each time a new pothole event starts.

#### Scenario: Alert tone on new event
- **WHEN** detections go from cleared to having at least one pothole
- **THEN** remote viewers hear a short alert tone mixed with the presenter's voice

#### Scenario: Microphone denied
- **WHEN** the browser denies microphone access
- **THEN** the relay still publishes video and alert tones, and shows that the microphone is unavailable

### Requirement: Remote viewer
A viewer page SHALL join the same Agora channel as an audience member and play the published annotated video and audio.

#### Scenario: Viewer joins live stream
- **WHEN** a viewer opens the viewer page with the same App ID and channel while the relay is live
- **THEN** the viewer sees the annotated video and hears the audio within a few seconds

#### Scenario: Viewer joins before relay
- **WHEN** a viewer joins before the relay starts publishing
- **THEN** the viewer shows a waiting message and starts playback automatically when the stream appears

### Requirement: Credential handling
The relay and viewer SHALL take Agora credentials from local, untracked configuration or presenter input, and SHALL NOT include a real App Certificate in any page delivered to the browser.

#### Scenario: Tracked files contain no secrets
- **WHEN** the project's tracked files are inspected
- **THEN** they contain no real Agora App ID, token, or App Certificate, only placeholders or an example config
