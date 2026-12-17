# Wiring Guide — Arduino UNO + MAX4466 (annotated)

## 1. Physical sensor inputs

| MAX4466 module pin | Arduino UNO pin | Direction | Purpose |
|---|---|---|---|
| VCC | 5V | UNO → module | Supplies power to microphone amplifier |
| GND | GND | Shared reference | Completes the power/signal reference |
| OUT | A0 | Module → UNO | Analog microphone signal read by `analogRead(A0)` |

- Never connect MAX4466 OUT to 5V. OUT is the sensor signal and belongs on A0.
- Connect the UNO to the computer with a USB **data** cable (not charge-only).

## 2. USB data path between website and board

```text
MAX4466 OUT
    │ analog voltage
    ▼
Arduino UNO A0 ── analogRead() ── filter + threshold decision
    │
    │ USB serial OUT: "SCI,<ADC>\\n" and "STATE,0/1\\n"
    ▼
USB data cable
    ▼
Computer Chrome / Edge Web Serial API
    │
    ▼
index.html: TextDecoderStream → parseLine() → dashboard outputs

Browser controls → sendCommand() → USB serial IN:
"MODE,WEB\\n", "MODE,FIXED\\n", "TH,<ADC>\\n"
    ▼
Arduino readSerialCommands() → update mode / threshold
```

## 3. Upload and connect

1. Open `firmware/SilentClassroomUNO.ino` in Arduino IDE.
2. Select **Arduino Uno** and the correct COM/serial port.
3. Upload the sketch.
4. Close Arduino IDE Serial Monitor if it has the port open.
5. Open the Hardware Monitor over HTTPS or localhost in desktop Chrome/Edge.
6. Press **CONNECT ARDUINO** and select the UNO port.
7. The page and sketch must both use **115200 baud**.

## 4. Inputs and outputs — important distinction

- Physical input to the UNO: MAX4466 analog signal on A0.
- Browser-to-UNO inputs: newline-terminated `MODE,FIXED`, `MODE,WEB`, and `TH,<value>` commands.
- UNO-to-browser outputs: `SCI,<value>` and `STATE,0/1` serial messages.
- Browser-only outputs: green/yellow/red indicators, timers, graph, status text and buzzer sound.
- This firmware version does **not** drive external physical LEDs or a physical buzzer from UNO GPIO pins.
