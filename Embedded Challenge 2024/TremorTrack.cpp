#include <Adafruit_CircuitPlayground.h>
#include "arduinoFFT.h"

#define MIN_TREMOR_DURATION 3000UL // tremor must persist for 3 seconds (3000 ms) before it is confirmed

/*
NOTE: SAMPLE_SIZE is 64. 256 samples need 2 KB for the FFT buffers alone, which does not
fit in the ATmega32U4's 2.5 KB of RAM alongside the rest of the program.

-> turn the switch on to begin data collection (should make a beep noise)
-> turn the switch off to stop data collection (should make a different noise)
-> if there is a potential tremor it will show white NeoPixels blinking
-> if there is no tremor being detected it shouldn't display anything
-> if there is a mild tremor it should light up green for NeoPixels 1-5
-> if there is a moderate tremor it should light up blue for NeoPixels 1-8
-> if there is a severe tremor it should light up red for NeoPixels 1-10
   (should beep three times before lighting up)
*/

const uint16_t SAMPLE_SIZE = 64; // must be a power of 2; 256 does not fit in RAM
const float SAMPLING_FREQUENCY = 100.0;

float realData[SAMPLE_SIZE];
float imagData[SAMPLE_SIZE] = {0};
const uint8_t CALIBRATION_WINDOWS = 8; // FFT windows (~0.64 s each) used to learn the baseline
float magnitudes[CALIBRATION_WINDOWS];
int magnitudeIndex = 0;
bool collectingData = false;
bool dataCollected = false;

float threshold = 0;
float peakMagnitude = 0;
float peakFrequency = 0;

float mildThreshold = 1.50;
float moderateThreshold = 3.0;
float severeThreshold = 5.0;

unsigned long tremorStartTime = 0;
bool tremorOngoing = false;
int lastSeverity = 0;

void collectAccelerometerData();
void processFFT();
void determineTremorPresence(float frequency, float magnitude);
void adjustThreshold();
void finalizeThresholds();
void checkSwitchAndToggleCollection();
void displaySeverity(int severity);
void manageTremorConfirmation();


ArduinoFFT<float> fft(realData, imagData, SAMPLE_SIZE, SAMPLING_FREQUENCY);

void setup() {
  CircuitPlayground.begin();
  CircuitPlayground.playTone(200, 500);
  delay(100);
  DDRF &= ~(1 << 4); // configure PF4 as input with pull-up
  PORTF |= (1 << 4);
}

void loop() {
  checkSwitchAndToggleCollection();
  if (collectingData) {
    collectAccelerometerData();
    processFFT();
    adjustThreshold();
    CircuitPlayground.playTone(200, 500);
    delay(100);
  } else if (dataCollected) {
    collectAccelerometerData();
    processFFT();
    determineTremorPresence(peakFrequency, peakMagnitude);
    manageTremorConfirmation();
    delay(500); // delay to throttle the output and processing
  }
}

void collectAccelerometerData() {
  unsigned long period = 1000000 / SAMPLING_FREQUENCY;
  unsigned long lastMicros = micros();
  for (int i = 0; i < SAMPLE_SIZE; i++) {
    while (micros() - lastMicros < period); // wait for the next sample period
    lastMicros += period;
    float x = CircuitPlayground.motionX();
    float y = CircuitPlayground.motionY();
    float z = CircuitPlayground.motionZ();
    realData[i] = sqrt(x * x + y * y + z * z);
    imagData[i] = 0;
  }
}

void processFFT() {
  // remove gravity (~9.8 m/s^2 DC offset) so it does not leak into the low-frequency bins
  fft.dcRemoval();
  fft.windowing(FFT_WIN_TYP_HANN, FFT_FORWARD, true);
  fft.compute(FFT_FORWARD);
  fft.complexToMagnitude();

  peakMagnitude = 0;
  peakFrequency = 0;
  for (int i = 1; i < SAMPLE_SIZE / 2; i++) {
    float frequency = (i * SAMPLING_FREQUENCY) / SAMPLE_SIZE;
    float magnitude = (realData[i] * 2) / SAMPLE_SIZE;
    if (frequency >= 3.0 && frequency <= 6.0 && magnitude > peakMagnitude) {
      peakMagnitude = magnitude;
      peakFrequency = frequency;
    }
  }
}

