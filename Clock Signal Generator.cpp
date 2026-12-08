#include <Arduino.h>

// setup LEDs on pins 6, 9, and TX (D3)
void SetupLEDs() {
  DDRD |= (1 << 7);
  DDRB |= (1 << 5);
  DDRD |= (1 << 3);
}

// update LEDs based on the percentage 
void updateLEDs(uint8_t Percent) {
  if (Percent < 25) {
    // turning on pin 6 and turn off pins 9 and TX (D3)
    PORTD |= (1 << 7);
    PORTB &= ~(1 << 5);
    PORTD &= ~(1 << 3);
  } else if (Percent < 50) {
    // turning on pin 9 and turn off pins 6 and TX (D3)
    PORTB |= (1 << 5);
    PORTD &= ~(1 << 7);
    PORTD &= ~(1 << 3);
  } else if (Percent < 75) {
    // turning on pin TX (D3) and turn off pins 6 and 9
    PORTD |= (1 << 3);
    PORTB &= ~(1 << 5);
    PORTD &= ~(1 << 7);
  } else {
    // turning on all pins
    PORTD |= (1 << 3);
    PORTB |= (1 << 5);
    PORTD |= (1 << 7);
  }
}

// why Timer 1:
// I setup Timer 1 for PWM so that I could output PWM signals on OC1B
// Timer 1 is a 16-bit timer which allows me to have that higher resolution we want
// by having Timer 1 in Fast PWM mode, I can have PWM signals with different frequencies
// 
// PWM Output Pin: Pad #10 / DB6
//
// Why Pad #10: 
// I chose pin 10 because I know it provides a versatile PWM output capability
// as it is associted with Timer 1 which meets the requirements listed in the exam manual
void SetupTimerPWM() {
  // setting Pad #10 as output for PWM
  DDRB |= (1 << 6);

  // set up Timer 1 for Fast PWM mode 15 (TOP = OCR1A), non-inverting on OC1B, no prescaler.
  // Assign (=) rather than OR (|=): the Arduino core's init() already configured Timer 1
  // with a /64 prescaler, and OR-ing would leave CS11 set and run the timer 64x slower.
  TCCR1A = (1 << WGM11) | (1 << WGM10) | (1 << COM1B1);
  TCCR1B = (1 << WGM13) | (1 << WGM12) | (1 << CS10);

  // set frequency to 1kHz: f = F_CPU / (TOP + 1) -> TOP = 16000000 / 1000 - 1 = 15999
  OCR1A = 15999; // set top value for PWM frequency
  OCR1B = 8000;  // set compare value for 50% duty cycle
}

// setup ADC for reading potentiometer value
void setupADC() {
  // set Pad #12 (PD6) as input for ADC because it is ADC channel 9 (MUX5 + MUX0)
  // and it is easily accessible
  DDRD &= ~(1 << 6);

  // make ADC use AVcc as reference, MUX[4:0] = 00001 (with MUX5 below -> ADC9, pin 12)
  ADMUX = (1 << REFS0) | 1;

  // turn on ADC, start conversion, enable auto trigger, set prescaler to 128
  ADCSRA = (1 << ADEN) | (1 << ADATE) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

  // turn off the digital input buffer on the ADC9 pin (writing 0 would turn it ON)
  DIDR2 |= (1 << ADC9D);

  // turn on high speed mode, select ADC9 (MUX5), free-running trigger (ADTS = 0)
  ADCSRB = (1 << ADHSM) | (1 << MUX5);

  // start the first conversion
  ADCSRA |= (1 << ADSC);
}

uint16_t translateADCtoFreq(uint16_t ADCval) {
  // converting ADC into frequency
  // (32-bit math: 1023 * 3000 overflows the 16-bit int on AVR, and the result
  //  1000-4000 does not fit in a uint8_t)
  uint16_t freqInHz = (uint16_t)(((uint32_t)ADCval * 3000UL) / 1023UL) + 1000;

  // makes sure that the frequency remains within 1kHz-4kHz range
  if (freqInHz < 1000) {
    freqInHz = 1000;
  } else if (freqInHz > 4000) {
    freqInHz = 4000;
  }

  return freqInHz;
}

// set PWM frequency while maintaining 50% duty cycle
void SetPWMFreq(uint16_t freqInHz) {
  if (freqInHz == 0) {
    freqInHz = 1;
  }

  // calculate OCR value for desired frequency (Fast PWM, prescaler 1: f = F_CPU / (TOP + 1))
  // done in 32 bits so the range check below can actually catch values above 0xFFFF
  uint32_t ocrValue = (F_CPU / (uint32_t)freqInHz) - 1;

  // makes sure that the ocrValue remains within range
  if (ocrValue > 0xFFFF) {
    ocrValue = 0xFFFF;
  } else if (ocrValue == 0) {
    ocrValue = 1;
  }

  // updating OCR1A to change the frequency and OCR1B to maintain 50% duty cycle
  OCR1A = (uint16_t)ocrValue;
  OCR1B = (uint16_t)((ocrValue + 1) / 2);
}

void setup() {
  Serial.begin(9600);
  SetupLEDs();
  SetupTimerPWM();
  setupADC();
}

void loop() {
  uint16_t adc = ADCW; // read the ADC once so every use below sees the same sample
  uint8_t percent = (uint8_t)(((uint32_t)adc * 100UL) / 1023UL); // 0-1023 -> 0-100%

  SetPWMFreq(translateADCtoFreq(adc));
  updateLEDs(percent);
  // printing the ADC value as a percentage
  Serial.println(percent);
  delay(100); // Update 10 times a second
}