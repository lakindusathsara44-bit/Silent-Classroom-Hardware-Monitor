# Silent Classroom Hardware Monitor — Autonomous Arduino UNO

A browser dashboard plus autonomous Arduino UNO firmware for a MAX4466 microphone classroom noise monitor.

## What runs where

**Arduino UNO (safety-critical, autonomous):**
- Reads the MAX4466 analog signal on A0.
- Filters the peak-to-peak ADC reading.
- Applies threshold and hysteresis.
- Runs the 5-minute noisy-episode timer using `millis()`.
- Applies the 1.5-second quiet grace period.
- Drives physical green/yellow/red LEDs and an active buzzer.
- Continues working if the browser tab is suspended or dashboard reloads, provided the board remains powered.
- If the UNO gets all its power from the computer's USB port, unplugging USB or laptop USB power shutdown will turn the board off. Use a suitable independent regulated supply if the alarm must remain active without the computer.

**Browser dashboard (monitoring only):**
- Shows live microphone graph, ADC level, board state and board-owned timer.
- Sends threshold mode and threshold commands to Arduino.
- Shows firmware configuration and command acknowledgements.
- Can optionally mirror the alarm sound through Web Audio; this is not the primary alarm.

## Hardware

- Arduino UNO
- MAX4466 microphone module
- 3 LEDs (green, yellow, red) with individual 220–330 Ω resistors
- Active buzzer
- NPN transistor driver (e.g. BC547) and suitable base resistor for the buzzer
- USB data cable
- Desktop Chrome or Microsoft Edge for Web Serial

## Wiring

See [docs/WIRING.md](docs/WIRING.md) for the full pin-by-pin guide and safe buzzer driver circuit.

| Component | UNO pin |
|---|---|
| MAX4466 OUT | A0 |
| Green LED | D5 |
| Yellow LED | D6 |
| Red LED | D7 |
| Buzzer transistor control | D8 |
| MAX4466 VCC / GND | 5V / GND |

Do not connect a high-current buzzer directly to an UNO GPIO pin. Check the actual buzzer voltage/current and transistor pinout.

## Upload firmware

1. Wire the circuit with power disconnected.
2. Open `firmware/SilentClassroomUNO.ino` in Arduino IDE.
3. Select Arduino Uno and the correct serial port.
4. Upload the sketch.
5. Open the dashboard over HTTPS or localhost in desktop Chrome/Edge.
6. Press **CONNECT ARDUINO** and select the UNO port.

Serial baud rate: **115200**.

## Optional Python USB bridge

Python is **not required** for the normal hosted dashboard. Desktop Chrome or Edge can connect to the Arduino directly using Web Serial. The optional Python HTTP/SSE bridge has been separated into [`python-bridge/`](python-bridge/); use its README only if you specifically need that alternative local connection method.

## Microphone calibration and threshold

1. Connect the Arduino and place the microphone in the room where it will be used.
2. Keep the room quiet and press **CALIBRATE QUIET ROOM** on the dashboard.
3. Wait about 2–3 seconds for `ACK,CAL,COMPLETE`.
4. The firmware measures the actual microphone baseline and triggers when the filtered peak-to-peak signal rises above that baseline by the selected margin.
5. The default margin is **20 ADC counts**. Adjust the **NOISE MARGIN ABOVE QUIET BASELINE** slider if needed. Smaller margins are more sensitive; larger margins ignore more background noise.

The calibration button sends `CAL` to the UNO. The dashboard's display calibration is separate and does not change the physical detection threshold. Calibration must be performed in a genuinely quiet room, with the microphone in its final position.

## Serial protocol

| Direction | Message | Purpose |
|---|---|---|
| UNO → browser | `SCI,<value>` | Filtered microphone ADC reading |
| UNO → browser | `STATE,0/1` | Threshold state |
| UNO → browser | `TIMER,<seconds>` | Board-owned noisy timer |
| UNO → browser | `ALARM,0/1` | Physical alarm state |
| UNO → browser | `BUZZER,0/1` | Actual buzzer output / auto-mute state |
| UNO → browser | `CFG,<mode>,<margin>` | Active firmware mode and ADC margin |
| UNO → browser | `BASE,<value>` | Measured quiet-room baseline in ADC counts |
| UNO → browser | `ACK,<command>,<value>` | Command acknowledgement |
| Browser → UNO | `MODE,WEB/FIXED` | Threshold source |
| Browser → UNO | `TH,<value>` | Website noise margin above baseline (1–200 ADC) |
| Browser → UNO | `CAL` | Measure a new quiet-room microphone baseline |
| Browser → UNO | `RESET` / `SILENCE` | Operator controls |

## Alarm behavior

- Sound above threshold starts the noisy episode.
- A short dip pauses the episode; if quiet persists for 1.5 seconds, the episode resets.
- After 300 seconds in the episode, the Arduino activates the red LED and physical buzzer.
- The buzzer automatically mutes after 300 seconds; red LED stays latched until quiet reset or operator silence.
- Browser timer, page visibility and USB connection do not control this timing.

## Important

ADC counts are relative values, not calibrated dB/SPL. Test the microphone position and select a suitable threshold for the room. Hardware must be physically tested before classroom use.