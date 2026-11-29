#include <Arduino.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#include "medsafe_config.h"
#include "medsafe_esp32_hardware.h"
#include "medsafe_network.h"
#include "medsafe_state_machine.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
constexpr char WIFI_SSID[] = "";
constexpr char WIFI_PASSWORD[] = "";
constexpr char THINGSBOARD_TOKEN[] = "";
#endif

#ifndef THINGSBOARD_MQTT_HOST
#define THINGSBOARD_MQTT_HOST "mqtt.thingsboard.cloud"
#endif

using namespace MedSafe;

QueueHandle_t qSensors = nullptr;
QueueHandle_t qTelemetry = nullptr;
QueueHandle_t qRpc = nullptr;
QueueHandle_t qRpcResponses = nullptr;

struct RpcResponse {
    RpcRequest request;
    bool accepted;
};
QueueHandle_t qInputs = nullptr;
QueueHandle_t qLog = nullptr;

Esp32Hardware hardware;
ThingsBoardNetwork network;
StateConfig controlConfig = {
    LIGHT_CLOSE_THRESHOLD_PCT,
    LIGHT_RELEASE_THRESHOLD_PCT,
    TEMPERATURE_ALARM_C,
    LIGHT_CONFIRMATION_MS,
    PRE_CLOSE_WARNING_MS,
    MOVEMENT_TIMEOUT_MS
};
LidStateMachine stateMachine(controlConfig);
SemaphoreHandle_t configMutex = nullptr;
SemaphoreHandle_t statusMutex = nullptr;
LidStatus latestStatus;

SensorSample latestSample;
bool latestOpenSwitch = false;
bool latestClosedSwitch = false;

static void logMessage(const char* message) {
    if (qLog == nullptr) {
        Serial.println(message);
        return;
    }
    LogRecord record;
    record.timestampMs = millis();
    strlcpy(record.message, message, sizeof(record.message));
    xQueueSend(qLog, &record, 0);
}

static void taskSensors(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        uint32_t now = millis();
        SensorSample sample = hardware.readSensors(now);

        SensorSample copy = sample;
        xQueueOverwrite(qSensors, &copy);
        TelemetryRecord record;
        record.sample = sample;
        record.sequence = static_cast<uint32_t>(
            xTaskGetTickCount() / pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
        LidStatus status;
        if (statusMutex != nullptr &&
            xSemaphoreTake(statusMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            status = latestStatus;
            xSemaphoreGive(statusMutex);
        }
        status.networkConnected = network.connected();
        record.status = status;
        xQueueSend(qTelemetry, &record, 0);
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(SAMPLE_PERIOD_MS));
    }
}

