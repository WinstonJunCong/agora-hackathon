# Spec Delta

## Purpose

Gives the device, which has no GPS of its own, a position for every pothole report. For this prototype the position comes from a configurable mock location, behind one location source so that a real GPS source can replace it later without changing how reports are built.

## ADDED Requirements

### Requirement: Single location source for reports
Every report SHALL take its coordinates from one device location source that provides latitude, longitude, accuracy in meters, and optionally heading and speed.

#### Scenario: Report uses the current location
- **WHEN** a report is created
- **THEN** its `gps` fields come from the location source's current value at that moment

### Requirement: Configurable mock location
The prototype location source SHALL return a fixed position (latitude, longitude, accuracy) set in build configuration, without any GPS hardware, phone, or network.

#### Scenario: Default mock position
- **WHEN** the device is built with the mock location set to lat 3.1390, lng 101.6869, accuracy 5 m
- **THEN** every report carries those coordinates with accuracyM 5, and no heading or speed

#### Scenario: Changed mock position
- **WHEN** the mock location is changed in configuration and the device is rebuilt
- **THEN** new reports carry the new coordinates with no code change

#### Scenario: Invalid configuration
- **WHEN** the configured mock latitude is outside −90..90 or the longitude is outside −180..180
- **THEN** the build fails, or the device refuses to start reporting and logs a configuration error

### Requirement: Optional position jitter
The mock source SHALL support an optional random offset of a configurable size (default off), so repeated reports don't land on exactly the same point.

#### Scenario: Jitter enabled
- **WHEN** jitter is set to 5 m and three reports are created
- **THEN** each report's coordinates are within about 5 m of the configured position, and they aren't all identical

### Requirement: Location source shown on screen
The device screen SHALL show that the location is mocked, so a demo or a tester can't mistake it for a real GPS fix.

#### Scenario: Mock indicator
- **WHEN** the device runs with the mock location source
- **THEN** the status area shows a "Location: MOCK" indicator
