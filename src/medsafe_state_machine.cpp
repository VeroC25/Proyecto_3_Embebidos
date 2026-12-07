#include "medsafe_state_machine.h"

namespace MedSafe {

LidStateMachine::LidStateMachine(const StateConfig& config)
    : config_(config) {}

void LidStateMachine::begin(bool openSwitchActive, bool closedSwitchActive, uint32_t now) {
    lastTimestampMs_ = now;
    openConfirmed_ = openSwitchActive;
    closedConfirmed_ = closedSwitchActive;

    if (openSwitchActive && closedSwitchActive) {
        enterFault(now);
    } else if (closedSwitchActive) {
        state_ = LidState::CLOSED;
    } else if (openSwitchActive) {
        state_ = LidState::OPEN;
    } else {
        enterFault(now);
    }
}

void LidStateMachine::enterFault(uint32_t now) {
    state_ = LidState::FAULT;
    movementStartedMs_ = 0;
    lastTimestampMs_ = now;
    exposureStarted_ = false;
    warningActive_ = false;
}

void LidStateMachine::startMove(LidState state, bool open, uint32_t now) {
    state_ = state;
    movementStartedMs_ = now;
    exposureStarted_ = false;
    warningActive_ = false;
    (void)open;
}

void LidStateMachine::updateMovement(bool openSwitchActive,
                                     bool closedSwitchActive,
                                     uint32_t now) {
    openConfirmed_ = openSwitchActive;
    closedConfirmed_ = closedSwitchActive;

    if (openSwitchActive && closedSwitchActive) {
        enterFault(now);
        return;
    }

    if (state_ == LidState::OPENING && openSwitchActive) {
        state_ = LidState::OPEN;
        movementStartedMs_ = 0;
        return;
    }
    if (state_ == LidState::CLOSING && closedSwitchActive) {
        state_ = LidState::CLOSED;
        movementStartedMs_ = 0;
        return;
    }
    if (movementStartedMs_ != 0 &&
        now - movementStartedMs_ >= config_.movementTimeoutMs) {
        enterFault(now);
    }
}

bool LidStateMachine::setConfig(const StateConfig& config) {
    if (config.lightReleaseThresholdPct < 0.0F ||
        config.lightCloseThresholdPct > 100.0F ||
        config.lightReleaseThresholdPct >= config.lightCloseThresholdPct ||
        config.temperatureAlarmC < -40.0F ||
        config.temperatureAlarmC > 125.0F ||
        config.lightConfirmationMs == 0 ||
        config.preCloseWarningMs == 0 ||
        config.movementTimeoutMs == 0) {
        return false;
    }
    config_ = config;
    return true;
}

StateConfig LidStateMachine::config() const {
    return config_;
}

bool LidStateMachine::handleCommand(const ControlCommand& command, uint32_t now) {
    if (command.action == CommandAction::SET_LIGHT_THRESHOLD ||
        command.action == CommandAction::SET_TEMPERATURE_THRESHOLD) {
        StateConfig next = config_;
        if (command.action == CommandAction::SET_LIGHT_THRESHOLD) {
            next.lightCloseThresholdPct = command.value;
        } else {
            next.temperatureAlarmC = command.value;
        }
        return setConfig(next);
    }

    if (command.action == CommandAction::OPEN) {
        if (state_ == LidState::CLOSED) {
            startMove(LidState::OPENING, true, now);
            return true;
        }
        return false;
    }

    if (command.action == CommandAction::CLOSE) {
        if (state_ == LidState::OPEN) {
            startMove(LidState::CLOSING, false, now);
            return true;
        }
        return false;
    }
    return false;
}

void LidStateMachine::update(const SensorSample& sample,
                             bool openSwitchActive,
                             bool closedSwitchActive,
                             uint32_t now) {
    lastTimestampMs_ = now;
    openConfirmed_ = openSwitchActive;
    closedConfirmed_ = closedSwitchActive;

    if (openSwitchActive && closedSwitchActive) {
        enterFault(now);
        return;
    }

    temperatureAlarm_ = sample.temperatureValid &&
                        sample.temperatureC >= config_.temperatureAlarmC;
    lightAlarm_ = sample.lightInsideValid &&
                  sample.lightInsidePct >= config_.lightCloseThresholdPct;

    if (!sample.lightInsideValid && state_ == LidState::OPEN) {
        enterFault(now);
        return;
    }

    if (state_ == LidState::OPENING || state_ == LidState::CLOSING) {
        updateMovement(openSwitchActive, closedSwitchActive, now);
        return;
    }

    if (state_ == LidState::FAULT) {
        return;
    }

    if (state_ == LidState::OPEN) {
        if (sample.lightInsideValid &&
            sample.lightInsidePct >= config_.lightCloseThresholdPct) {
            if (!exposureStarted_) {
                exposureStarted_ = true;
                exposureStartedMs_ = now;
            } else if (now - exposureStartedMs_ >= config_.lightConfirmationMs) {
                state_ = LidState::WARNING;
                warningActive_ = true;
                warningStartedMs_ = now;
                exposureStarted_ = false;
            }
        } else {
            exposureStarted_ = false;
        }
    } else if (state_ == LidState::WARNING) {
        if (sample.lightInsideValid &&
            sample.lightInsidePct < config_.lightReleaseThresholdPct) {
            state_ = LidState::OPEN;
            warningActive_ = false;
        } else if (now - warningStartedMs_ >= config_.preCloseWarningMs) {
            startMove(LidState::CLOSING, false, now);
        }
    }
}

LidStatus LidStateMachine::status(uint32_t now) const {
    LidStatus status;
    status.state = state_;
    status.openConfirmed = openConfirmed_;
    status.closedConfirmed = closedConfirmed_;
    status.temperatureAlarm = temperatureAlarm_;
    status.lightAlarm = lightAlarm_;
    status.timestampMs = now;
    (void)lastTimestampMs_;
    return status;
}

} // namespace MedSafe
