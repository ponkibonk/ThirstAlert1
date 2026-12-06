#include "Particle.h"
#include "neopixel.h"

SYSTEM_MODE(AUTOMATIC);

SerialLogHandler logHandler(LOG_LEVEL_INFO);

const int LIGHT_PIN = A0;
const int MOISTURE_PIN = A1;
const int SPEAKER_PIN = A5;
const int NEOPIXEL_COUNT = 1;
const int ADC_MAX = 4095;
const int LIGHT_MODE_DARK = 0;
const int LIGHT_MODE_DIM = 1;
const int LIGHT_MODE_BRIGHT = 2;
const int LIGHT_MODE_SUPER_BRIGHT = 3;
const int LIGHT_DARK_THRESHOLD = 1000;
const int LIGHT_DIM_THRESHOLD = 500;
const int LIGHT_BRIGHT_THRESHOLD = 100;
const int DRY_MOISTURE_RAW_THRESHOLD = 112;
const unsigned long SENSOR_INTERVAL_MS = 1000;
const unsigned long MOISTURE_ALERT_INTERVAL_MS = 5000;
const unsigned long MOISTURE_ALERT_PULSE_MS = 500;
const unsigned long LIGHT_SUCCESS_SIGNAL_MS = 5000;
const int SAD_TONE_FREQUENCY_HZ = 220;

// On Photon 2, the primary SPI interface drives the NeoPixel on MOSI (MO/S0).
Adafruit_NeoPixel statusPixel(NEOPIXEL_COUNT, SPI, WS2812B);

void setStatusColor(uint8_t red, uint8_t green, uint8_t blue) {
    statusPixel.setPixelColor(0, red, green, blue);
    statusPixel.show();
}

// Reads light and controls the NeoPixel and speaker.
class PlantLocationFinder {
private:
    int lightPin;
    int speakerPin;
    int targetMode;
    int targetLight;
    bool active;
    bool ledOn;
    bool clearPending;
    bool successSignalActive;
    unsigned long lastBlink;
    unsigned long successStartedAt;

public:
    PlantLocationFinder(int sensorPin, int soundPin) :
            lightPin(sensorPin), speakerPin(soundPin), targetMode(-1), targetLight(0),
            active(false), ledOn(false), clearPending(false),
            successSignalActive(false), lastBlink(0), successStartedAt(0) {
    }

    void begin() {
        pinMode(lightPin, INPUT);
        pinMode(speakerPin, OUTPUT);
    }

    void activate(int desiredMode, int desiredLight) {
        targetMode = desiredMode;
        targetLight = desiredLight;
        active = true;
        ledOn = false;
        clearPending = true;
        successSignalActive = false;
        lastBlink = millis();
    }

    bool update(int currentLight, bool allowOutput = true) {
        unsigned long now = millis();
        if (successSignalActive) {
            if (now - successStartedAt >= LIGHT_SUCCESS_SIGNAL_MS) {
                setStatusColor(0, 0, 0);
                successSignalActive = false;
                return true;
            }
            return true;
        }

        if (!active) {
            return false;
        }

        bool targetMet = targetMode == LIGHT_MODE_SUPER_BRIGHT
                ? currentLight < targetLight
                : currentLight > targetLight;
        if (targetMet) {
            active = false;
            clearPending = false;
            successSignalActive = true;
            successStartedAt = now;
            setStatusColor(0, 255, 0);
            noTone(speakerPin);
            tone(speakerPin, 1000, 500);
            Log.info("Light target reached: A0=%d target=%d", currentLight, targetLight);
            return true;
        }

        if (!allowOutput) {
            return false;
        }

        if (clearPending) {
            setStatusColor(0, 0, 0);
            clearPending = false;
            lastBlink = now;
            return false;
        }
        if (now - lastBlink >= 500) {
            lastBlink = now;
            ledOn = !ledOn;
            setStatusColor(ledOn ? 255 : 0, 0, 0);
        }
        return false;
    }

    bool isActive() const {
        return active;
    }

    bool isSuccessSignalActive() const {
        return successSignalActive;
    }
};

// Converts the moisture sensor's ADC reading for display and compares targets
// using the raw ADC reading.
class SoilMoistureMonitor {
private:
    int sensorPin;
    int targetRawReading;
    bool targetSet;
    bool targetReached;

public:
    explicit SoilMoistureMonitor(int pin) :
            sensorPin(pin), targetRawReading(0), targetSet(false),
            targetReached(false) {
    }

    void begin() {
        pinMode(sensorPin, INPUT);
    }

    double read(int &rawReading) {
        rawReading = analogRead(sensorPin);
        double voltage = (rawReading * 3.3) / ADC_MAX;
        return (50.9 * voltage) + 89.3;
    }

    void setTarget(int desiredRawReading) {
        targetRawReading = desiredRawReading;
        targetSet = true;
        targetReached = false;
    }

    bool isHappy(int currentRawReading) const {
        return targetSet && currentRawReading >= targetRawReading;
    }

    bool shouldWarn(int currentRawReading) {
        if (!targetSet) {
            return false;
        }
        if (!targetReached && currentRawReading >= targetRawReading) {
            targetReached = true;
        }
        return targetReached
                ? currentRawReading <= DRY_MOISTURE_RAW_THRESHOLD
                : currentRawReading < targetRawReading;
    }
};

class MoistureAlertController {
private:
    int speakerPin;
    bool stateInitialized;
    bool warningActive;
    bool dryPulseActive;
    unsigned long dryPulseStartedAt;
    unsigned long nextDryAlertAt;

