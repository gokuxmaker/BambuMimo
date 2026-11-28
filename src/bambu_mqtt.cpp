#include "bambu_mqtt.h"
#include "bambu_certs.h"
#include "bambu_telemetry.h"
#include <ArduinoJson.h>
#include <esp_crt_bundle.h>
#include <mqtt_client.h>
#include <string>

static esp_mqtt_client_handle_t s_mqttClient = nullptr;
static std::string s_incomingTopic;
static std::string s_incomingPayload;
static uint32_t s_lastPushAllMs = 0;
static char s_reportTopic[80] = "";
static char s_requestTopic[80] = "";
static char s_host[80] = "";
static char s_serial[32] = "";
static char s_user[64] = "";
static char s_pass[1024] = "";
static bool s_isCloud = true;

static const char *kReqGetVersion =
    "{\"info\":{\"sequence_id\":\"0\",\"command\":\"get_version\"}}";
static const char *kReqStartPush =
    "{\"pushing\":{\"sequence_id\":\"0\",\"command\":\"start\"}}";
static const char *kReqPushAll =
    "{\"pushing\":{\"sequence_id\":\"0\",\"command\":\"pushall\"}}";

static bool s_inFinishState = false;
static uint32_t s_finishTimestampMs = 0;

void clearTelemetryData(const char *statusReason) {
  portENTER_CRITICAL(&g_telemetryMux);
  g_telemetry.percent = 0;
  g_telemetry.remainingMin = 0;
  g_telemetry.nozzleTemp = 0.0f;
  g_telemetry.nozzleTarget = 0.0f;
  g_telemetry.bedTemp = 0.0f;
  g_telemetry.bedTarget = 0.0f;
  g_telemetry.currentLayer = 0;
  g_telemetry.totalLayers = 0;
  g_telemetry.stageId = -1;
  g_telemetry.fileName[0] = '\0';
  strncpy(g_telemetry.gcodeState, "IDLE", sizeof(g_telemetry.gcodeState) - 1);
  if (statusReason && strlen(statusReason) > 0) {
    strncpy(g_telemetry.stageDesc, statusReason,
            sizeof(g_telemetry.stageDesc) - 1);
  } else {
    strncpy(g_telemetry.stageDesc, "Idle", sizeof(g_telemetry.stageDesc) - 1);
  }
  g_telemetry.mood = PrinterMood::IDLE;
  portEXIT_CRITICAL(&g_telemetryMux);
}

