#pragma once

#include <cstddef>
#include <cstdint>

namespace MedSafe {

enum class LidState : uint8_t {
    CLOSED,
    OPENING,
    OPEN,
    WARNING,
    CLOSING,
    FAULT
};

enum class CommandAction : uint8_t {
    OPEN,
    CLOSE,
    SET_LIGHT_THRESHOLD,
    SET_TEMPERATURE_THRESHOLD
};

enum class CommandOrigin : uint8_t {
    LOCAL,
    RPC
};

struct SensorSample {
    uint32_t timestampMs = 0;
    float temperatureC = 0.0F;
    float lightInsidePct = 0.0F;
    float lightOutsidePct = 0.0F;
    bool temperatureValid = false;
    bool lightInsideValid = false;
    bool lightOutsideValid = false;
};

struct LidStatus {
    LidState state = LidState::FAULT;
    bool openConfirmed = false;
    bool closedConfirmed = false;
    bool temperatureAlarm = false;
    bool lightAlarm = false;
    bool networkConnected = false;
    uint32_t timestampMs = 0;
};

struct ControlCommand {
    CommandOrigin origin = CommandOrigin::LOCAL;
    CommandAction action = CommandAction::OPEN;
    float value = 0.0F;
    uint32_t timestampMs = 0;
};

struct RpcRequest {
    char method[24] = {};
    char responseTopic[48] = {};
    float value = 0.0F;
    bool hasValue = false;
};

struct InputEvent {
    enum class Source : uint8_t {
        LOCAL_BUTTON,
        SWITCH_OPEN,
        SWITCH_CLOSED
    };
    Source source = Source::LOCAL_BUTTON;
    bool active = false;
    uint32_t timestampMs = 0;
};

struct TelemetryRecord {
    SensorSample sample;
    LidStatus status;
    uint32_t sequence = 0;
};

struct LogRecord {
    char message[160] = {};
    uint32_t timestampMs = 0;
};

template <size_t Capacity>
class CircularBuffer {
public:
    bool push(const TelemetryRecord& record) {
        if (count_ == Capacity) {
            head_ = (head_ + 1) % Capacity;
            --count_;
            ++lostCount_;
        }
        records_[tail_] = record;
        tail_ = (tail_ + 1) % Capacity;
        ++count_;
        return true;
    }

    bool pop(TelemetryRecord& record) {
        if (count_ == 0) {
            return false;
        }
        record = records_[head_];
        head_ = (head_ + 1) % Capacity;
        --count_;
        return true;
    }

    size_t count() const { return count_; }
    uint32_t lostCount() const { return lostCount_; }

private:
    TelemetryRecord records_[Capacity];
    size_t head_ = 0;
    size_t tail_ = 0;
    size_t count_ = 0;
    uint32_t lostCount_ = 0;
};

const char* lidStateName(LidState state);

} // namespace MedSafe
