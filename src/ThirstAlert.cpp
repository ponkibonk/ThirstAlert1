#include "Particle.h"

SYSTEM_MODE(AUTOMATIC);

SerialLogHandler logHandler(LOG_LEVEL_INFO);

const int LIGHT_PIN = A0;
const int MOISTURE_PIN = A1;
const int SPEAKER_PIN = A5;
const int ADC_MAX = 4095;
const unsigned long SENSOR_INTERVAL_MS = 1000;

// Reads light and controls the Photon 2 RGB LED and the speaker.
class PlantLocationFinder {
private:
    int lightPin;
    int speakerPin;
    int targetLight;
    bool active;
    bool ledOn;
    unsigned long lastBlink;

public:
    PlantLocationFinder(int sensorPin, int soundPin) :
            lightPin(sensorPin), speakerPin(soundPin), targetLight(0),
            active(false), ledOn(false), lastBlink(0) {
    }

    void begin() {
        pinMode(lightPin, INPUT);
        pinMode(speakerPin, OUTPUT);
    }

    void activate(int desiredLight) {
        targetLight = desiredLight;
        active = true;
        ledOn = false;
        lastBlink = millis();
        RGB.control(true);
        RGB.color(0, 0, 0);
    }

    void update(int currentLight) {
        if (!active) {
            return;
        }

        if (currentLight >= targetLight) {
            RGB.color(0, 255, 0);
            tone(speakerPin, 1000, 500);
            active = false;
            Log.info("Desired light level reached");
            return;
        }

        unsigned long now = millis();
        if (now - lastBlink >= 500) {
            lastBlink = now;
            ledOn = !ledOn;
            RGB.color(ledOn ? 255 : 0, 0, 0);
        }
    }

    bool isActive() const {
        return active;
    }
};

// Converts the moisture sensor's ADC reading to voltage, then applies
// the supplied calibration equation: moisture level = 50.9 * voltage + 89.3.
class SoilMoistureMonitor {
private:
    int sensorPin;
    double targetLevel;
    bool targetSet;

public:
    explicit SoilMoistureMonitor(int pin) :
            sensorPin(pin), targetLevel(0.0), targetSet(false) {
    }

    void begin() {
        pinMode(sensorPin, INPUT);
    }

    double read(int &rawReading) {
        rawReading = analogRead(sensorPin);
        double voltage = (rawReading * 3.3) / ADC_MAX;
        return (50.9 * voltage) + 89.3;
    }

    void setTarget(double desiredLevel) {
        targetLevel = desiredLevel;
        targetSet = true;
    }

    bool isHappy(double currentLevel) const {
        return targetSet && currentLevel >= targetLevel;
    }
};

PlantLocationFinder locationFinder(LIGHT_PIN, SPEAKER_PIN);
SoilMoistureMonitor moistureMonitor(MOISTURE_PIN);

int currentLightLevel = 0;
int targetLightLevel = 0;
int locationFinderActive = 0;
int rawMoistureReading = 0;
double currentMoistureLevel = 0.0;
double targetMoistureLevel = 0.0;
int moistureTargetSet = 0;
int plantHappy = 0;
unsigned long lastSensorRead = 0;

// Website cloud function: pass the desired analog light reading (0-4095).
int startLocationFinder(String command) {
    command.trim();
    if (command.length() == 0) {
        return -1;
    }
    for (unsigned int i = 0; i < command.length(); i++) {
        if (!isDigit(command.charAt(i))) {
            return -1;
        }
    }

    int desiredLight = command.toInt();
    if (desiredLight < 0 || desiredLight > ADC_MAX) {
        return -1;
    }

    targetLightLevel = desiredLight;
    locationFinder.activate(targetLightLevel);
    locationFinderActive = 1;
    return targetLightLevel;
}

// Website cloud function: pass the desired value from the moisture equation.
int setMoistureTarget(String command) {
    command.trim();
    if (command.length() == 0) {
        return -1;
    }

    bool hasDigit = false;
    bool hasDecimalPoint = false;
    for (unsigned int i = 0; i < command.length(); i++) {
        char character = command.charAt(i);
        if (isDigit(character)) {
            hasDigit = true;
        } else if (character == '.' && !hasDecimalPoint) {
            hasDecimalPoint = true;
        } else {
            return -1;
        }
    }
    if (!hasDigit) {
        return -1;
    }

    targetMoistureLevel = command.toFloat();
    moistureMonitor.setTarget(targetMoistureLevel);
    moistureTargetSet = 1;
    plantHappy = moistureMonitor.isHappy(currentMoistureLevel) ? 1 : 0;
    return 1;
}

void setup() {
    locationFinder.begin();
    moistureMonitor.begin();

    Particle.variable("lightLevel", currentLightLevel);
    Particle.variable("targetLight", targetLightLevel);
    Particle.variable("finderOn", locationFinderActive);
    Particle.variable("rawReading", rawMoistureReading);
    Particle.variable("moisture", currentMoistureLevel);
    Particle.variable("moistTarget", targetMoistureLevel);
    Particle.variable("targetSet", moistureTargetSet);
    Particle.variable("plantHappy", plantHappy);

    Particle.function("findLocation", startLocationFinder);
    Particle.function("setMoisture", setMoistureTarget);
}

void loop() {
    unsigned long now = millis();
    if (now - lastSensorRead < SENSOR_INTERVAL_MS) {
        return;
    }
    lastSensorRead = now;

    currentLightLevel = analogRead(LIGHT_PIN);
    locationFinder.update(currentLightLevel);
    locationFinderActive = locationFinder.isActive() ? 1 : 0;

    currentMoistureLevel = moistureMonitor.read(rawMoistureReading);
    plantHappy = moistureMonitor.isHappy(currentMoistureLevel) ? 1 : 0;

    Log.info("Raw sensor readings: A0 light=%d, A1 moisture=%d",
             currentLightLevel, rawMoistureReading);
}
