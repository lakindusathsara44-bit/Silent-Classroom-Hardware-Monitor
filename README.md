# Silent Classroom Hardware Monitor — Arduino UNO

Standalone browser dashboard and Arduino UNO firmware for reading a MAX4466 microphone module over USB serial.

## Hardware
- Arduino UNO
- MAX4466 microphone amplifier module
- USB data cable
- Computer with a Chromium-based browser that supports Web Serial (Google Chrome or Microsoft Edge recommended)

## Wiring
| MAX4466 | Arduino UNO |
|---|---|
| VCC | 5V |
| GND | GND |
| OUT | A0 |

Use a USB data cable, not a charge-only cable.

## Upload firmware
1. Open `firmware/SilentClassroomUNO.ino` in Arduino IDE.
2. Select **Arduino Uno** and the correct COM/serial port.
3. Upload the sketch.
4. Close Arduino IDE Serial Monitor if it has the port open.
5. Open the Hardware Monitor over HTTPS or localhost in Chrome/Edge.
6. Press **CONNECT ARDUINO** and select the UNO port.

Serial baud rate: **115200**.

## Run the dashboard
- Open `index.html` locally from a secure localhost server or publish the repository with GitHub Pages.
- Enable browser alert sound using **ENABLE ALERT SOUND**.
- Use **CALIBRATE QUIET ROOM** in a quiet environment.
- Choose website-adjustable threshold or fixed firmware threshold.

GitHub Pages URL (after enabling Pages in Settings → Pages):
https://lakindusathsara44-bit.github.io/Silent-Classroom-Hardware-Monitor/

## Serial protocol
- `SCI,<value>` — filtered peak-to-peak microphone ADC level.
- `STATE,<0|1>` — threshold state.
- Browser-to-Arduino commands: `MODE,FIXED`, `MODE,WEB`, and `TH,<value>`.

## Important hardware limitation
The current UNO sketch reads the MAX4466 module and streams measurements/state over USB serial. The dashboard's green/yellow/red indicators, five-minute qualification timer, alert timer, and buzzer sound are rendered by the browser. This version does **not** drive external physical LEDs or a physical buzzer from Arduino pins. Those require an additional output circuit and firmware implementation.

Web Serial is generally supported by desktop Chromium browsers over HTTPS or localhost. It is not generally available in Android browsers or Firefox/Safari. A physical board test is required to verify the actual microphone and USB connection.
