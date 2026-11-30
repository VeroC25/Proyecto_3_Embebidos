#include "medsafe_network.h"

#include <ArduinoJson.h>
#include <esp_system.h>

namespace MedSafe {

namespace {
QueueHandle_t rpcQueueGlobal = nullptr;

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    if (rpcQueueGlobal == nullptr) {
        return;
    }

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, payload, length);
    if (error) {
        return;
    }

    const char* method = doc["method"] | "";
    if (method[0] == '\0') {
        return;
    }

    RpcRequest request;
    if (strlen(method) < sizeof(request.method)) {
        strlcpy(request.method, method, sizeof(request.method));
    }
    constexpr char requestPrefix[] = "v1/devices/me/rpc/request/";
    if (strncmp(topic, requestPrefix, sizeof(requestPrefix) - 1) != 0) {
        return;
    }
    const char* requestId = topic + sizeof(requestPrefix) - 1;
    const char* digits = requestId + (requestId[0] == '-');
    if (*digits == '\0' || digits[strspn(digits, "0123456789")] != '\0') {
        return;
    }
    const int written = snprintf(request.responseTopic, sizeof(request.responseTopic),
                                 "v1/devices/me/rpc/response/%s", requestId);
    if (written < 0 || static_cast<size_t>(written) >= sizeof(request.responseTopic)) {
        return;
    }

    if (strcmp(method, "setLightThreshold") == 0 ||
        strcmp(method, "setTemperatureThreshold") == 0) {
        if (doc["params"].is<float>() || doc["params"].is<double>() ||
            doc["params"].is<int>() || doc["params"].is<long>()) {
            request.value = doc["params"].as<float>();
            request.hasValue = true;
        }
    }

    xQueueSend(rpcQueueGlobal, &request, 0);
}

} // namespace

ThingsBoardNetwork::ThingsBoardNetwork()
    : mqttClient_(wifiClient_) {}

void ThingsBoardNetwork::begin(const char* ssid, const char* password,
                               const char* token, const char* mqttHost,
                               QueueHandle_t rpcQueue) {
    wifiSsid_ = ssid;
    password_ = password;
    token_ = token;
    rpcQueueGlobal = rpcQueue;

    // Reserve space for the telemetry JSON, topic and MQTT header.
    mqttClient_.setBufferSize(512);
    mqttClient_.setServer(mqttHost, mqttPort_);
    mqttClient_.setCallback(mqttCallback);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(wifiSsid_, password_);
}

void ThingsBoardNetwork::enqueueTelemetry(const TelemetryRecord& record) {
    if (mqttClient_.connected()) {
        if (!publishTelemetry(record)) {
            telemetryBuffer_.push(record);
        }
    } else {
        telemetryBuffer_.push(record);
    }
}

bool ThingsBoardNetwork::publishTelemetry(const TelemetryRecord& record) {
    JsonDocument doc;
    doc["temperatureC"] = round(record.sample.temperatureC * 10.0F) / 10.0F;
    doc["lightInsidePct"] =
        round(record.sample.lightInsidePct * 10.0F) / 10.0F;
    doc["lightOutsidePct"] =
        round(record.sample.lightOutsidePct * 10.0F) / 10.0F;
    doc["lidState"] = lidStateName(record.status.state);

    // The original ThingsBoard widgets still read these telemetry keys.
    doc["temperature"] = doc["temperatureC"];
    doc["light_inside"] = doc["lightInsidePct"];
    doc["light_outside"] = doc["lightOutsidePct"];
    doc["lid_state"] = doc["lidState"];
    doc["lidConfirmed"] =
        (record.status.state == LidState::OPEN && record.status.openConfirmed) ||
        (record.status.state == LidState::CLOSED && record.status.closedConfirmed);
    doc["temperatureAlarm"] = record.status.temperatureAlarm;
    doc["lightAlarm"] = record.status.lightAlarm;
    doc["networkConnected"] = mqttClient_.connected();
    doc["relativeTimestampMs"] = record.status.timestampMs;
    doc["sequence"] = record.sequence;
    doc["telemetryLostCount"] = telemetryBuffer_.lostCount();

    char payload[384];
    const size_t length = serializeJson(doc, payload, sizeof(payload));
    return length > 0 && length < sizeof(payload) &&
           mqttClient_.publish("v1/devices/me/telemetry", payload);
}

bool ThingsBoardNetwork::publishRpcResponse(const RpcRequest& request,
                                           const char* result) {
    if (!mqttClient_.connected() || request.responseTopic[0] == '\0') {
        return false;
    }
    JsonDocument doc;
    doc["status"] = result;
    char payload[128];
    serializeJson(doc, payload, sizeof(payload));
    return mqttClient_.publish(request.responseTopic, payload);
}

void ThingsBoardNetwork::flushTelemetry() {
    if (!mqttClient_.connected()) {
        return;
    }
    TelemetryRecord record;
    while (telemetryBuffer_.pop(record)) {
        if (!publishTelemetry(record)) {
            telemetryBuffer_.push(record);
            break;
        }
    }
}

bool ThingsBoardNetwork::ensureConnection() {
    if (WiFi.status() != WL_CONNECTED) {
        return false;
    }
    if (mqttClient_.connected()) {
        return true;
    }

    uint32_t now = millis();
    if (now - lastReconnectAttemptMs_ < 5000) {
        return false;
    }
    lastReconnectAttemptMs_ = now;

    char clientId[32];
    snprintf(clientId, sizeof(clientId), "medsafe-%08lx",
             static_cast<unsigned long>(esp_random()));
    bool connected = mqttClient_.connect(clientId, token_, nullptr, nullptr,
                                         0, false, nullptr);
    if (connected) {
        if (!mqttClient_.subscribe("v1/devices/me/rpc/request/+")) {
            mqttClient_.disconnect();
            return false;
        }
        flushTelemetry();
    }
    return connected;
}

void ThingsBoardNetwork::loop() {
    if (WiFi.status() != WL_CONNECTED) {
        if (mqttClient_.connected()) {
            mqttClient_.disconnect();
        }
        mqttConnected_.store(false);
        return;
    }
    if (ensureConnection() && mqttClient_.loop()) {
        flushTelemetry();
    }
    mqttConnected_.store(mqttClient_.connected());
}

} // namespace MedSafe
