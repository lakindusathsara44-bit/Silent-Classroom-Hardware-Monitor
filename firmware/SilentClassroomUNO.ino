/*
 * SILENT CLASSROOM INDICATOR — AUTONOMOUS ARDUINO FIRMWARE
 * Board: Arduino UNO (ATmega328P), microphone: MAX4466.
 *
 * INPUTS:
 *   MAX4466 VCC -> 5V, GND -> GND, OUT -> A0 (analog microphone signal).
 *   Browser commands over USB serial at 115200 baud:
 *     MODE,WEB | MODE,FIXED | TH,<1..1023> | RESET | SILENCE
 *
 * OUTPUTS:
 *   USB serial telemetry: SCI,<ADC>, STATE,0/1, TIMER,<seconds>,
 *   ALARM,0/1, BUZZER,0/1, CFG,<mode>,<threshold>, ACK,<command>,<value>.
 *   Physical LEDs: green D5, yellow D6, red D7 (each through its own resistor).
 *   Physical active buzzer: D8 through a suitable transistor driver.
 *
 * SAFETY ARCHITECTURE:
 *   The 5-minute timer, 1.5-second silence grace period and physical alarm
 *   run here using millis(). They do NOT depend on the browser, USB cable,
 *   laptop power state, browser tab visibility, or requestAnimationFrame.
 *
 *   The alarm is latched until a sustained quiet period resets the episode,
 *   or the operator sends SILENCE. Automatic buzzer timeout is 300 seconds;
 *   the red LED remains on to show that the alert occurred until reset/silence.
 *
 * NOTE: ADC counts are relative readings, not calibrated dB/SPL.
 */
#include <string.h>
#include <stdlib.h>

const byte MIC_PIN = A0;                 // INPUT: MAX4466 analog output.
const byte GREEN_LED_PIN = 5;             // OUTPUT: normal/quiet indicator (use series resistor).
const byte YELLOW_LED_PIN = 6;            // OUTPUT: high-noise warning indicator (use series resistor).
const byte RED_LED_PIN = 7;               // OUTPUT: latched alert indicator (use series resistor).
const byte BUZZER_PIN = 8;                // OUTPUT: active buzzer via transistor driver.

const unsigned int SAMPLE_COUNT = 180;    // ADC samples per measurement window.
const unsigned int SAMPLE_GAP_US = 60;    // Delay between successive analog readings.
const float ATTACK_TIME_MS = 70.0;        // Filter responds quickly when noise increases.
const float RELEASE_TIME_MS = 650.0;      // Filter decays more slowly when noise decreases.
const int FIXED_THRESHOLD = 20;           // ADC margin above the measured quiet-room baseline.
const int HYSTERESIS = 6;
const byte CALIBRATION_SAMPLE_COUNT = 80;  // About 2-3 seconds of quiet-room samples.                 // Prevents rapid state switching near threshold.
const unsigned long SILENCE_GRACE_MS = 1500UL; // Quiet must persist this long to reset episode.
const unsigned long QUALIFY_MS = 300000UL;     // Five minutes of sustained noisy episode.
const unsigned long BUZZER_MAX_MS = 300000UL;  // Buzzer auto-off after five minutes.

float filteredLevel = 0.0;
bool filterInitialized = false;
unsigned long previousSampleTime = 0;
bool webMode = false;
int websiteThreshold = 20;                // WEB-mode ADC margin above the quiet baseline.
float noiseFloor = 0.0f;
bool baselineInitialized = false;
bool calibrating = false;
unsigned int calibrationCount = 0;
unsigned long calibrationSum = 0;
unsigned long lastBaselineReportMs = 0;
bool noiseDetected = false;
bool episodeActive = false;
bool alarmLatched = false;
bool buzzerMuted = false;
bool alarmSuppressed = false; // SILENCE prevents re-trigger until the current episode resets.
unsigned long noisyStartMs = 0;
unsigned long lastLoudMs = 0;
unsigned long alarmStartMs = 0;
unsigned long lastTelemetryMs = 0;
unsigned long lastTimerReportMs = 0;
bool lastReportedAlarm = false;
bool lastReportedBuzzer = false;
unsigned long previousLoopMs = 0;
unsigned long noisyAccumulatedMs = 0;
char commandBuffer[32];
byte commandIndex = 0;

