#include "Particle.h"
#include "neopixel.h"

const int LIGHT_PIN = A0; // Light sensor at A0
const int MOISTURE_PIN = A1; // Moisture sensor at A1

// NeoPixel Setup on MO (SPI)
#define PIXEL_PIN   SPI
#define PIXEL_COUNT 1     // Increase if you have multiple LEDs on your strip/ring
#define PIXEL_TYPE  WS2812B

Adafruit_NeoPixel strip(PIXEL_COUNT, PIXEL_PIN, PIXEL_TYPE);

int lightLevel = 0;
String lightStatus = "UNKNOWN";
int colorStep = 0;

// Threshold to test light vs. dark (low values are bright, high values are dark)
const int LIGHT_THRESHOLD = 1500;
const int ADC_MAX = 4095;

if (moistureCategory(reading) == "DRY") {
  strip.setPixelColor(0, PixelColorRed);
  strip.show();
} else if (moistureCategory(reading) == "MOIST") {
  strip.setPixelColor(0, PixelColorBlue);
  strip.show();
} else if (moistureCategory(reading) == "SATURATED") {
  strip.setPixelColor(0, PixelColorGreen);
  strip.show();
} else if (moistureCategory(reading) == "SUPER SATURATED") {
  strip.setPixelColor(0, PixelColorPurple);
  strip.show();
} else {
  strip.setPixelColor(0, PixelColorOff);
  strip.show();
}

void setLED(uint8_t r, uint8_t g, uint8_t b) {
    for (int i = 0; i < PIXEL_COUNT; i++) {
        strip.setPixelColor(i, strip.Color(r, g, b));
    }
    strip.show();
}

void setup() {
    Serial.begin(9600);

    strip.begin();
    strip.setBrightness(80);
    strip.show();

    // Expose values to Particle Console so you can see them online too
    Particle.variable("lightLvl", lightLevel);
    Particle.variable("lightStatus", lightStatus);
}

void loop() {
  int PixelColorBlue = strip.Color(   0, 0, 100);
  int PixelColorRed  = strip.Color(  0,   100,   0);
  int PixelColorPurple = strip.Color(  0,   100, 100);
  int PixelColorGreen = strip.Color(  0,   100,   0);
  int PixelColorOff = strip.Color(  0,  0,   0);

  // 1. Read Light Sensor on A0 (0 = bright light, 4095 = pitch black)
  lightLevel = ADC_MAX - analogRead(LIGHT_PIN);

  if (lightLevel <= LIGHT_THRESHOLD) {
      lightStatus = "LIGHT DETECTED";
  } else {
      lightStatus = "DARK";
  }

  // 2. Output values to USB Serial Monitor
  Serial.printlnf("Light Sensor (A0): %d  |  Status: %s", lightLevel, lightStatus.c_str());

  // 3. Cycle NeoPixel between Red -> Green -> Blue every 1 second
  if (colorStep == 0) {
      setLED(255, 0, 0); // Red
      Serial.println("LED Color: RED");
  } else if (colorStep == 1) {
      setLED(0, 255, 0); // Green
      Serial.println("LED Color: GREEN");
  } else {
      setLED(0, 0, 255); // Blue
      Serial.println("LED Color: BLUE");
  }

  colorStep = (colorStep + 1) % 3; // Loops 0 -> 1 -> 2 -> 0

  delay(1000);
}
// kashvi's comment