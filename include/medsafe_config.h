#pragma once

#include <cstdint>

namespace MedSafe {

constexpr uint8_t PIN_LM35 = 34;
constexpr uint8_t PIN_LDR_OUTSIDE = 35;
constexpr uint8_t PIN_LDR_INSIDE = 36;
constexpr uint8_t PIN_SERVO = 18;
constexpr uint8_t PIN_SWITCH_OPEN = 26;
constexpr uint8_t PIN_SWITCH_CLOSED = 27;
constexpr uint8_t PIN_LOCAL_BUTTON = 25;
constexpr uint8_t PIN_ALARM_LED = 19;
constexpr uint8_t PIN_BUZZER = 23;

constexpr uint32_t SAMPLE_PERIOD_MS = 200;
constexpr uint32_t CONTROL_PERIOD_MS = 100;
constexpr uint32_t SUPERVISION_PERIOD_MS = 100;
constexpr uint32_t TELEMETRY_PERIOD_MS = 1000;
constexpr uint32_t MOVEMENT_TIMEOUT_MS = 3000;
constexpr uint32_t LIGHT_CONFIRMATION_MS = 5000;
constexpr uint32_t PRE_CLOSE_WARNING_MS = 2000;
constexpr float LIGHT_CLOSE_THRESHOLD_PCT = 70.0F;
constexpr float LIGHT_RELEASE_THRESHOLD_PCT = 55.0F;
constexpr float TEMPERATURE_ALARM_C = 30.0F;
constexpr size_t TELEMETRY_BUFFER_CAPACITY = 128;

} // namespace MedSafe