int activeMargin() {
  // TH is a margin above the quiet-room baseline, not an absolute microphone ADC value.
  return webMode ? websiteThreshold : FIXED_THRESHOLD;
}

int activeThreshold() {
  // Convert the selected margin into the effective ADC trigger level.
  const int threshold = (int)(noiseFloor + activeMargin() + 0.5f);
  return constrain(threshold, 1, 1023);
}

void setOutputs(bool warning, bool alarm, bool normal) {
  // Physical LED outputs: exactly one visual state is selected at a time.
  digitalWrite(GREEN_LED_PIN, normal ? HIGH : LOW);
  digitalWrite(YELLOW_LED_PIN, warning ? HIGH : LOW);
  digitalWrite(RED_LED_PIN, alarm ? HIGH : LOW);

  // Physical active buzzer is controlled separately from the red alert LED.
  // This allows the buzzer to auto-mute while the red LED remains latched.
  const bool buzzerOn = alarmLatched && !buzzerMuted &&
    (millis() - alarmStartMs < BUZZER_MAX_MS);
  digitalWrite(BUZZER_PIN, buzzerOn ? HIGH : LOW);
}

void sendConfiguration() {
  // BOARD -> WEBSITE: tell dashboard the actual mode and effective ADC threshold.
  Serial.print(F("CFG,"));
  Serial.print(webMode ? F("WEB,") : F("FIXED,"));
  Serial.println(activeMargin());
}

void sendBuzzerState(bool force = false) {
  // BOARD -> WEBSITE: report actual physical buzzer output, including auto-mute.
  const bool buzzerOn = alarmLatched && !buzzerMuted &&
    (millis() - alarmStartMs < BUZZER_MAX_MS);
  if (force || buzzerOn != lastReportedBuzzer) {
    Serial.print(F("BUZZER,"));
    Serial.println(buzzerOn ? 1 : 0);
    lastReportedBuzzer = buzzerOn;
  }
}

void sendAlarmState(bool force = false) {
  // BOARD -> WEBSITE: send ALARM only when state changes, unless force=true.
  if (force || alarmLatched != lastReportedAlarm) {
    Serial.print(F("ALARM,"));
    Serial.println(alarmLatched ? 1 : 0);
    lastReportedAlarm = alarmLatched;
  }
}

void acknowledge(const char* command, const char* value) {
  // BOARD -> WEBSITE: explicit confirmation so UI can show pending/confirmed state.
  Serial.print(F("ACK,"));
  Serial.print(command);
  Serial.print(',');
  Serial.println(value);
}

void resetEpisode() {
  // Reset the current high-noise episode after sustained quiet or RESET command.
  episodeActive = false;
  noiseDetected = false;
  alarmLatched = false;
  buzzerMuted = false;
  noisyStartMs = 0;
  lastLoudMs = 0;
  noisyAccumulatedMs = 0;
  alarmSuppressed = false;
  alarmStartMs = 0;
  setOutputs(false, false, true);
  sendAlarmState(true);
  sendBuzzerState(true);
}

void activateAlarm() {
  // Start the physical alert once the high-noise episode reaches five minutes.
  if (alarmLatched || alarmSuppressed) return;
  alarmLatched = true;
  buzzerMuted = false;
  alarmStartMs = millis();
  setOutputs(false, true, false);
  sendAlarmState(true);
}

