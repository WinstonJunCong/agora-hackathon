# Spec Delta

## Purpose

Stands in for the portal team's device API during development and the demo. It enforces the same contract the real portal will, so device behavior proven against the mock carries over unchanged.

## ADDED Requirements

### Requirement: Same device endpoints as the portal
The mock SHALL serve `POST /api/v1/device/reports` (multipart `photo` + `data`) and `POST /api/v1/device/heartbeat` (JSON) at paths and with response bodies matching the portal design's device API.

#### Scenario: New report accepted
- **WHEN** a device posts a valid report with a known key
- **THEN** the mock answers 201 with `{ reportId, potholeId, isNewPothole: true }`

#### Scenario: Heartbeat accepted
- **WHEN** a device posts a heartbeat with a known key
- **THEN** the mock answers 204 and records the device as last seen now

### Requirement: Device key check
The mock SHALL require an `X-Device-Key` header matching a key it was configured with, and SHALL answer 401 otherwise.

#### Scenario: Unknown key
- **WHEN** a report arrives with a missing or unknown key
- **THEN** the mock answers 401 with the portal error format and stores nothing

### Requirement: Validation
The mock SHALL validate report data with the portal's rules: required `clientReportId` (UUID), `gps.lat` within −90..90, `gps.lng` within −180..180, and a photo part that is JPEG or PNG by magic bytes. Failures SHALL return 400 `VALIDATION_ERROR` with per-field details.

#### Scenario: Bad latitude
- **WHEN** a report has `gps.lat` = 91
- **THEN** the mock answers 400 with a `fields` entry for `gps.lat`

#### Scenario: Missing photo
- **WHEN** a report has no photo part
- **THEN** the mock answers 400 with a `fields` entry for `photo`

### Requirement: Limits
The mock SHALL reject photos larger than 2 MB with 413, and SHALL limit each device to 60 reports per minute, answering 429 with a `Retry-After` header beyond that.

#### Scenario: Oversized photo
- **WHEN** a report's photo is 2.5 MB
- **THEN** the mock answers 413 and stores nothing

#### Scenario: Too many reports
- **WHEN** a device sends its 61st report within one minute
- **THEN** the mock answers 429 with `Retry-After`

### Requirement: Duplicate handling
The mock SHALL treat a repeated `clientReportId` from the same device as a duplicate, answering 200 with the original `reportId` and `potholeId` and `isNewPothole: false`, without storing it again.

#### Scenario: Retried report
- **WHEN** a device resends a report whose `clientReportId` was already accepted
- **THEN** the mock answers 200 with the same ids, and the stored report count doesn't change

### Requirement: Failure injection
The mock SHALL offer a switch that makes it answer 503 to reports (or drop the connection), so device retry and queue behavior can be demonstrated.

#### Scenario: Simulated outage
- **WHEN** outage mode is on and a report arrives
- **THEN** the mock answers 503 and stores nothing. Once outage mode is turned off, the device's retried report is accepted with 201

### Requirement: Report viewer
The mock SHALL provide a page listing received reports newest first, each with its photo, trigger, time, coordinates with accuracy, a map link, and peak g when present, refreshing on its own as new reports arrive.

#### Scenario: Report appears
- **WHEN** a device report is accepted
- **THEN** it appears at the top of the viewer within a few seconds, with its photo and a working map link

### Requirement: Local persistence
The mock SHALL store accepted reports and photos on local disk so they survive a restart of the mock.

#### Scenario: Restart keeps reports
- **WHEN** the mock is restarted
- **THEN** previously accepted reports still appear in the viewer, and their `clientReportId`s are still treated as duplicates
