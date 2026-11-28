# Spec Delta

## Purpose

Delivers each confirmed or camera-detected pothole from the device to the reporting portal as a photo-plus-data report, following the portal team's device API contract so that the same firmware works against the mock and the real portal.

## ADDED Requirements

### Requirement: Report triggers
The device SHALL create a report for each bump confirmed by the rider (trigger `ACCEL_SPIKE`), and for each new camera pothole event (trigger `VISION`), and for no other reason.

#### Scenario: Confirmed bump
- **WHEN** the rider confirms a bump as a pothole
- **THEN** one report with trigger `ACCEL_SPIKE` and the bump's peak g and axis is created

#### Scenario: Camera pothole event
- **WHEN** the camera detection moves from no pothole to pothole
- **THEN** one report with trigger `VISION` is created, using the frame that triggered the detection

#### Scenario: Sustained camera detection
- **WHEN** the same camera pothole stays in view across many frames
- **THEN** only one `VISION` report is created for that event

### Requirement: Report content
Each report SHALL contain a JPEG photo no larger than 2 MB, and data with a UUID v4 `clientReportId`, `capturedAt` as an ISO-8601 UTC timestamp (or null when the clock isn't synchronized), `trigger`, `gps` (lat, lng, and accuracyM, headingDeg, speedKmh when known), `accel` (peakG and axis, for bump reports), `firmwareVersion`, and `batteryPct` when known.

#### Scenario: Full bump report
- **WHEN** a confirmed bump report is built while a phone fix is current and the clock is synchronized
- **THEN** its data validates against the portal contract and includes gps accuracy, heading, speed, and accel peakG

#### Scenario: Clock not synchronized
- **WHEN** a report is built before the device has synchronized time
- **THEN** `capturedAt` is null rather than a wrong time

### Requirement: Contract-conformant submission
The device SHALL submit each report as `multipart/form-data` to `POST {portal}/api/v1/device/reports` with `photo` and `data` parts and the `X-Device-Key` header. The portal base URL and device key SHALL be configurable without code changes.

#### Scenario: Switch to the real portal
- **WHEN** the configured base URL and device key are changed from the mock to the real portal
- **THEN** reports reach the real portal with no other firmware change

### Requirement: Response handling
The device SHALL act on the portal response as the contract defines: 201 or 200 means delivered, 400 or 413 means drop and log, 401 means stop sending and show a key error, 429 means wait for `Retry-After`, and 5xx or network failure means keep the report and retry with backoff.

#### Scenario: Delivered
- **WHEN** the portal answers 201
- **THEN** the report is removed from the queue and the screen briefly confirms "Reported"

#### Scenario: Server error
- **WHEN** the portal answers 503
- **THEN** the report stays queued and is retried with increasing delay

#### Scenario: Rejected device key
- **WHEN** the portal answers 401
- **THEN** the device stops submitting, keeps queued reports, and shows a device-key error on screen

#### Scenario: Rate limited
- **WHEN** the portal answers 429 with `Retry-After: 20`
- **THEN** the device sends nothing for at least 20 seconds

### Requirement: Idempotent retries
A report SHALL keep the same `clientReportId` and content on every retry, so the portal can deduplicate it.

#### Scenario: Retry after lost response
- **WHEN** a submission times out after the portal stored it, and the device retries
- **THEN** the retry carries the same `clientReportId`, and the portal's 200 duplicate response counts as delivered

### Requirement: Ordered queue
The device SHALL queue reports while offline or failing, and send them oldest first. The queue SHALL hold at least 20 reports, and when full SHALL drop the oldest and log that it did.

#### Scenario: Back online
- **WHEN** the connection returns with three reports queued
- **THEN** the device sends them in the order they were created

#### Scenario: Queue full
- **WHEN** a new report is created while the queue is full
- **THEN** the oldest queued report is dropped and the drop is logged

### Requirement: Heartbeat
While online, the device SHALL send `POST {portal}/api/v1/device/heartbeat` at a configurable interval (default 5 minutes) with firmwareVersion and the number of queued reports.

#### Scenario: Periodic heartbeat
- **WHEN** the device has been online for 5 minutes since its last heartbeat
- **THEN** it sends a heartbeat containing its firmware version and queue size

### Requirement: Device key secrecy
The device key SHALL come from local, untracked configuration and SHALL NOT appear in logs, local endpoints, the screen, or tracked files.

#### Scenario: Key not leaked
- **WHEN** device logs, local endpoints, and the project's tracked files are inspected
- **THEN** the device key appears in none of them
