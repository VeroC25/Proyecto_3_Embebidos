#pragma once

#include <Arduino.h>
#include <atomic>
#include <PubSubClient.h>
#include <WiFi.h>

#include "medsafe_config.h"
#include "medsafe_types.h"

namespace MedSafe {

class ThingsBoardNetwork {
public:
    ThingsBoardNetwork();

    void begin(const char* ssid, const char* password, const char* token,
               const char* mqttHost, QueueHandle_t rpcQueue);
    void loop();
    bool connected() const { return mqttConnected_.load(); }
    void enqueueTelemetry(const TelemetryRecord& record);
    bool publishRpcResponse(const RpcRequest& request, const char* result);
    uint32_t lostTelemetryCount() const { return telemetryBuffer_.lostCount(); }

private:
    bool ensureConnection();
    void flushTelemetry();
    bool publishTelemetry(const TelemetryRecord& record);

    WiFiClient wifiClient_;
    PubSubClient mqttClient_;
    std::atomic<bool> mqttConnected_{false};
    CircularBuffer<TELEMETRY_BUFFER_CAPACITY> telemetryBuffer_;
    uint16_t mqttPort_ = 1883;
    const char* wifiSsid_ = "";
    const char* password_ = "";
    const char* token_ = "";
    uint32_t lastReconnectAttemptMs_ = 0;
    uint32_t lastTelemetryAttemptMs_ = 0;
};

} // namespace MedSafe
