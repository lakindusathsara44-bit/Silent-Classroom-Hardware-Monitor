/*
 * SILENT CLASSROOM INDICATOR — FULLY ANNOTATED FIRMWARE
 * Board: Arduino UNO (ATmega328P)
 * Sensor: MAX4466 microphone amplifier module
 *
 * PHYSICAL INPUT:
 *   MAX4466 OUT -> A0. analogRead(A0) returns a 10-bit ADC value (0..1023).
 *   MAX4466 VCC -> 5V and GND -> GND.
 *
 * USB SERIAL CONNECTION:
 *   UNO USB port <-> computer USB data cable <-> browser Web Serial API.
 *   Serial.begin(115200) MUST match port.open({ baudRate: 115200 }) in index.html.
 *
 * BOARD -> WEB OUTPUTS (each line ends with newline):
 *   SCI,<filtered peak-to-peak ADC counts>  : numeric microphone signal.
 *   STATE,0 or STATE,1                      : threshold decision (quiet/noisy).
 *
 * WEB -> BOARD INPUT COMMANDS (newline terminated):
 *   MODE,FIXED : use FIXED_THRESHOLD from this sketch.
 *   MODE,WEB   : use the threshold received in TH,<value>.
 *   TH,<value> : set websiteThreshold (valid range 1..1023).
 *
 * IMPORTANT OUTPUT LIMITATION:
 *   This sketch does NOT configure or drive external LEDs or a physical buzzer.
 *   The green/yellow/red indicators and alert sound are produced by index.html
 *   in the computer browser. The UNO's outputs in this version are serial text.
 *   ADC counts are relative electrical readings, not calibrated dB or SPL.
 */
#include <string.h>  // strcmp() and strncmp(): compare incoming serial command text.
#include <stdlib.h>  // atoi(): convert the numeric part of a TH,<value> command.

const byte MIC_PIN = A0;                 // ANALOG INPUT: MAX4466 OUT signal is wired to UNO analog pin A0.
const unsigned int SAMPLE_COUNT = 180;   // Number of ADC samples collected for each measurement window.
const unsigned int SAMPLE_GAP_US = 60;   // Delay between ADC samples, in microseconds.
const float ATTACK_TIME_MS = 70.0;       // Faster filter response when sound level rises.
const float RELEASE_TIME_MS = 650.0;     // Slower filter response when sound level falls.
const int FIXED_THRESHOLD = 50;          // ADC-count threshold used when MODE,FIXED is selected.
const int HYSTERESIS = 6;                // Release threshold is activeThreshold - 6 to prevent rapid state flicker.

float filteredLevel = 0.0;               // Smoothed peak-to-peak ADC value sent to the browser as SCI.
bool filterInitialized = false;         // Tracks whether the filter has received its first valid sample window.
unsigned long previousSampleTime = 0;    // Previous measurement timestamp from millis().
bool webMode = false;                    // false = fixed sketch threshold; true = browser-provided threshold.
bool noiseDetected = false;              // Current binary threshold state sent to browser as STATE,0/1.
int websiteThreshold = 50;               // Threshold received from the webpage; default is 50 ADC counts.
char commandBuffer[32];                  // INPUT BUFFER: stores one incoming browser command.
byte commandIndex = 0;                   // Current write position inside commandBuffer.

void readSerialCommands() {
  // USB SERIAL INPUT: Serial.available() reports how many received bytes are waiting.
  while (Serial.available() > 0) {
    // Read exactly one incoming byte from the computer/browser USB serial stream.
    const char incoming = (char)Serial.read();

    // The browser appends newline to each command; CR is also accepted for compatibility.
    if (incoming == '\n' || incoming == '\r') {
      // Ignore empty lines; process only when at least one command character was received.
      if (commandIndex > 0) {
        // Add the C-string terminator so strcmp/strncmp can safely inspect the command.
        commandBuffer[commandIndex] = '\0';

        // INPUT COMMAND: MODE,FIXED tells firmware to use FIXED_THRESHOLD below.
        if (strcmp(commandBuffer, "MODE,FIXED") == 0) {
          webMode = false;       // Switch threshold source from browser value to sketch constant.
          noiseDetected = false; // Clear previous state after changing threshold mode.
        }
        // INPUT COMMAND: MODE,WEB tells firmware to use websiteThreshold.
        else if (strcmp(commandBuffer, "MODE,WEB") == 0) {
          webMode = true;        // Enable the browser-controlled threshold.
          noiseDetected = false; // Clear previous state so it is recalculated using new mode.
        }
        // INPUT COMMAND: TH,<number>; strncmp checks only the "TH," prefix.
        else if (strncmp(commandBuffer, "TH,", 3) == 0) {
          // Convert characters after "TH," into an integer ADC threshold.
          const int value = atoi(commandBuffer + 3);

          // Validate before accepting: UNO ADC threshold must be from 1 through 1023.
          if (value >= 1 && value <= 1023) websiteThreshold = value;
        }

        // Reset command buffer position for the next newline-terminated command.
        commandIndex = 0;
      }
    }
    // If this is not a newline, append the byte only while there is buffer space.
    else if (commandIndex < sizeof(commandBuffer) - 1) {
      commandBuffer[commandIndex++] = incoming;
    }
    // If buffer is full, extra bytes are ignored until newline resets the buffer.
  }
}

