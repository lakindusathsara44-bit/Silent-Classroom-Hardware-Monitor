# Hardware Wiring — Autonomous Silent Classroom Indicator

## 1. MAX4466 microphone input

| MAX4466 pin | Arduino UNO pin | Direction |
|---|---|---|
| VCC | 5V | UNO supplies microphone module |
| GND | GND | Shared ground |
| OUT | A0 | Analog microphone signal into UNO |

Never connect MAX4466 OUT to 5V.

## 2. Physical indicator and alarm outputs

| Component | Arduino UNO pin | Required connection |
|---|---|---|
| Green LED | D5 | D5 → 220–330 Ω resistor → LED anode; LED cathode → GND |
| Yellow LED | D6 | D6 → 220–330 Ω resistor → LED anode; LED cathode → GND |
| Red LED | D7 | D7 → 220–330 Ω resistor → LED anode; LED cathode → GND |
| Active buzzer control | D8 | D8 → 1 kΩ base resistor → BC547 base; emitter → GND; collector → buzzer negative; buzzer positive → its rated supply |

**Buzzer driver:** Do not power a high-current buzzer directly from an UNO GPIO pin. Use an NPN transistor (for example BC547) or logic-level MOSFET with a suitable base/gate resistor. Connect the buzzer's negative side to the transistor collector/drain and emitter/source to GND; connect buzzer positive to its rated supply. For an inductive magnetic buzzer, add a flyback diode across the buzzer (cathode to positive). Check the BC547 pinout for the exact package before wiring. Confirm the buzzer current and voltage before wiring.

All grounds (UNO, microphone module and external buzzer supply) must share a common reference when required by the driver circuit.

## 3. Autonomous data and control architecture

```text
MAX4466 OUT -> UNO A0 -> ADC sampling/filter/threshold
                            |
                            +-> 5-minute timer (millis)
                            +-> 1.5-second quiet reset grace
                            +-> D5 green / D6 yellow / D7 red
                            +-> D8 transistor-driven buzzer
                            |
                            +-> USB serial telemetry -> Browser dashboard

Browser -> USB serial commands -> UNO
  MODE,WEB / MODE,FIXED
  TH,<ADC>
  RESET / SILENCE
```

The five-minute timer and physical alarm execute on the Arduino. Browser tab suspension or dashboard reload do not stop the board's alarm logic. **Power warning:** if the UNO is powered only by the computer's USB port, unplugging the cable or laptop USB power management can switch the board off. To keep the alarm running independently of the computer, power the UNO from a suitable regulated external 5V supply (with correct grounding) while using USB for data, or use an appropriate power arrangement for the board.

## 4. Upload and test

1. Wire the microphone and outputs with power disconnected.
2. Open `firmware/SilentClassroomUNO.ino` in Arduino IDE.
3. Select **Arduino Uno** and the correct port; upload the sketch.
4. Confirm the green LED turns on after startup.
5. Open the dashboard using desktop Chrome/Edge over HTTPS or localhost.
6. Press **CONNECT ARDUINO** and select the UNO serial port.
7. Confirm the page receives `CFG`, `SCI`, `STATE` and `TIMER` messages.
8. Test threshold changes and confirm `ACK` messages in the dashboard connection status.

Serial baud rate: **115200**.

## 5. Serial protocol

| Direction | Message | Meaning |
|---|---|---|
| UNO → browser | `SCI,<value>` | Filtered peak-to-peak ADC reading |
| UNO → browser | `STATE,0/1` | Current threshold decision |
| UNO → browser | `TIMER,<seconds>` | Arduino-owned noisy episode timer |
| UNO → browser | `ALARM,0/1` | Latched physical alert state |\n| UNO → browser | `BUZZER,0/1` | Actual physical buzzer output (including auto-mute) |
| UNO → browser | `CFG,<mode>,<threshold>` | Actual active mode and threshold |
| UNO → browser | `ACK,<command>,<value>` | Command acknowledgement |
| Browser → UNO | `MODE,WEB/FIXED` | Select threshold source |
| Browser → UNO | `TH,<value>` | Set website threshold (1–1023) |
| Browser → UNO | `RESET` | Reset noisy episode and alert |
| Browser → UNO | `SILENCE` | Mute/clear latched alert |

## 6. Operational limitations

- Physical alarm works independently of the website while the Arduino has power.
- The optional browser audio is only a secondary mirror; enable it with the page button if desired.
- Browser Web Serial still requires desktop Chromium (Chrome/Edge) over HTTPS or localhost.
- ADC counts are relative readings, not calibrated dB/SPL. Choose a practical threshold by testing the installed microphone.
- Verify wiring, buzzer current, transistor pinout and actual hardware behavior before classroom deployment.