void checkSwitchAndToggleCollection() {
  static bool lastSwitchState = LOW;
  bool currentSwitchState = !(PINF & (1 << 4));

  if (lastSwitchState != currentSwitchState) {
    lastSwitchState = currentSwitchState;
    collectingData = currentSwitchState; // toggle data collection based on switch
    if (collectingData) {
      CircuitPlayground.playTone(500, 100);
      delay(100);
      dataCollected = false;
      magnitudeIndex = 0;
    } else {
      CircuitPlayground.playTone(1000, 200);
      delay(100);
      // switch turned off before calibration finished: use what was collected so far
      if (!dataCollected) {
        finalizeThresholds();
      }
      dataCollected = true;
    }
  }
}

void adjustThreshold() {
  if (magnitudeIndex < CALIBRATION_WINDOWS) {
    magnitudes[magnitudeIndex++] = peakMagnitude;
  }
  if (magnitudeIndex >= CALIBRATION_WINDOWS) {
    finalizeThresholds();
    collectingData = false;
    dataCollected = true;
  }
}

// compute thresholds from the calibration windows collected so far
void finalizeThresholds() {
  if (magnitudeIndex < 2) {
    return; // not enough data: keep the current/default thresholds
  }

  float sum = 0, sumSq = 0;
  for (int i = 0; i < magnitudeIndex; i++) {
    sum += magnitudes[i];
    sumSq += magnitudes[i] * magnitudes[i];
  }
  float mean = sum / magnitudeIndex;
  float variance = (sumSq / magnitudeIndex) - (mean * mean);
  if (variance < 0) {
    variance = 0; // float rounding can make this slightly negative -> sqrt would give NaN
  }
  float stddev = sqrt(variance);
  // a perfectly still baseline gives stddev ~ 0, which would flag any noise as a tremor
  const float MIN_STDDEV = 0.05;
  if (stddev < MIN_STDDEV) {
    stddev = MIN_STDDEV;
  }

  mildThreshold = mean + stddev;
  moderateThreshold = mean + 2 * stddev;
  severeThreshold = mean + 3 * stddev;
  threshold = mean + 2 * stddev;
}


int calculateSeverity(float magnitude) {
    if (magnitude > severeThreshold) {
        return 3;
    } else if (magnitude > moderateThreshold) {
        return 2;
    } else if (magnitude > mildThreshold) {
        return 1;
    } else {
        return 0;
    }
}

void determineTremorPresence(float frequency, float magnitude) {
    unsigned long currentMillis = millis();

    if (frequency >= 2 && frequency <= 8) {
        int currentSeverity = calculateSeverity(magnitude);
        if (currentSeverity > 0) {
            if (!tremorOngoing) {
                tremorOngoing = true;
                tremorStartTime = currentMillis;
                lastSeverity = currentSeverity;
            } else if (currentSeverity > lastSeverity) {
                lastSeverity = currentSeverity; // report the worst severity seen during this tremor
            }
            uint32_t color = 0xFFFFFF;
            for (int i = 0; i < 10; i++) {
              CircuitPlayground.setPixelColor(i, color);
              delay(100);
              CircuitPlayground.clearPixels();
            }
            delay(100);         
        } else {
            tremorOngoing = false;
        }
    } else {
        tremorOngoing = false;
    }
}

void manageTremorConfirmation() {
    unsigned long currentMillis = millis();
    if (tremorOngoing && (currentMillis - tremorStartTime >= MIN_TREMOR_DURATION)) {
        displaySeverity(lastSeverity);
        tremorOngoing = false;  // reset after confirming tremor
    }
}

void displaySeverity(int severity) {
  CircuitPlayground.clearPixels();
  uint32_t color;
  int pixelsToLight = 0;

  switch (severity) {
    case 1:  // mild tremor
      color = 0x00FF00;
      pixelsToLight = 5;
      break;
    case 2:  // moderate tremor
      color = 0x0000FF;
      pixelsToLight = 8;
      break;
    case 3:  // severe tremor
      color = 0xFF0000;
      pixelsToLight = 10;
      CircuitPlayground.playTone(1000, 200);
      delay(100);
      CircuitPlayground.playTone(1000, 200);
      delay(100);
      CircuitPlayground.playTone(1000, 200);
      delay(100);
      break;
    default:
      color = 0;  // no tremor detected
      pixelsToLight = 0;
      break;
  }

  for (int i = 0; i < pixelsToLight; i++) {
    CircuitPlayground.setPixelColor(i, color);
    delay(100);
  }

  delay(500);
  CircuitPlayground.clearPixels();
}