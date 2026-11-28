#pragma once
#include <Arduino.h>

// =============================================================================
// Native ESP-IDF MQTTS Client for Bambu Lab 3D Printers (Cloud & Local)
// =============================================================================

// Connect via Bambu Cloud MQTT (Host: us.mqtt.bambulab.com:8883, Username: u_<uid>, Pass: token)
void initBambuMqttCloud(const char* host, const char* username, const char* token, const char* serial);

// Connect via Local Printer MQTT (Host: <ip>:8883, Username: bblp, Pass: accessCode)
void initBambuMqttLocal(const char* host, const char* serial, const char* accessCode);

void stopBambuMqtt();
void loopBambuMqtt();

// General updater
void updateBambuCredentials(const char* host, const char* serial, const char* accessCode);

// Realtime connection state
bool isBambuMqttConnected();
const char* getBambuMqttStatusMsg();
void clearTelemetryData(const char* statusReason = nullptr);