void setup() {
  // USB SERIAL OUTPUT/INPUT INITIALIZATION:
  // Starts the serial link at 115200 bits per second. The website must use the same rate.
  Serial.begin(115200);

  // HARDWARE INPUT CONFIGURATION:
  // A0 is used as an analog input for the MAX4466 OUT voltage.
  pinMode(MIC_PIN, INPUT);
}

void loop() {
  // Read any commands sent from the website before measuring the microphone.
  readSerialCommands();

  // Initialize this sample window's minimum and maximum ADC values.
  int signalMin = 1023; // Lowest possible 10-bit ADC value.
  int signalMax = 0;    // Highest possible 10-bit ADC value.

  // SENSOR INPUT LOOP: collect SAMPLE_COUNT readings from analog pin A0.
  for (unsigned int i = 0; i < SAMPLE_COUNT; i++) {
    // Read instantaneous microphone module output voltage as an ADC count (0..1023).
    const int sampleValue = analogRead(MIC_PIN);

    // Track the smallest reading in this sample window.
    if (sampleValue < signalMin) signalMin = sampleValue;

    // Track the largest reading in this sample window.
    if (sampleValue > signalMax) signalMax = sampleValue;

    // Wait before the next reading to space samples out.
    delayMicroseconds(SAMPLE_GAP_US);
  }

  // Peak-to-peak amplitude = highest ADC reading minus lowest ADC reading in this window.
  const int peakToPeak = signalMax - signalMin;

  // Capture current Arduino uptime in milliseconds for time-based filter calculations.
  const unsigned long now = millis();

  // Initialize filter directly from the first measured sample window.
  if (!filterInitialized) {
    filteredLevel = (float)peakToPeak; // First filtered result equals first raw peak-to-peak result.
    previousSampleTime = now;          // Save time so the next filter step has an elapsed interval.
    filterInitialized = true;          // Mark filter as initialized.
  } else {
    // Calculate elapsed milliseconds since the previous sample window.
    float elapsedMs = (float)(now - previousSampleTime);
    previousSampleTime = now; // Update timestamp for the next loop iteration.

    // Limit elapsed time to avoid a very large filter jump after a pause.
    if (elapsedMs > 250.0) elapsedMs = 250.0;

    // Use fast attack when the signal rises, slow release when it falls.
    const float timeConstant = ((float)peakToPeak > filteredLevel)
      ? ATTACK_TIME_MS : RELEASE_TIME_MS;

    // Exponential smoothing coefficient based on elapsed time and selected time constant.
    const float alpha = elapsedMs / (timeConstant + elapsedMs);

    // Move filteredLevel partway toward the latest peak-to-peak measurement.
    filteredLevel += ((float)peakToPeak - filteredLevel) * alpha;
  }

  // Select the threshold source according to the last MODE command.
  const int activeThreshold = webMode ? websiteThreshold : FIXED_THRESHOLD;

  // NOISE STATE INPUT LOGIC:
  // Enter noisy state when filtered microphone amplitude reaches/exceeds threshold.
  if (!noiseDetected && filteredLevel >= activeThreshold) {
    noiseDetected = true;
  }
  // Leave noisy state only after falling below threshold minus hysteresis.
  else if (noiseDetected && filteredLevel < (activeThreshold - HYSTERESIS)) {
    noiseDetected = false;
  }

  // BOARD -> WEBSITE OUTPUT #1:
  // "SCI," identifies the following integer as the filtered microphone ADC level.
  Serial.print(F("SCI,"));
  Serial.println((int)(filteredLevel + 0.5f)); // println appends newline for browser line parsing.

  // BOARD -> WEBSITE OUTPUT #2:
  // "STATE,1" means threshold exceeded; "STATE,0" means below release threshold.
  Serial.print(F("STATE,"));
  Serial.println(noiseDetected ? 1 : 0); // Send binary state and newline to the Web Serial reader.

  // Small loop delay; the sensor sampling and serial transmission repeat continuously.
  delay(8);
}
