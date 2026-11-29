#pragma once

#include "medsafe_types.h"

namespace MedSafe {

struct StateConfig {
    float lightCloseThresholdPct = 70.0F;
    float lightReleaseThresholdPct = 55.0F;
    float temperatureAlarmC = 30.0F;
    uint32_t lightConfirmationMs = 5000;
    uint32_t preCloseWarningMs = 2000;
    uint32_t movementTimeoutMs = 3000;
};

class LidStateMachine {
public:
    explicit LidStateMachine(const StateConfig& config);

    void begin(bool openSwitchActive, bool closedSwitchActive, uint32_t now);
    void update(const SensorSample& sample, bool openSwitchActive,
                bool closedSwitchActive, uint32_t now);
    bool handleCommand(const ControlCommand& command, uint32_t now);

    LidStatus status(uint32_t now) const;
    LidState state() const { return state_; }
    StateConfig config() const;
    bool setConfig(const StateConfig& config);

private:
    void enterFault(uint32_t now);
    void startMove(LidState state, bool open, uint32_t now);
    void updateMovement(bool openSwitchActive, bool closedSwitchActive, uint32_t now);

    LidState state_ = LidState::FAULT;
    StateConfig config_;
    uint32_t movementStartedMs_ = 0;
    uint32_t exposureStartedMs_ = 0;
    uint32_t warningStartedMs_ = 0;
    bool exposureStarted_ = false;
    bool warningActive_ = false;
    bool openConfirmed_ = false;
    bool closedConfirmed_ = false;
    bool temperatureAlarm_ = false;
    bool lightAlarm_ = false;
    uint32_t lastTimestampMs_ = 0;
};

} // namespace MedSafe