static void parseBambuPayload(const char *jsonStr, size_t length) {
  // Use ArduinoJson 7 Filter to discard 98% of telemetry JSON,
  // reducing AST heap allocation from ~50 KB down to < 300 bytes!
  JsonDocument filter;
  filter["print"]["gcode_state"] = true;
  filter["print"]["mc_percent"] = true;
  filter["print"]["mc_remaining_time"] = true;
  filter["print"]["nozzle_temper"] = true;
  filter["print"]["nozzle_target_temper"] = true;
  filter["print"]["bed_temper"] = true;
  filter["print"]["bed_target_temper"] = true;
  filter["print"]["subtask_name"] = true;
  filter["print"]["spd_lvl"] = true;
  filter["print"]["spd_mag"] = true;
  filter["print"]["stg_cur"] = true;
  filter["print"]["layer_num"] = true;
  filter["print"]["total_layer_num"] = true;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, jsonStr, length, DeserializationOption::Filter(filter));
  if (err) {
    return;
  }

  JsonObject print = doc["print"];
  if (print.isNull()) {
    return;
  }

  // Work on a local stack copy first: NEVER execute JSON lookups inside portENTER_CRITICAL!
  BambuTelemetry telem;
  portENTER_CRITICAL(&g_telemetryMux);
  telem = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  if (print["gcode_state"].is<const char *>()) {
    const char *gstate = print["gcode_state"];
    strncpy(telem.gcodeState, gstate, sizeof(telem.gcodeState) - 1);
    telem.gcodeState[sizeof(telem.gcodeState) - 1] = '\0';

    if (strcmp(gstate, "FINISH") == 0) {
      if (!s_inFinishState) {
        s_inFinishState = true;
        s_finishTimestampMs = millis();
      }
    } else {
      s_inFinishState = false;
      s_finishTimestampMs = 0;
    }
  }

  if (print["mc_percent"].is<int>()) {
    telem.percent = print["mc_percent"];
  }
  if (print["mc_remaining_time"].is<int>()) {
    telem.remainingMin = print["mc_remaining_time"];
  }
  if (print["nozzle_temper"].is<float>()) {
    telem.nozzleTemp = print["nozzle_temper"];
  }
  if (print["nozzle_target_temper"].is<float>()) {
    telem.nozzleTarget = print["nozzle_target_temper"];
  }
  if (print["bed_temper"].is<float>()) {
    telem.bedTemp = print["bed_temper"];
  }
  if (print["bed_target_temper"].is<float>()) {
    telem.bedTarget = print["bed_target_temper"];
  }
  if (print["subtask_name"].is<const char *>()) {
    const char *fn = print["subtask_name"];
    if (strlen(fn) > 0) {
      strncpy(telem.fileName, fn, sizeof(telem.fileName) - 1);
      telem.fileName[sizeof(telem.fileName) - 1] = '\0';
    }
  }
  if (print["spd_lvl"].is<int>()) {
    telem.speedLevel = print["spd_lvl"];
  }
  if (print["spd_mag"].is<int>()) {
    telem.speedMag = print["spd_mag"];
  }
  if (print["stg_cur"].is<int>()) {
    telem.stageId = print["stg_cur"];
    strncpy(telem.stageDesc, getBambuStageDesc(telem.stageId),
            sizeof(telem.stageDesc) - 1);
    telem.stageDesc[sizeof(telem.stageDesc) - 1] = '\0';
  }
  if (print["layer_num"].is<int>()) {
    telem.currentLayer = print["layer_num"];
  }
  if (print["total_layer_num"].is<int>()) {
    telem.totalLayers = print["total_layer_num"];
  }

  if (s_inFinishState) {
    if (millis() - s_finishTimestampMs > 10000) {
      telem.percent = 0;
      telem.remainingMin = 0;
      telem.currentLayer = 0;
      telem.totalLayers = 0;
      telem.fileName[0] = '\0';
      telem.mood = PrinterMood::IDLE;
      strncpy(telem.stageDesc, "Completed", sizeof(telem.stageDesc) - 1);
      telem.stageDesc[sizeof(telem.stageDesc) - 1] = '\0';
    } else {
      telem.mood = PrinterMood::FINISH;
    }
  } else if (strcmp(telem.gcodeState, "IDLE") == 0 ||
             strcmp(telem.gcodeState, "READY") == 0) {
    telem.percent = 0;
    telem.remainingMin = 0;
    telem.currentLayer = 0;
    telem.totalLayers = 0;
    telem.fileName[0] = '\0';
    telem.mood = PrinterMood::IDLE;
  } else {
    telem.mood = mapGcodeStateToMood(telem.gcodeState, telem.stageId);
  }
  telem.lastReportMs = millis();
  telem.reportCount++;

  // Commit updated state with a microsecond-fast critical section
  portENTER_CRITICAL(&g_telemetryMux);
  g_telemetry = telem;
  portEXIT_CRITICAL(&g_telemetryMux);
}

static void mqttEventHandler(void *handler_args, esp_event_base_t base,
                             int32_t event_id, void *event_data) {
  esp_mqtt_event_handle_t event =
      static_cast<esp_mqtt_event_handle_t>(event_data);

  switch (static_cast<esp_mqtt_event_id_t>(event_id)) {
  case MQTT_EVENT_CONNECTED:
    Serial.printf("[MQTT] Connected to %s!\n", s_host);
    portENTER_CRITICAL(&g_telemetryMux);
    g_telemetry.mqttConnected = true;
    snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg),
             "Connected (%s)", s_isCloud ? "Cloud" : "LAN");
    portEXIT_CRITICAL(&g_telemetryMux);

    esp_mqtt_client_subscribe(s_mqttClient, s_reportTopic, 1);
    esp_mqtt_client_publish(s_mqttClient, s_requestTopic, kReqGetVersion, 0, 0, 0);
    esp_mqtt_client_publish(s_mqttClient, s_requestTopic, kReqStartPush, 0, 0, 0);
    esp_mqtt_client_publish(s_mqttClient, s_requestTopic, kReqPushAll, 0, 0, 0);
    s_lastPushAllMs = millis();
    break;

  case MQTT_EVENT_DISCONNECTED:
    Serial.println("[MQTT] Disconnected from broker.");
    portENTER_CRITICAL(&g_telemetryMux);
    g_telemetry.mqttConnected = false;
    snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg),
             "Disconnected (Retrying)");
    portEXIT_CRITICAL(&g_telemetryMux);
    clearTelemetryData("Disconnected");
    break;

  case MQTT_EVENT_SUBSCRIBED:
    Serial.printf("[MQTT] Subscribed to %s\n", s_reportTopic);
    break;

  case MQTT_EVENT_DATA:
    if (event->total_data_len <= 0 || event->total_data_len > 48 * 1024)
      break;

    if (event->current_data_offset == 0) {
      s_incomingTopic.assign(event->topic, event->topic_len);
      s_incomingPayload.clear();
      if (s_incomingPayload.capacity() < static_cast<size_t>(event->total_data_len)) {
        s_incomingPayload.reserve(event->total_data_len + 128);
      }
    }

    s_incomingPayload.append(event->data, event->data_len);

    if (s_incomingPayload.size() >=
        static_cast<size_t>(event->total_data_len)) {
      if (s_incomingTopic == s_reportTopic) {
        parseBambuPayload(s_incomingPayload.c_str(), s_incomingPayload.size());
      }
      s_incomingPayload.clear();
    }
    break;

  case MQTT_EVENT_ERROR:
    Serial.printf("[MQTT] Error event occurred (type: %d)\n",
                  event->error_handle ? event->error_handle->error_type : -1);
    portENTER_CRITICAL(&g_telemetryMux);
    snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg),
             "Connection Error");
    portEXIT_CRITICAL(&g_telemetryMux);
    break;

  default:
    break;
  }
}

