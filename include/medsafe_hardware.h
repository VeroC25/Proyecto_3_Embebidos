#pragma once

#include "medsafe_types.h"

namespace MedSafe {

class HardwareInterface {
public:
    virtual ~HardwareInterface() = default;
    virtual void begin() = 0;
    virtual SensorSample readSensors(uint32_t now) = 0;
    virtual bool readOpenSwitch() = 0;
    virtual bool readClosedSwitch() = 0;
    virtual bool readLocalButton() = 0;
    virtual void setServoOpen(bool open) = 0;
    virtual void stopServo() = 0;
    virtual void setAlarm(bool active) = 0;
    virtual void setWarning(bool active) = 0;
};

} // namespace MedSafe