void processCommand(char* command) {
  // Browser -> UNO command parser. All commands arrive as newline-terminated text.
  if (strcmp(command, "MODE,FIXED") == 0) {
    webMode = false;
    noiseDetected = false;
    acknowledge("MODE", "FIXED");
    sendConfiguration();
  } else if (strcmp(command, "MODE,WEB") == 0) {
    webMode = true;
    noiseDetected = false;
    acknowledge("MODE", "WEB");
    sendConfiguration();
  } else if (strcmp(command, "CAL") == 0) {
    // CAL starts a quiet-room baseline measurement on the actual microphone.
    resetEpisode();
    calibrating = true;
    calibrationCount = 0;
    calibrationSum = 0;
    acknowledge("CAL", "STARTED_KEEP_QUIET");
  } else if (strncmp(command, "TH,", 3) == 0) {
    const int value = atoi(command + 3);
    if (value >= 1 && value <= 200) {
      websiteThreshold = value;
      char valueText[8];
      itoa(websiteThreshold, valueText, 10);
      acknowledge("TH", valueText);
      sendConfiguration();
    } else {
      acknowledge("ERROR", "TH_RANGE_1_TO_200");
    }
  } else if (strcmp(command, "RESET") == 0) {
    resetEpisode();
    acknowledge("RESET", "OK");
  } else if (strcmp(command, "SILENCE") == 0) {
    // Operator mutes buzzer and clears the latched alert; monitoring continues.
    alarmLatched = false;
    buzzerMuted = true;
    alarmSuppressed = true;
    alarmStartMs = 0;
    setOutputs(episodeActive, false, !episodeActive);
    sendAlarmState(true);
    sendBuzzerState(true);
    acknowledge("SILENCE", "OK");
  } else {
    acknowledge("ERROR", "UNKNOWN_COMMAND");
  }
}

void readSerialCommands() {
  // USB SERIAL INPUT: collect bytes without blocking microphone sampling for long.
  while (Serial.available() > 0) {
    const char incoming = (char)Serial.read();
    if (incoming == '\n' || incoming == '\r') {
      if (commandIndex > 0) {
        commandBuffer[commandIndex] = '\0';
        processCommand(commandBuffer);
        commandIndex = 0;
      }
    } else if (commandIndex < sizeof(commandBuffer) - 1) {
      commandBuffer[commandIndex++] = incoming;
    } else {
      // Overlong command: discard it safely and wait for the next line ending.
      commandIndex = 0;
    }
  }
}

