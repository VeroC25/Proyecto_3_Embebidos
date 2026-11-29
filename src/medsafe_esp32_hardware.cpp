#include "medsafe_esp32_hardware.h"

#include <Arduino.h>

#include "medsafe_config.h"

namespace MedSafe {

void Esp32Hardware::begin() {
    analogReadResolution(12);
    pinMode(PIN_SWITCH_OPEN, INPUT_PULLUP);
    pinMode(PIN_SWITCH_CLOSED, INPUT_PULLUP);
    pinMode(PIN_LOCAL_BUTTON, INPUT_PULLUP);
    pinMode(PIN_ALARM_LED, OUTPUT);
    pinMode(PIN_BUZZER, OUTPUT);
    digitalWrite(PIN_ALARM_LED, LOW);
    digitalWrite(PIN_BUZZER, LOW);

    servo_.setPeriodHertz(50);
    servo_.attach(PIN_SERVO, 500, 2400);
}

SensorSample Esp32Hardware::readSensors(uint32_t now) {
    SensorSample sample;
    sample.timestampMs = now;

    uint32_t lm35Raw = analogRead(PIN_LM35);
    uint32_t insideRaw = analogRead(PIN_LDR_INSIDE);
    uint32_t outsideRaw = analogRead(PIN_LDR_OUTSIDE);

    float lm35Voltage = (lm35Raw * 3.3F) / 4095.0F;
    sample.temperatureC = lm35Voltage * 100.0F;
    sample.temperatureValid = lm35Raw > 2 && lm35Raw < 4093;

    sample.lightInsidePct =
        100.0F - ((insideRaw * 100.0F) / 4095.0F);
    sample.lightInsideValid = insideRaw <= 4093;

    sample.lightOutsidePct =
        100.0F - ((outsideRaw * 100.0F) / 4095.0F);
    sample.lightOutsideValid = outsideRaw <= 4093;
    return sample;
}

bool Esp32Hardware::readOpenSwitch() {
    return digitalRead(PIN_SWITCH_OPEN) == LOW;
}

bool Esp32Hardware::readClosedSwitch() {
    return digitalRead(PIN_SWITCH_CLOSED) == LOW;
}

bool Esp32Hardware::readLocalButton() {
    return digitalRead(PIN_LOCAL_BUTTON) == LOW;
}

void Esp32Hardware::setServoOpen(bool open) {
    servo_.write(open ? 180 : 0);
}

void Esp32Hardware::stopServo() {
    servo_.write(90);
}

void Esp32Hardware::setAlarm(bool active) {
    digitalWrite(PIN_ALARM_LED, active ? HIGH : LOW);
}

void Esp32Hardware::setWarning(bool active) {
    digitalWrite(PIN_BUZZER, active ? HIGH : LOW);
}

} // namespace MedSafe
