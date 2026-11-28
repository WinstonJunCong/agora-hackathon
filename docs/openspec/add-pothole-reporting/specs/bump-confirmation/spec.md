# Spec Delta

## Purpose

Turns a pothole-like jolt felt by the device's motion sensor into a quick yes/no question for the rider, so that only bumps a person confirms as potholes become reports.

## ADDED Requirements

### Requirement: Jolt detection
The device SHALL detect a pothole-like jolt when the vertical acceleration departs from gravity by at least a configurable threshold (default 1.8 g peak), and SHALL record the peak g and dominant axis of that jolt.

#### Scenario: Pothole-strength jolt
- **WHEN** the device experiences a vertical jolt with a 2.4 g peak
- **THEN** it registers a bump event with peak g 2.4 and axis Z, and starts the confirmation prompt

#### Scenario: Normal vibration
- **WHEN** the device experiences road vibration that stays below the threshold
- **THEN** no bump event is registered

### Requirement: Photo at the moment of the bump
For each bump event, the device SHALL keep the most recent camera frame captured at or just before the jolt, for use in a report if the rider confirms.

#### Scenario: Photo kept for confirmation
- **WHEN** a bump event is registered
- **THEN** the device holds a JPEG captured no more than 1 second before the jolt until the prompt resolves

### Requirement: Spoken confirmation prompt
When a bump event is registered, the device SHALL play an English spoken question asking whether it was a pothole, through its own speaker.

#### Scenario: Prompt played
- **WHEN** a bump event starts the confirmation
- **THEN** the device speaker plays "Was that a pothole? Say yes or no."

### Requirement: Spoken answer recognition
After the prompt, the device SHALL listen with on-device speech recognition for a configurable window (default 6 seconds) and accept "yes" or "no" as the answer, without needing a network connection.

#### Scenario: Rider says yes
- **WHEN** the rider says "yes" within the listening window
- **THEN** the bump is confirmed, the device plays a short acknowledgement, and the bump proceeds to reporting

#### Scenario: Rider says no
- **WHEN** the rider says "no" within the listening window
- **THEN** the bump is discarded and no report is created

#### Scenario: Works offline
- **WHEN** the device has no internet connection during a bump
- **THEN** the prompt and recognition still work, and a confirmed report waits in the queue

### Requirement: Touch fallback
While a prompt is active, the screen SHALL show the question with Yes and No buttons and a countdown. A tap SHALL resolve the prompt the same way as the spoken answer.

#### Scenario: Tap instead of speaking
- **WHEN** the rider taps Yes during the prompt
- **THEN** the bump is confirmed exactly as if "yes" had been spoken

#### Scenario: Recognition unavailable
- **WHEN** speech recognition fails to start (for example, models missing)
- **THEN** the prompt still appears on screen with Yes and No buttons, and the device logs that voice answers are unavailable

### Requirement: Timeout
A prompt with no answer before the listening window ends SHALL be treated as "no".

#### Scenario: Rider says nothing
- **WHEN** the listening window ends without a recognized answer or a tap
- **THEN** the bump is discarded, no report is created, and the screen returns to its previous state

### Requirement: Prompt cooldown
The device SHALL ignore new jolts while a prompt is active and for a configurable cooldown afterwards (default 5 seconds).

#### Scenario: Second bump during prompt
- **WHEN** another jolt occurs while the prompt is listening
- **THEN** no second prompt starts, and the current prompt continues unchanged

#### Scenario: Bump after cooldown
- **WHEN** a jolt occurs after the cooldown has elapsed
- **THEN** a new prompt starts normally

### Requirement: Prompt behavior in the simulator
The confirmation screen's prompt, countdown, tap answers, and timeout SHALL be reproducible in the native simulator by injecting a mocked bump event, without IMU, audio, or camera hardware.

#### Scenario: Mocked bump in simulator
- **WHEN** a mocked bump event is injected in the simulator and the user clicks No
- **THEN** the simulated screen shows the prompt with a countdown, then dismisses it without a report