void setup() {
  // Configure all physical indicator/alarm pins as digital outputs.
  pinMode(GREEN_LED_PIN, OUTPUT);
  pinMode(YELLOW_LED_PIN, OUTPUT);
  pinMode(RED_LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  // Microphone signal is sampled as an analog input.
  pinMode(MIC_PIN, INPUT);

  // USB serial connection must match Web Serial's baudRate: 115200.
  Serial.begin(115200);

  // Safe power-on state: green indicator on, warning/alarm outputs off.
  setOutputs(false, false, true);
  sendConfiguration();
  Serial.println(F("ALARM,0"));
  Serial.println(F("STATE,0"));
  Serial.println(F("TIMER,0"));
  Serial.println(F("BUZZER,0"));
  previousLoopMs = millis();
}

void loop() {
  // Receive and process any browser commands.
  readSerialCommands();

  // Measure microphone peak-to-peak amplitude across one sampling window.
  int signalMin = 1023;
  int signalMax = 0;
  for (unsigned int i = 0; i < SAMPLE_COUNT; i++) {
    const int sampleValue = analogRead(MIC_PIN);
    if (sampleValue < signalMin) signalMin = sampleValue;
    if (sampleValue > signalMax) signalMax = sampleValue;
    delayMicroseconds(SAMPLE_GAP_US);
  }
  const int peakToPeak = signalMax - signalMin;
  const unsigned long now = millis();
  const unsigned long loopDeltaMs = now - previousLoopMs;
  previousLoopMs = now;
  const bool wasNoiseDetected = noiseDetected;

  // Initialize the smoothing filter from the first valid measurement.
  if (!filterInitialized) {
    filteredLevel = (float)peakToPeak;
    previousSampleTime = now;
    filterInitialized = true;
  } else {
    float elapsedMs = (float)(now - previousSampleTime);
    previousSampleTime = now;
    if (elapsedMs > 250.0) elapsedMs = 250.0;
    const float timeConstant = ((float)peakToPeak > filteredLevel)
      ? ATTACK_TIME_MS : RELEASE_TIME_MS;
    const float alpha = elapsedMs / (timeConstant + elapsedMs);
    filteredLevel += ((float)peakToPeak - filteredLevel) * alpha;
  }

  // Establish a startup baseline, then slowly follow quiet-room drift only while quiet.
  if (!baselineInitialized) {
    noiseFloor = filteredLevel;
    baselineInitialized = true;
  } else if (!calibrating && !noiseDetected && !episodeActive) {
    // Very slow adaptation avoids teaching sustained classroom noise as the new baseline.
    noiseFloor += (filteredLevel - noiseFloor) * 0.002f;
  }

  // CAL samples the actual microphone in a quiet room; detection is paused until complete.
  if (calibrating) {
    calibrationSum += (unsigned long)(filteredLevel + 0.5f);
    calibrationCount++;
    noiseDetected = false;
    if (calibrationCount >= CALIBRATION_SAMPLE_COUNT) {
      noiseFloor = (float)calibrationSum / (float)calibrationCount;
      baselineInitialized = true;
      calibrating = false;
      Serial.print(F("BASE,"));
      Serial.println((int)(noiseFloor + 0.5f));
      acknowledge("CAL", "COMPLETE");
      sendConfiguration();
    }
  }

  // Apply baseline-relative threshold and hysteresis to prevent state flicker.
  const int threshold = activeThreshold();
  if (!calibrating) {
    if (!noiseDetected && filteredLevel >= threshold) {
      noiseDetected = true;
    } else if (noiseDetected && filteredLevel < max(0, threshold - HYSTERESIS)) {
      noiseDetected = false;
    }
  }

  // Start/refresh the noisy episode when sound is above threshold.
  // Add elapsed time only when both the previous and current readings are loud.
  // A short quiet dip therefore pauses qualification time rather than counting silence.
  if (noiseDetected) {
    if (!episodeActive) {
      episodeActive = true;
      noisyStartMs = now;
      noisyAccumulatedMs = 0;
    }
    if (wasNoiseDetected) noisyAccumulatedMs += loopDeltaMs;
    lastLoudMs = now;
  }

  // A brief dip pauses elapsed noisy time; sustained quiet resets the episode.
  if (episodeActive && !noiseDetected && (now - lastLoudMs >= SILENCE_GRACE_MS)) {
    resetEpisode();
  }

  // Trigger after 300 seconds of accumulated above-threshold time.
  if (episodeActive && !alarmLatched && !alarmSuppressed && noisyAccumulatedMs >= QUALIFY_MS) {
    activateAlarm();
  }

  // The buzzer has a maximum on-time; red LED remains latched until reset/silence.
  if (alarmLatched && !buzzerMuted && (now - alarmStartMs >= BUZZER_MAX_MS)) {
    buzzerMuted = true;
  }

  // Update physical LEDs and buzzer from the current Arduino-owned state.
  const bool warning = episodeActive && !alarmLatched;
  setOutputs(warning, alarmLatched, !episodeActive && !alarmLatched);

  // BOARD -> WEBSITE live microphone signal and binary threshold state.
  if (now - lastTelemetryMs >= 50UL) {
    Serial.print(F("SCI,"));
    Serial.println((int)(filteredLevel + 0.5f));
    Serial.print(F("STATE,"));
    Serial.println(noiseDetected ? 1 : 0);
    lastTelemetryMs = now;
  }
  if (now - lastBaselineReportMs >= 500UL) {
    Serial.print(F("BASE,"));
    Serial.println((int)(noiseFloor + 0.5f));
    lastBaselineReportMs = now;
  }

  // BOARD -> WEBSITE timer telemetry once per second, independent of browser clock.
  if (now - lastTimerReportMs >= 1000UL) {
    const unsigned long elapsed = episodeActive ? noisyAccumulatedMs / 1000UL : 0UL;
    Serial.print(F("TIMER,"));
    Serial.println(elapsed);
    lastTimerReportMs = now;
  }

  // Keep browser aware if the buzzer auto-muted but the red alert remains latched.
  sendAlarmState();
  sendBuzzerState();
}