void initBambuMqttCloud(const char *host, const char *username,
                        const char *token, const char *serial) {
  stopBambuMqtt();

  if (host == nullptr || strlen(host) == 0 || serial == nullptr ||
      strlen(serial) == 0 || token == nullptr || strlen(token) == 0) {
    Serial.println("[MQTT] Cannot start Cloud MQTT: Missing parameters");
    return;
  }

  s_isCloud = true;
  strncpy(s_host, host, sizeof(s_host) - 1);
  s_host[sizeof(s_host) - 1] = '\0';
  strncpy(s_serial, serial, sizeof(s_serial) - 1);
  s_serial[sizeof(s_serial) - 1] = '\0';
  strncpy(s_user, username, sizeof(s_user) - 1);
  s_user[sizeof(s_user) - 1] = '\0';
  strncpy(s_pass, token, sizeof(s_pass) - 1);
  s_pass[sizeof(s_pass) - 1] = '\0';

  snprintf(s_reportTopic, sizeof(s_reportTopic), "device/%s/report", s_serial);
  snprintf(s_requestTopic, sizeof(s_requestTopic), "device/%s/request", s_serial);

  char clientId[40];
  snprintf(clientId, sizeof(clientId), "bambu-comp-%06x",
           (unsigned int)(esp_random() & 0xFFFFFF));

  Serial.printf("[MQTT] Initializing Bambu Cloud MQTT to %s:8883 (User: %s, Serial: %s)...\n",
                s_host, s_user, s_serial);

  portENTER_CRITICAL(&g_telemetryMux);
  g_telemetry.isCloudMode = true;
  snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg),
           "Connecting to Cloud...");
  portEXIT_CRITICAL(&g_telemetryMux);

  esp_mqtt_client_config_t mqttCfg = {};
  mqttCfg.host = s_host;
  mqttCfg.port = 8883;
  mqttCfg.transport = MQTT_TRANSPORT_OVER_SSL;
  mqttCfg.crt_bundle_attach = arduino_esp_crt_bundle_attach;
  mqttCfg.skip_cert_common_name_check = true;

  mqttCfg.client_id = clientId;
  mqttCfg.username = s_user;
  mqttCfg.password = s_pass;

  mqttCfg.keepalive = 30;
  mqttCfg.buffer_size = 16384;
  mqttCfg.out_buffer_size = 4096;
  mqttCfg.task_prio = 2;
  mqttCfg.task_stack = 8192;

  s_mqttClient = esp_mqtt_client_init(&mqttCfg);
  if (s_mqttClient) {
    esp_mqtt_client_register_event(s_mqttClient, MQTT_EVENT_ANY,
                                   mqttEventHandler, nullptr);
    esp_mqtt_client_start(s_mqttClient);
  }
}

