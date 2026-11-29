#pragma once

#include <ESP32Servo.h>

#include "medsafe_hardware.h"

namespace MedSafe {

class Esp32Hardware : public HardwareInterface {
public:
    void begin() override;
    SensorSample readSensors(uint32_t now) override;
    bool readOpenSwitch() override;
    bool readClosedSwitch() override;
    bool readLocalButton() override;
    void setServoOpen(bool open) override;
    void stopServo() override;
    void setAlarm(bool active) override;
    void setWarning(bool active) override;

private:
    Servo servo_;
};

} // namespace MedSafe