    void startDryAlert(unsigned long now) {
        tone(speakerPin, SAD_TONE_FREQUENCY_HZ, MOISTURE_ALERT_PULSE_MS);
        setStatusColor(255, 0, 0);
        dryPulseActive = true;
        dryPulseStartedAt = now;
        nextDryAlertAt = now + MOISTURE_ALERT_INTERVAL_MS;
    }

public:
    explicit MoistureAlertController(int soundPin) :
            speakerPin(soundPin), stateInitialized(false), warningActive(false),
            dryPulseActive(false), dryPulseStartedAt(0), nextDryAlertAt(0) {
    }

    // Returns true while a dry-moisture alert has priority over the location finder.
    bool update(bool targetSet, bool shouldWarn) {
        if (!targetSet) {
            return false;
        }

        unsigned long now = millis();
        if (!stateInitialized || shouldWarn != warningActive) {
            stateInitialized = true;
            warningActive = shouldWarn;
            dryPulseActive = false;
            noTone(speakerPin);

            if (shouldWarn) {
                startDryAlert(now);
                Log.info("Moisture warning active");
            } else {
                setStatusColor(0, 0, 0);
                Log.info("Moisture warning stopped");
            }
        }

        if (!shouldWarn) {
            return false;
        }

        if (dryPulseActive && now - dryPulseStartedAt >= MOISTURE_ALERT_PULSE_MS) {
            setStatusColor(0, 0, 0);
            dryPulseActive = false;
        }
        if ((long)(now - nextDryAlertAt) >= 0) {
            startDryAlert(now);
        }
        return true;
    }

    bool controlsOutput() const {
        return stateInitialized && warningActive;
    }
};

PlantLocationFinder locationFinder(LIGHT_PIN, SPEAKER_PIN);
SoilMoistureMonitor moistureMonitor(MOISTURE_PIN);
MoistureAlertController moistureAlerts(SPEAKER_PIN);

int currentLightLevel = 0;
int targetLightLevel = 0;
int targetLightMode = -1;
int locationFinderActive = 0;
int locationFinderSuccess = 0;
int rawMoistureReading = 0;
double currentMoistureLevel = 0.0;
int targetMoistureLevel = 0;
int moistureTargetSet = 0;
int plantHappy = 0;
unsigned long lastSensorRead = 0;

// Website cloud function: pass a preset light mode.
int startLocationFinder(String command) {
    command.trim();
    int desiredMode = -1;
    int desiredLight = 0;
    if (command == "dark") {
        desiredMode = LIGHT_MODE_DARK;
        desiredLight = LIGHT_DARK_THRESHOLD;
    } else if (command == "dim") {
        desiredMode = LIGHT_MODE_DIM;
        desiredLight = LIGHT_DIM_THRESHOLD;
    } else if (command == "bright") {
        desiredMode = LIGHT_MODE_BRIGHT;
        desiredLight = LIGHT_BRIGHT_THRESHOLD;
    } else if (command == "superBright") {
        desiredMode = LIGHT_MODE_SUPER_BRIGHT;
        desiredLight = LIGHT_BRIGHT_THRESHOLD;
    } else {
        return -1;
    }

    targetLightMode = desiredMode;
    targetLightLevel = desiredLight;
    locationFinder.activate(targetLightMode, targetLightLevel);
    locationFinderActive = 1;
    return targetLightLevel;
}

// Website cloud function: pass the desired raw A1 ADC threshold.
int setMoistureTarget(String command) {
    command.trim();
    if (command.length() == 0) {
        return -1;
    }

    for (unsigned int i = 0; i < command.length(); i++) {
        if (!isDigit(command.charAt(i))) {
            return -1;
        }
    }
    int desiredRawReading = command.toInt();
    if (desiredRawReading < 0 || desiredRawReading > ADC_MAX) {
        return -1;
    }

    targetMoistureLevel = desiredRawReading;
    moistureMonitor.setTarget(targetMoistureLevel);
    moistureTargetSet = 1;
    plantHappy = moistureMonitor.isHappy(rawMoistureReading) ? 1 : 0;
    return 1;
}

void setup() {
    statusPixel.begin();
    statusPixel.clear();
    statusPixel.show();
    locationFinder.begin();
    moistureMonitor.begin();

    Particle.variable("lightLevel", currentLightLevel);
    Particle.variable("targetLight", targetLightLevel);
    Particle.variable("lightMode", targetLightMode);
    Particle.variable("finderOn", locationFinderActive);
    Particle.variable("finderSignal", locationFinderSuccess);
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
    if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
        lastSensorRead = now;

        currentLightLevel = analogRead(LIGHT_PIN);
        currentMoistureLevel = moistureMonitor.read(rawMoistureReading);
        plantHappy = moistureMonitor.isHappy(rawMoistureReading) ? 1 : 0;

        Log.info("Raw sensor readings: A0 light=%d, A1 moisture=%d",
                 currentLightLevel, rawMoistureReading);
    }

    bool lightSuccessActive = locationFinder.update(
        currentLightLevel, !moistureAlerts.controlsOutput());
    if (!lightSuccessActive) {
        moistureAlerts.update(
            moistureTargetSet == 1, moistureMonitor.shouldWarn(rawMoistureReading));
    }
    locationFinderActive = locationFinder.isActive() ? 1 : 0;
    locationFinderSuccess = locationFinder.isSuccessSignalActive() ? 1 : 0;
}