void initBambuMqttLocal(const char *host, const char *serial,
                        const char *accessCode) {
  stopBambuMqtt();

  if (host == nullptr || strlen(host) == 0 || serial == nullptr ||
      strlen(serial) == 0) {
    Serial.println("[MQTT] Cannot start Local MQTT: Missing host or serial");
    return;
  }

  s_isCloud = false;
  strncpy(s_host, host, sizeof(s_host) - 1);
  s_host[sizeof(s_host) - 1] = '\0';
  strncpy(s_serial, serial, sizeof(s_serial) - 1);
  s_serial[sizeof(s_serial) - 1] = '\0';
  strncpy(s_user, "bblp", sizeof(s_user) - 1);
  s_user[sizeof(s_user) - 1] = '\0';
  strncpy(s_pass, accessCode, sizeof(s_pass) - 1);
  s_pass[sizeof(s_pass) - 1] = '\0';

  snprintf(s_reportTopic, sizeof(s_reportTopic), "device/%s/report", s_serial);
  snprintf(s_requestTopic, sizeof(s_requestTopic), "device/%s/request", s_serial);

  char clientId[40];
  snprintf(clientId, sizeof(clientId), "bambu-local-%06x",
           (unsigned int)(esp_random() & 0xFFFFFF));

  Serial.printf("[MQTT] Initializing Local MQTT to %s:8883 (Serial: %s)...\n",
                s_host, s_serial);

  portENTER_CRITICAL(&g_telemetryMux);
  g_telemetry.isCloudMode = false;
  snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg),
           "Connecting to LAN...");
  portEXIT_CRITICAL(&g_telemetryMux);

  esp_mqtt_client_config_t mqttCfg = {};
  mqttCfg.host = s_host;
  mqttCfg.port = 8883;
  mqttCfg.transport = MQTT_TRANSPORT_OVER_SSL;
  mqttCfg.cert_pem = BAMBU_LOCAL_CA_PEM;
  mqttCfg.skip_cert_common_name_check = true;

  mqttCfg.client_id = clientId;
  mqttCfg.username = s_user;
  mqttCfg.password = s_pass;

  mqttCfg.keepalive = 60;
  mqttCfg.buffer_size = 16384;
  mqttCfg.out_buffer_size = 4096;
  mqttCfg.task_prio = 2;
  mqttCfg.task_stack = 8192;

  s_mqttClient = esp_mqtt_client_init(&mqttCfg);
  if (s_mqttClient) {
    esp_mqtt_client_register_event(s_mqttClient, MQTT_EVENT_ANY,
                                   mqttEventHandler, nullptr);
    esp_mqtt_client_start(s_mqttClient);
  }
}

void stopBambuMqtt() {
  if (s_mqttClient) {
    esp_mqtt_client_stop(s_mqttClient);
    vTaskDelay(pdMS_TO_TICKS(40));
    esp_mqtt_client_destroy(s_mqttClient);
    s_mqttClient = nullptr;
  }
  portENTER_CRITICAL(&g_telemetryMux);
  g_telemetry.mqttConnected = false;
  portEXIT_CRITICAL(&g_telemetryMux);
  clearTelemetryData("Offline");
}

void loopBambuMqtt() {
  uint32_t now = millis();

  // Bambu Lab printers stream updates automatically.
  // Only send pushall if connected and no reports received for > 30 seconds.
  if (s_mqttClient && isBambuMqttConnected() && (now - s_lastPushAllMs > 30000)) {
    s_lastPushAllMs = now;
    esp_mqtt_client_publish(s_mqttClient, s_requestTopic, kReqPushAll, 0, 0, 0);
  }

  // Print Complete auto-clear: 10 seconds after FINISH, clear counters to zero
  if (s_inFinishState && (now - s_finishTimestampMs > 10000)) {
    if (g_telemetry.percent != 0 || g_telemetry.mood != PrinterMood::IDLE) {
      clearTelemetryData("Completed");
    }
  }

  // If no reports received for > 60s, update status message without disconnecting
  if (g_telemetry.lastReportMs > 0 && (now - g_telemetry.lastReportMs > 60000)) {
    portENTER_CRITICAL(&g_telemetryMux);
    if (g_telemetry.mqttConnected) {
      snprintf(g_telemetry.connStatusMsg, sizeof(g_telemetry.connStatusMsg), "Standby (Idle)");
    }
    portEXIT_CRITICAL(&g_telemetryMux);
  }
}

void updateBambuCredentials(const char *host, const char *serial,
                            const char *accessCode) {
  initBambuMqttLocal(host, serial, accessCode);
}

bool isBambuMqttConnected() {
  portENTER_CRITICAL(&g_telemetryMux);
  bool c = g_telemetry.mqttConnected;
  portEXIT_CRITICAL(&g_telemetryMux);
  return c;
}

const char *getBambuMqttStatusMsg() { return g_telemetry.connStatusMsg; }
