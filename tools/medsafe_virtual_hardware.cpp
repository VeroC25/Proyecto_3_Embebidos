#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <string>

#include "medsafe_hardware.h"
#include "medsafe_config.h"
#include "medsafe_state_machine.h"

using namespace MedSafe;

namespace {
constexpr uint32_t TravelMs = 800;

class VirtualHardware final : public HardwareInterface {
public:
    VirtualHardware(SensorSample sample, const std::string& scenario)
        : sample_(sample), stalled_(scenario == "stalled"),
          conflictingSwitches_(scenario == "switch-conflict") {}

    void begin() override { position_ = 0; }
    void advance(uint32_t now) {
        const auto elapsed = now - now_;
        now_ = now;
        if (direction_ > 0) {
            position_ += std::min(elapsed, TravelMs - position_);
        } else if (direction_ < 0) {
            position_ -= std::min(elapsed, position_);
        }
    }
    void setSensors(float temperature, float inside, float outside) {
        sample_.temperatureC = temperature;
        sample_.lightInsidePct = inside;
        sample_.lightOutsidePct = outside;
    }

    SensorSample readSensors(uint32_t now) override {
        sample_.timestampMs = now;
        return sample_;
    }
    bool readOpenSwitch() override { return conflictingSwitches_ || position_ == TravelMs; }
    bool readClosedSwitch() override { return conflictingSwitches_ || position_ == 0; }
    bool readLocalButton() override { return false; }
    void setServoOpen(bool open) override { direction_ = stalled_ ? 0 : (open ? 1 : -1); }
    void stopServo() override { direction_ = 0; }
    void setAlarm(bool active) override { alarm = active; }
    void setWarning(bool active) override { warning = active; }

    double positionPercent() const { return 100.0 * position_ / TravelMs; }

    bool alarm = false;
    bool warning = false;

private:
    SensorSample sample_;
    bool stalled_;
    bool conflictingSwitches_;
    uint32_t position_ = 0;
    uint32_t now_ = 1;
    int direction_ = 0;
};

void applyOutputs(HardwareInterface& hardware, const LidStatus& status) {
    if (status.state == LidState::OPENING || status.state == LidState::CLOSING) {
        hardware.setServoOpen(status.state == LidState::OPENING);
    } else {
        hardware.stopServo();
    }
    hardware.setWarning(status.state == LidState::WARNING);
    hardware.setAlarm(status.temperatureAlarm || status.lightAlarm ||
                      status.state == LidState::FAULT);
}

void writeSnapshot(const SensorSample& sample, const LidStatus& status,
                   const VirtualHardware& hardware, bool accepted) {
    std::cout << std::boolalpha << "{\"accepted\":" << accepted
              << ",\"simulated\":true,\"lidState\":\"" << lidStateName(status.state)
              << "\",\"lidConfirmed\":"
              << ((status.state == LidState::OPEN && status.openConfirmed) ||
                  (status.state == LidState::CLOSED && status.closedConfirmed))
              << ",\"lidPositionPct\":" << hardware.positionPercent()
              << ",\"openSwitch\":" << status.openConfirmed
              << ",\"closedSwitch\":" << status.closedConfirmed
              << ",\"temperatureC\":" << sample.temperatureC
              << ",\"lightInsidePct\":" << sample.lightInsidePct
              << ",\"lightOutsidePct\":" << sample.lightOutsidePct
              << ",\"temperatureAlarm\":" << status.temperatureAlarm
              << ",\"lightAlarm\":" << status.lightAlarm
              << ",\"alarmActive\":" << hardware.alarm
              << ",\"warningActive\":" << hardware.warning << "}" << std::endl;
}
} // namespace

int main(int argc, char* argv[]) {
    if (argc != 5) {
        return 2;
    }
    SensorSample sample;
    sample.temperatureC = std::stof(argv[2]);
    sample.lightInsidePct = std::stof(argv[3]);
    sample.lightOutsidePct = std::stof(argv[4]);
    sample.temperatureValid = sample.lightInsideValid = sample.lightOutsideValid = true;
    VirtualHardware hardware(sample, argv[1]);
    hardware.begin();

    LidStateMachine machine({LIGHT_CLOSE_THRESHOLD_PCT, LIGHT_RELEASE_THRESHOLD_PCT,
                             TEMPERATURE_ALARM_C, LIGHT_CONFIRMATION_MS,
                             PRE_CLOSE_WARNING_MS, MOVEMENT_TIMEOUT_MS});
    machine.begin(hardware.readOpenSwitch(), hardware.readClosedSwitch(), 1);

    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream input(line);
        uint32_t now;
        std::string action;
        if (!(input >> now >> action)) {
            return 2;
        }

        if (action == "sensors") {
            float temperature, inside, outside;
            if (!(input >> temperature >> inside >> outside) ||
                !std::isfinite(temperature) || temperature < -40 || temperature > 125 ||
                !std::isfinite(inside) || inside < 0 || inside > 100 ||
                !std::isfinite(outside) || outside < 0 || outside > 100) {
                return 2;
            }
            hardware.setSensors(temperature, inside, outside);
        }
        hardware.advance(now);
        sample = hardware.readSensors(now);
        machine.update(sample, hardware.readOpenSwitch(), hardware.readClosedSwitch(), now);
        ControlCommand command;
        command.origin = CommandOrigin::RPC;
        command.timestampMs = now;
        bool accepted = false;
        if (action == "open" || action == "close") {
            command.action = action == "open" ? CommandAction::OPEN : CommandAction::CLOSE;
            accepted = machine.handleCommand(command, now);
        } else if (action == "light" || action == "temperature") {
            command.action = action == "light" ? CommandAction::SET_LIGHT_THRESHOLD
                                               : CommandAction::SET_TEMPERATURE_THRESHOLD;
            if (input >> command.value && std::isfinite(command.value)) {
                accepted = machine.handleCommand(command, now);
                if (accepted) {
                    machine.update(sample, hardware.readOpenSwitch(), hardware.readClosedSwitch(), now);
                }
            }
        } else if (action != "tick" && action != "sensors") {
            return 2;
        }
        const auto status = machine.status(now);
        applyOutputs(hardware, status);
        writeSnapshot(sample, status, hardware, accepted);
    }
}
