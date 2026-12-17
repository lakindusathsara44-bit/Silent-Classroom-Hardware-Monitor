# Wiring Guide — Arduino UNO + MAX4466

| MAX4466 pin | Arduino UNO pin |
|---|---|
| VCC | 5V |
| GND | GND |
| OUT | A0 |

- Connect all grounds as shown.
- Do not connect the microphone OUT pin to 5V.
- Connect the UNO to the computer using a USB data cable.
- Upload `../firmware/SilentClassroomUNO.ino`.
- Select 115200 baud when inspecting serial output.

The current firmware reports microphone level and threshold state over USB serial. External LEDs and a physical buzzer are not driven by this firmware revision.