static void taskControl(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    for (;;) {
        uint32_t now = millis();

        SensorSample sample;
        if (xQueueReceive(qSensors, &sample, 0) == pdTRUE) {
            latestSample = sample;
        }

        InputEvent input;
        while (xQueueReceive(qInputs, &input, 0) == pdTRUE) {
            if (input.source == InputEvent::Source::SWITCH_OPEN) {
                latestOpenSwitch = input.active;
            } else if (input.source == InputEvent::Source::SWITCH_CLOSED) {
                latestClosedSwitch = input.active;
            } else if (input.source == InputEvent::Source::LOCAL_BUTTON &&
                       input.active) {
                ControlCommand command;
                command.origin = CommandOrigin::LOCAL;
                command.timestampMs = now;
                if (stateMachine.state() == LidState::CLOSED) {
                    command.action = CommandAction::OPEN;
                } else if (stateMachine.state() == LidState::OPEN ||
                           stateMachine.state() == LidState::WARNING) {
                    command.action = CommandAction::CLOSE;
                } else {
                    continue;
                }
                stateMachine.handleCommand(command, now);
            }
        }

        RpcRequest rpc;
        while (xQueueReceive(qRpc, &rpc, 0) == pdTRUE) {
            ControlCommand command;
            command.origin = CommandOrigin::RPC;
            command.timestampMs = now;
            bool accepted = false;

            if (strcmp(rpc.method, "openLid") == 0) {
                command.action = CommandAction::OPEN;
                accepted = stateMachine.handleCommand(command, now);
            } else if (strcmp(rpc.method, "closeLid") == 0) {
                command.action = CommandAction::CLOSE;
                accepted = stateMachine.handleCommand(command, now);
            } else if (strcmp(rpc.method, "setLightThreshold") == 0 &&
                       rpc.hasValue) {
                command.action = CommandAction::SET_LIGHT_THRESHOLD;
                command.value = rpc.value;
                if (configMutex != nullptr &&
                    xSemaphoreTake(configMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                    accepted = stateMachine.handleCommand(command, now);
                    xSemaphoreGive(configMutex);
                }
            } else if (strcmp(rpc.method, "setTemperatureThreshold") == 0 &&
                       rpc.hasValue) {
                command.action = CommandAction::SET_TEMPERATURE_THRESHOLD;
                command.value = rpc.value;
                if (configMutex != nullptr &&
                    xSemaphoreTake(configMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
                    accepted = stateMachine.handleCommand(command, now);
                    xSemaphoreGive(configMutex);
                }
            }
            const RpcResponse response{rpc, accepted};
            if (xQueueSend(qRpcResponses, &response, 0) != pdTRUE) {
                logMessage("RPC response queue full");
            }
        }

        LidState previous = stateMachine.state();
        stateMachine.update(latestSample, latestOpenSwitch,
                            latestClosedSwitch, now);
        LidState current = stateMachine.state();
        if (previous != current) {
            char message[96];
            snprintf(message, sizeof(message), "lid state: %s",
                     lidStateName(current));
            logMessage(message);
        }

        if (current == LidState::OPENING) {
            hardware.setServoOpen(true);
        } else if (current == LidState::CLOSING) {
            hardware.setServoOpen(false);
        } else if (current == LidState::WARNING) {
            hardware.setWarning(true);
        } else {
            hardware.stopServo();
            hardware.setWarning(false);
        }

        LidStatus status = stateMachine.status(now);
        status.networkConnected = network.connected();
        hardware.setAlarm(status.temperatureAlarm || status.lightAlarm ||
                          current == LidState::FAULT);
        if (statusMutex != nullptr &&
            xSemaphoreTake(statusMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
            latestStatus = status;
            xSemaphoreGive(statusMutex);
        }
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(CONTROL_PERIOD_MS));
    }
}

static void taskSupervision(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    bool openStable = hardware.readOpenSwitch();
    bool openCandidate = openStable;
    bool closedStable = hardware.readClosedSwitch();
    bool closedCandidate = closedStable;
    bool buttonStable = hardware.readLocalButton();
    bool buttonCandidate = buttonStable;
    bool buttonLatched = false;
    uint32_t openCandidateSince = millis();
    uint32_t closedCandidateSince = millis();
    uint32_t buttonCandidateSince = millis();

    latestOpenSwitch = openStable;
    latestClosedSwitch = closedStable;
    stateMachine.begin(openStable, closedStable, millis());

    for (;;) {
        uint32_t now = millis();

        bool openRaw = hardware.readOpenSwitch();
        if (openRaw != openCandidate) {
            openCandidate = openRaw;
            openCandidateSince = now;
        } else if (openCandidate != openStable &&
                   now - openCandidateSince >= 30) {
            openStable = openCandidate;
            InputEvent event;
            event.source = InputEvent::Source::SWITCH_OPEN;
            event.active = openStable;
            event.timestampMs = now;
            xQueueSend(qInputs, &event, 0);
        }

        bool closedRaw = hardware.readClosedSwitch();
        if (closedRaw != closedCandidate) {
            closedCandidate = closedRaw;
            closedCandidateSince = now;
        } else if (closedCandidate != closedStable &&
                   now - closedCandidateSince >= 30) {
            closedStable = closedCandidate;
            InputEvent event;
            event.source = InputEvent::Source::SWITCH_CLOSED;
            event.active = closedStable;
            event.timestampMs = now;
            xQueueSend(qInputs, &event, 0);
        }

        bool buttonRaw = hardware.readLocalButton();
        if (buttonRaw != buttonCandidate) {
            buttonCandidate = buttonRaw;
            buttonCandidateSince = now;
        } else if (buttonCandidate != buttonStable &&
                   now - buttonCandidateSince >= 30) {
            buttonStable = buttonCandidate;
        }
        if (buttonStable && !buttonLatched) {
            InputEvent event;
            event.source = InputEvent::Source::LOCAL_BUTTON;
            event.active = true;
            event.timestampMs = now;
            xQueueSend(qInputs, &event, 0);
            buttonLatched = true;
        }
        if (!buttonStable) {
            buttonLatched = false;
        }

        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(SUPERVISION_PERIOD_MS));
    }
}

static void taskNetwork(void*) {
    TickType_t lastWake = xTaskGetTickCount();
    if (WIFI_SSID[0] != '\0') {
        network.begin(WIFI_SSID, WIFI_PASSWORD, THINGSBOARD_TOKEN, THINGSBOARD_MQTT_HOST, qRpc);
    }

    TelemetryRecord record;
    for (;;) {
        network.loop();
        RpcResponse response;
        while (xQueueReceive(qRpcResponses, &response, 0) == pdTRUE) {
            if (!network.publishRpcResponse(response.request,
                                            response.accepted ? "accepted" : "rejected")) {
                logMessage("RPC response publish failed");
            }
        }
        while (xQueueReceive(qTelemetry, &record, 0) == pdTRUE) {
            network.enqueueTelemetry(record);
        }
        vTaskDelayUntil(&lastWake, pdMS_TO_TICKS(50));
    }
}

static void taskLogger(void*) {
    LogRecord record;
    for (;;) {
        if (xQueueReceive(qLog, &record, pdMS_TO_TICKS(1000)) == pdTRUE) {
            Serial.printf("[%lu ms] %s\n",
                          static_cast<unsigned long>(record.timestampMs),
                          record.message);
        }
    }
}

void setup() {
    Serial.begin(115200);
    hardware.begin();

    qSensors = xQueueCreate(2, sizeof(SensorSample));
    qTelemetry = xQueueCreate(16, sizeof(TelemetryRecord));
    qRpc = xQueueCreate(8, sizeof(RpcRequest));
    qRpcResponses = xQueueCreate(8, sizeof(RpcResponse));
    qInputs = xQueueCreate(16, sizeof(InputEvent));
    qLog = xQueueCreate(32, sizeof(LogRecord));
    configMutex = xSemaphoreCreateMutex();
    statusMutex = xSemaphoreCreateMutex();

    latestSample.timestampMs = millis();
    latestOpenSwitch = hardware.readOpenSwitch();
    latestClosedSwitch = hardware.readClosedSwitch();
    stateMachine.begin(latestOpenSwitch, latestClosedSwitch, millis());

    xTaskCreate(taskSensors, "TaskSensors", 3072, nullptr, 5, nullptr);
    xTaskCreate(taskControl, "TaskControl", 4096, nullptr, 4, nullptr);
    xTaskCreate(taskSupervision, "TaskSupervision", 3072, nullptr, 3, nullptr);
    xTaskCreate(taskNetwork, "TaskNetwork", 6144, nullptr, 2, nullptr);
    xTaskCreate(taskLogger, "TaskLogger", 3072, nullptr, 1, nullptr);

    Serial.println("MedSafe FreeRTOS initialized");
}

void loop() {
    vTaskDelete(nullptr);
}
