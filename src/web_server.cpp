#include "web_server.h"
#include "bahnschrift_woff_bin.h"
#include "bambu_cloud.h"
#include "bambu_mqtt.h"
#include "bambu_telemetry.h"
#include "character_renderer.h"
#include "config.h"
#include "dashboard_html_gz.h"
#include "display_driver.h"
#include "gif_player.h"
#include "sd_storage.h"
#include "web_assets.h"

#include <ArduinoJson.h>
#include <DNSServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <vector>

static WebServer s_server(80);
static DNSServer s_dnsServer;
static Preferences s_prefs;
static bool s_otaRebootPending = false;
static uint32_t s_rebootTimeMs = 0;

static String getCloudApiBase(const String &region) {
  if (region.equalsIgnoreCase("cn")) {
    return "https://api.bambulab.cn";
  }
  return "https://api.bambulab.com";
}

static String getCloudMqttHost(const String &region) {
  if (region.equalsIgnoreCase("cn")) {
    return "cn.mqtt.bambulab.com";
  }
  return "us.mqtt.bambulab.com";
}

// -----------------------------------------------------------------------------
// Direct High-Reliability Flash Streamer (1024 bytes per packet with lwIP
// yield) Guarantees zero socket buffer lockups or deadlocks on ESP32!
// -----------------------------------------------------------------------------
static void streamProgmemBytes(const uint8_t *data, size_t length,
                               const char *contentType,
                               const char *contentEncoding = nullptr,
                               const char *cacheControl = nullptr) {
  WiFiClient client = s_server.client();
  if (!client || !client.connected())
    return;

  client.print("HTTP/1.1 200 OK\r\n");
  client.printf("Content-Type: %s\r\n", contentType);
  client.printf("Content-Length: %u\r\n", (unsigned int)length);
  if (contentEncoding) {
    client.printf("Content-Encoding: %s\r\n", contentEncoding);
  }
  if (cacheControl) {
    client.printf("Cache-Control: %s\r\n", cacheControl);
  }
  client.print("Connection: close\r\n\r\n");

  constexpr size_t CHUNK = 1024;
  for (size_t offset = 0; offset < length; offset += CHUNK) {
    if (!client.connected())
      break;
    size_t sz = (length - offset > CHUNK) ? CHUNK : (length - offset);
    client.write(data + offset, sz);
    delay(1); // Yield 1ms to allow lwIP to transmit immediately
  }
  client.stop();
}

// -----------------------------------------------------------------------------
// Captive Portal Mode (SoftAP)
// -----------------------------------------------------------------------------
void initSetupPortal() {
  s_dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
  s_dnsServer.start(53, "*", DEFAULT_AP_IP);

  // Serve Captive Portal Page
  s_server.on("/", HTTP_GET, []() {
    s_server.sendHeader("Connection", "close");
    s_server.send_P(200, "text/html", SETUP_HTML);
  });

  // Serve Bahnschrift WOFF font
  s_server.on("/bahnschrift.woff", HTTP_GET, []() {
    streamProgmemBytes(BAHNSCHRIFT_WOFF_BIN, BAHNSCHRIFT_WOFF_BIN_LEN,
                       "font/woff", nullptr, "public, max-age=31536000");
  });

  // Captive Portal Redirects for iOS / Android / Windows
  s_server.on("/hotspot-detect.html", HTTP_GET, []() {
    s_server.sendHeader("Connection", "close");
    s_server.send_P(200, "text/html", SETUP_HTML);
  });
  s_server.on("/generate_204", HTTP_GET, []() {
    s_server.sendHeader("Connection", "close");
    s_server.send_P(200, "text/html", SETUP_HTML);
  });
  s_server.on("/canonical.html", HTTP_GET, []() {
    s_server.sendHeader("Connection", "close");
    s_server.send_P(200, "text/html", SETUP_HTML);
  });
  s_server.on("/ncsi.txt", HTTP_GET, []() {
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "Microsoft NCSI");
  });

  // Wi-Fi Scan API
  s_server.on("/api/scan", HTTP_GET, []() {
    int n = WiFi.scanNetworks();
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (int i = 0; i < n && i < 15; ++i) {
      if (WiFi.SSID(i).length() == 0)
        continue;
      JsonObject obj = arr.add<JsonObject>();
      obj["ssid"] = WiFi.SSID(i);
      obj["rssi"] = WiFi.RSSI(i);
    }
    String out;
    serializeJson(doc, out);
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", out);
  });

  // Save Settings API
  s_server.on("/api/save_setup", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument doc;
    deserializeJson(doc, s_server.arg("plain"));

    const char *ssid = doc["ssid"] | "";
    const char *pass = doc["pass"] | "";
    const char *token = doc["token"] | "";

    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putString("wifi_ssid", ssid);
    s_prefs.putString("wifi_pass", pass);
    if (strlen(token) > 0) {
      s_prefs.putString("cloud_token", token);
      if (s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID) !=
          (uint8_t)BambuConnMode::HYBRID) {
        s_prefs.putUChar("conn_mode", (uint8_t)BambuConnMode::CLOUD);
      }
    }
    s_prefs.end();

    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
    s_otaRebootPending = true;
    s_rebootTimeMs = millis() + 1500;
  });

  s_server.onNotFound([]() {
    s_server.sendHeader("Connection", "close");
    s_server.send_P(200, "text/html", SETUP_HTML);
  });

  s_server.begin();
}

void loopSetupPortal() {
  s_dnsServer.processNextRequest();
  s_server.handleClient();

  if (s_otaRebootPending && millis() > s_rebootTimeMs) {
    ESP.restart();
  }
}

static uint8_t *s_dashboardGzRam = nullptr;

// -----------------------------------------------------------------------------
// Station Mode (Full Control Hub & Cloud REST Services)
// -----------------------------------------------------------------------------
void initDashboardServer() {
  s_server.stop();

  // Cache GZIP dashboard into SRAM for high-speed, zero-DMA-fault delivery
  if (!s_dashboardGzRam) {
    s_dashboardGzRam = (uint8_t *)malloc(DASHBOARD_HTML_GZ_LEN);
    if (s_dashboardGzRam) {
      memcpy_P(s_dashboardGzRam, DASHBOARD_HTML_GZ, DASHBOARD_HTML_GZ_LEN);
    }
  }

  // Root Web Dashboard (Ultra-fast SRAM stream)
  s_server.on("/", HTTP_GET, []() {
    uint32_t t0 = millis();
    s_server.sendHeader("Content-Encoding", "gzip");
    s_server.sendHeader("Cache-Control", "no-cache");
    s_server.sendHeader("Connection", "close");
    s_server.setContentLength(DASHBOARD_HTML_GZ_LEN);
    s_server.send(200, "text/html", "");
    if (s_dashboardGzRam) {
      s_server.sendContent((const char *)s_dashboardGzRam,
                           DASHBOARD_HTML_GZ_LEN);
    }
    Serial.printf("[HTTP] Served %u bytes (gzip) in %u ms\n",
                  (unsigned int)DASHBOARD_HTML_GZ_LEN,
                  (unsigned int)(millis() - t0));
  });

  s_server.on("/index.html", HTTP_GET, []() {
    s_server.sendHeader("Location", "/");
    s_server.sendHeader("Connection", "close");
    s_server.send(302, "text/plain", "Redirecting to /");
  });

  // Telemetry REST API
  s_server.on("/api/status", HTTP_GET, []() {
    BambuTelemetry cur;
    portENTER_CRITICAL(&g_telemetryMux);
    cur = g_telemetry;
    portEXIT_CRITICAL(&g_telemetryMux);

    s_prefs.begin(NVS_NAMESPACE, true);
    uint8_t connMode =
        s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID);
    s_prefs.end();

    JsonDocument doc;
    doc["mqtt"] = cur.mqttConnected;
    doc["is_cloud"] = cur.isCloudMode;
    doc["conn_mode"] = connMode;
    doc["status_msg"] = cur.connStatusMsg;
    doc["gcode"] = cur.gcodeState;
    doc["stage"] = cur.stageDesc;
    doc["file"] = cur.fileName;
    doc["percent"] = cur.percent;
    doc["remaining"] = cur.remainingMin;
    doc["nozzle_temp"] = cur.nozzleTemp;
    doc["nozzle_target"] = cur.nozzleTarget;
    doc["bed_temp"] = cur.bedTemp;
    doc["bed_target"] = cur.bedTarget;
    doc["speed_lvl"] = cur.speedLevel;
    doc["speed_mag"] = cur.speedMag;
    doc["layer_cur"] = cur.currentLayer;
    doc["layer_total"] = cur.totalLayers;
    doc["current_page"] = getScreenPage();
    doc["auto_cycle"] = getScreenAutoCycle();

    String out;
    serializeJson(doc, out);
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", out);
  });

  // Screen Page Switch API
  s_server.on("/api/screen/page", HTTP_POST, []() {
    if (s_server.hasArg("plain")) {
      JsonDocument req;
      deserializeJson(req, s_server.arg("plain"));
      uint8_t p = req["page"] | 0;
      setScreenPage(p);
    } else if (s_server.hasArg("val")) {
      setScreenPage(s_server.arg("val").toInt());
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });
  s_server.on("/api/screen/page", HTTP_GET, []() {
    if (s_server.hasArg("val")) {
      setScreenPage(s_server.arg("val").toInt());
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Screen Auto-Cycle Toggle API
  s_server.on("/api/screen/autocycle", HTTP_POST, []() {
    if (s_server.hasArg("plain")) {
      JsonDocument req;
      deserializeJson(req, s_server.arg("plain"));
      bool en = req["enable"] | false;
      setScreenAutoCycle(en);
    } else if (s_server.hasArg("val")) {
      setScreenAutoCycle(s_server.arg("val").toInt() > 0);
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });
  s_server.on("/api/screen/autocycle", HTTP_GET, []() {
    if (s_server.hasArg("val")) {
      setScreenAutoCycle(s_server.arg("val").toInt() > 0);
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Connect via Pasted Cloud Access Token
  s_server.on("/api/bambu/token", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument req;
    deserializeJson(req, s_server.arg("plain"));

    String token = req["token"] | "";
    String region = req["region"] | "us";
    token.trim();

    if (token.length() == 0) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "application/json",
                    "{\"success\":false,\"message\":\"Token is empty\"}");
      return;
    }

    String apiBase = getCloudApiBase(region);
    String mqttHost = getCloudMqttHost(region);

    // Free active MQTT TLS session memory before opening HTTPS TLS client
    stopBambuMqtt();

    // 1. Decode username
    String username = decodeJwtUsername(token);
    if (username.length() == 0) {
      username = bambuCloudGetUid(apiBase, token);
    }

    if (username.length() == 0) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "application/json",
                    "{\"success\":false,\"message\":\"Could not derive "
                    "username from token. Please ensure token is valid.\"}");
      return;
    }

    // 2. Discover bound printers
    std::vector<BambuCloudDeviceInfo> devices;
    String err;
    bambuCloudFetchDevices(apiBase, token, devices, err);

    String chosenSerial = "";
    if (!devices.empty()) {
      chosenSerial = devices[0].devId;
    }

    // 3. Persist to NVS
    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putString("cloud_token", token);
    s_prefs.putString("cloud_user", username);
    s_prefs.putString("cloud_region", region);
    if (chosenSerial.length() > 0) {
      s_prefs.putString("bambu_serial", chosenSerial);
    }
    if (s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID) !=
        (uint8_t)BambuConnMode::HYBRID) {
      s_prefs.putUChar("conn_mode", (uint8_t)BambuConnMode::CLOUD);
    }
    s_prefs.end();

    // 4. Start Cloud MQTT
    if (chosenSerial.length() > 0) {
      initBambuMqttCloud(mqttHost.c_str(), username.c_str(), token.c_str(),
                         chosenSerial.c_str());
    }

    // 5. Build response
    JsonDocument resp;
    resp["success"] = true;
    resp["username"] = username;
    resp["serial"] = chosenSerial;
    JsonArray devArr = resp["devices"].to<JsonArray>();
    for (const auto &dev : devices) {
      JsonObject o = devArr.add<JsonObject>();
      o["dev_id"] = dev.devId;
      o["name"] = dev.name;
      o["model"] = dev.model;
      o["online"] = dev.online;
    }

    String out;
    serializeJson(resp, out);
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", out);
  });

  // Bambu Account Login
  s_server.on("/api/bambu/login", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument req;
    deserializeJson(req, s_server.arg("plain"));

    String email = req["email"] | "";
    String password = req["password"] | "";
    String region = req["region"] | "us";
    email.trim();

    String apiBase = getCloudApiBase(region);
    String mqttHost = getCloudMqttHost(region);

    // Free active MQTT TLS session memory before opening HTTPS TLS client
    stopBambuMqtt();

    String token, loginType, err;
    bool success =
        bambuCloudLogin(apiBase, email, password, token, loginType, err);

    if (success && token.length() > 0) {
      String username = decodeJwtUsername(token);
      if (username.length() == 0) {
        username = bambuCloudGetUid(apiBase, token);
      }

      std::vector<BambuCloudDeviceInfo> devices;
      String devErr;
      bambuCloudFetchDevices(apiBase, token, devices, devErr);

      String chosenSerial = "";
      if (!devices.empty()) {
        chosenSerial = devices[0].devId;
      }

      s_prefs.begin(NVS_NAMESPACE, false);
      s_prefs.putString("cloud_token", token);
      s_prefs.putString("cloud_user", username);
      s_prefs.putString("cloud_region", region);
      if (chosenSerial.length() > 0) {
        s_prefs.putString("bambu_serial", chosenSerial);
      }
      if (s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID) !=
          (uint8_t)BambuConnMode::HYBRID) {
        s_prefs.putUChar("conn_mode", (uint8_t)BambuConnMode::CLOUD);
      }
      s_prefs.end();

      if (chosenSerial.length() > 0) {
        initBambuMqttCloud(mqttHost.c_str(), username.c_str(), token.c_str(),
                           chosenSerial.c_str());
      }

      JsonDocument resp;
      resp["success"] = true;
      resp["username"] = username;
      resp["serial"] = chosenSerial;
      JsonArray devArr = resp["devices"].to<JsonArray>();
      for (const auto &dev : devices) {
        JsonObject o = devArr.add<JsonObject>();
        o["dev_id"] = dev.devId;
        o["name"] = dev.name;
        o["model"] = dev.model;
        o["online"] = dev.online;
      }

      String out;
      serializeJson(resp, out);
      s_server.sendHeader("Connection", "close");
      s_server.send(200, "application/json", out);
    } else if (loginType.length() > 0) {
      JsonDocument resp;
      resp["success"] = false;
      resp["verify_required"] = true;
      resp["login_type"] = loginType;
      resp["message"] = err;
      String out;
      serializeJson(resp, out);
      s_server.sendHeader("Connection", "close");
      s_server.send(200, "application/json", out);
    } else {
      JsonDocument resp;
      resp["success"] = false;
      resp["message"] = err;
      String out;
      serializeJson(resp, out);
      s_server.sendHeader("Connection", "close");
      s_server.send(401, "application/json", out);
    }
  });

  // Bambu Verification Code Submission
  s_server.on("/api/bambu/verify", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument req;
    deserializeJson(req, s_server.arg("plain"));

    String email = req["email"] | "";
    String code = req["code"] | "";
    String region = req["region"] | "us";
    email.trim();
    code.trim();

    String apiBase = getCloudApiBase(region);
    String mqttHost = getCloudMqttHost(region);

    // Free active MQTT TLS session memory before opening HTTPS TLS client
    stopBambuMqtt();

    String token, err;
    bool success = bambuCloudSubmitVerifyCode(apiBase, email, code, token, err);

    if (success && token.length() > 0) {
      String username = decodeJwtUsername(token);
      if (username.length() == 0) {
        username = bambuCloudGetUid(apiBase, token);
      }

      std::vector<BambuCloudDeviceInfo> devices;
      String devErr;
      bambuCloudFetchDevices(apiBase, token, devices, devErr);

      String chosenSerial = "";
      if (!devices.empty()) {
        chosenSerial = devices[0].devId;
      }

      s_prefs.begin(NVS_NAMESPACE, false);
      s_prefs.putString("cloud_token", token);
      s_prefs.putString("cloud_user", username);
      s_prefs.putString("cloud_region", region);
      if (chosenSerial.length() > 0) {
        s_prefs.putString("bambu_serial", chosenSerial);
      }
      if (s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID) !=
          (uint8_t)BambuConnMode::HYBRID) {
        s_prefs.putUChar("conn_mode", (uint8_t)BambuConnMode::CLOUD);
      }
      s_prefs.end();

      if (chosenSerial.length() > 0) {
        initBambuMqttCloud(mqttHost.c_str(), username.c_str(), token.c_str(),
                           chosenSerial.c_str());
      }

      JsonDocument resp;
      resp["success"] = true;
      resp["username"] = username;
      resp["serial"] = chosenSerial;
      JsonArray devArr = resp["devices"].to<JsonArray>();
      for (const auto &dev : devices) {
        JsonObject o = devArr.add<JsonObject>();
        o["dev_id"] = dev.devId;
        o["name"] = dev.name;
        o["model"] = dev.model;
        o["online"] = dev.online;
      }

      String out;
      serializeJson(resp, out);
      s_server.sendHeader("Connection", "close");
      s_server.send(200, "application/json", out);
    } else {
      JsonDocument resp;
      resp["success"] = false;
      resp["message"] = err;
      String out;
      serializeJson(resp, out);
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "application/json", out);
    }
  });

  // Select Bound Device
  s_server.on("/api/bambu/select_device", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument req;
    deserializeJson(req, s_server.arg("plain"));
    String serial = req["serial"] | "";

    if (serial.length() == 0) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing serial");
      return;
    }

    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putString("bambu_serial", serial);
    String token = s_prefs.getString("cloud_token", "");
    String user = s_prefs.getString("cloud_user", "");
    String reg = s_prefs.getString("cloud_region", "us");
    uint8_t mode =
        s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID);
    s_prefs.end();

    if ((mode == (uint8_t)BambuConnMode::CLOUD ||
         mode == (uint8_t)BambuConnMode::HYBRID) &&
        token.length() > 0 && user.length() > 0) {
      String mqttHost = getCloudMqttHost(reg);
      initBambuMqttCloud(mqttHost.c_str(), user.c_str(), token.c_str(),
                         serial.c_str());
    }

    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Connection Mode Switch API (0 = Cloud only, 1 = Local only, 2 = Hybrid)
  s_server.on("/api/conn_mode", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument doc;
    deserializeJson(doc, s_server.arg("plain"));
    uint8_t mode = doc["mode"] | (uint8_t)BambuConnMode::HYBRID;
    if (mode > (uint8_t)BambuConnMode::HYBRID) {
      mode = (uint8_t)BambuConnMode::HYBRID;
    }

    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putUChar("conn_mode", mode);
    String cloudToken = s_prefs.getString("cloud_token", "");
    String cloudUser = s_prefs.getString("cloud_user", "");
    String cloudRegion = s_prefs.getString("cloud_region", "us");
    String savedIp = s_prefs.getString("bambu_ip", "");
    String savedSerial = s_prefs.getString("bambu_serial", "");
    String savedCode = s_prefs.getString("bambu_code", "");
    s_prefs.end();

    if (cloudToken.length() > 0 && cloudUser.length() == 0) {
      cloudUser = decodeJwtUsername(cloudToken);
    }

    if (mode == (uint8_t)BambuConnMode::CLOUD) {
      if (cloudToken.length() > 0 && cloudUser.length() > 0 &&
          savedSerial.length() > 0) {
        String mqttHost = getCloudMqttHost(cloudRegion);
        initBambuMqttCloud(mqttHost.c_str(), cloudUser.c_str(),
                           cloudToken.c_str(), savedSerial.c_str());
      } else {
        stopBambuMqtt();
      }
    } else if (mode == (uint8_t)BambuConnMode::LOCAL) {
      if (savedIp.length() > 0 && savedSerial.length() > 0) {
        initBambuMqttLocal(savedIp.c_str(), savedSerial.c_str(),
                           savedCode.c_str());
      } else {
        stopBambuMqtt();
      }
    } else {
      // Hybrid: prefer local LAN if configured, otherwise Cloud
      if (savedIp.length() > 0 && savedSerial.length() > 0) {
        initBambuMqttLocal(savedIp.c_str(), savedSerial.c_str(),
                           savedCode.c_str());
      } else if (cloudToken.length() > 0 && cloudUser.length() > 0 &&
                 savedSerial.length() > 0) {
        String mqttHost = getCloudMqttHost(cloudRegion);
        initBambuMqttCloud(mqttHost.c_str(), cloudUser.c_str(),
                           cloudToken.c_str(), savedSerial.c_str());
      }
    }

    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Local LAN Configuration
  s_server.on("/api/config", HTTP_POST, []() {
    if (!s_server.hasArg("plain")) {
      s_server.sendHeader("Connection", "close");
      s_server.send(400, "text/plain", "Missing body");
      return;
    }
    JsonDocument doc;
    deserializeJson(doc, s_server.arg("plain"));

    const char *ip = doc["ip"] | "";
    const char *serial = doc["serial"] | "";
    const char *code = doc["code"] | "";
    uint8_t reqMode = doc["mode"] | (uint8_t)BambuConnMode::LOCAL;
    if (reqMode > (uint8_t)BambuConnMode::HYBRID) {
      reqMode = (uint8_t)BambuConnMode::LOCAL;
    }

    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putString("bambu_ip", ip);
    s_prefs.putString("bambu_serial", serial);
    s_prefs.putString("bambu_code", code);
    s_prefs.putUChar("conn_mode", reqMode);
    s_prefs.end();

    if (reqMode != (uint8_t)BambuConnMode::CLOUD) {
      initBambuMqttLocal(ip, serial, code);
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Mood Override API
  s_server.on("/api/mood", HTTP_GET, []() {
    String m = s_server.arg("val");
    if (m == "AUTO") {
      setCharacterMoodOverride(PrinterMood::IDLE, false);
    } else if (m == "IDLE") {
      setCharacterMoodOverride(PrinterMood::IDLE, true);
    } else if (m == "PRINTING") {
      setCharacterMoodOverride(PrinterMood::PRINTING, true);
    } else if (m == "PREPARING") {
      setCharacterMoodOverride(PrinterMood::PREPARING, true);
    } else if (m == "PAUSED") {
      setCharacterMoodOverride(PrinterMood::PAUSED, true);
    } else if (m == "FINISH") {
      setCharacterMoodOverride(PrinterMood::FINISH, true);
    } else if (m == "ERROR") {
      setCharacterMoodOverride(PrinterMood::ERROR, true);
    }
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Eye Color Preset API
  s_server.on("/api/color", HTTP_GET, []() {
    int c = s_server.arg("val").toInt();
    setCharacterColor((uint8_t)c);
    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putUChar("eye_color", (uint8_t)c);
    s_prefs.end();
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // Brightness API
  s_server.on("/api/bright", HTTP_GET, []() {
    int b = s_server.arg("val").toInt();
    requestDisplayBrightness(b);
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // 180 Rotation Flip API
  s_server.on("/api/flip", HTTP_GET, []() {
    requestDisplayFlip();
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "OK");
  });

  // GIF File Upload Endpoint (saves to SD card if mounted, else LittleFS)
  s_server.on(
      "/api/upload_gif", HTTP_POST,
      []() {
        s_server.sendHeader("Access-Control-Allow-Origin", "*");
        s_server.sendHeader("Connection", "close");
        s_server.send(200, "text/plain",
                      isSdMounted() ? "Saved to SD Card" : "Saved to Flash");
      },
      []() {
        HTTPUpload &upload = s_server.upload();
        static File fsUploadFile;
        static File fsAnimCopy;
        static bool usingSd = false;
        if (upload.status == UPLOAD_FILE_START) {
          String filename = upload.filename;
          int slash = filename.lastIndexOf('/');
          if (slash >= 0) filename = filename.substring(slash + 1);
          int bslash = filename.lastIndexOf('\\');
          if (bslash >= 0) filename = filename.substring(bslash + 1);
          if (filename.length() == 0) filename = "anim.gif";
          if (!filename.startsWith("/")) filename = "/" + filename;

          usingSd = isSdMounted();
          lockSpiBus();
          if (usingSd) {
            fsUploadFile = SD.open(filename, FILE_WRITE);
            fsAnimCopy = File();
          } else {
            fsUploadFile = LittleFS.open(filename, "w");
            fsAnimCopy = (filename != "/anim.gif") ? LittleFS.open("/anim.gif", "w") : File();
          }
          unlockSpiBus();
        } else if (upload.status == UPLOAD_FILE_WRITE) {
          lockSpiBus();
          if (fsUploadFile) {
            fsUploadFile.write(upload.buf, upload.currentSize);
          }
          if (fsAnimCopy) {
            fsAnimCopy.write(upload.buf, upload.currentSize);
          }
          unlockSpiBus();
        } else if (upload.status == UPLOAD_FILE_END) {
          lockSpiBus();
          if (fsUploadFile) fsUploadFile.close();
          if (fsAnimCopy) fsAnimCopy.close();
          unlockSpiBus();
          Serial.printf("[GIF] Upload complete (%s): %s (%u bytes)\n",
                        usingSd ? "SD" : "LittleFS",
                        upload.filename.c_str(), upload.totalSize);
        }
      });

  // GIF Gallery List API (scans SD card and LittleFS for .gif files)
  s_server.on("/api/gifs", HTTP_GET, []() {
    JsonDocument doc;
    doc["sd"] = isSdMounted();
    doc["playing"] = isGifModeActive();
    doc["current"] = getCurrentGifPath();
    JsonArray arr = doc["files"].to<JsonArray>();

    auto scanDir = [&](fs::FS &fs, const char *dirPath, const char *srcTag) {
      File dir = fs.open(dirPath);
      if (!dir || !dir.isDirectory()) return;
      File entry = dir.openNextFile();
      while (entry) {
        if (!entry.isDirectory()) {
          String name = entry.name();
          if (!name.startsWith("/")) {
            if (strcmp(dirPath, "/") == 0) {
              name = "/" + name;
            } else {
              name = String(dirPath) + "/" + name;
            }
          }
          String lower = name;
          lower.toLowerCase();
          if (lower.endsWith(".gif")) {
            JsonObject o = arr.add<JsonObject>();
            o["name"] = name;
            o["size"] = (uint32_t)entry.size();
            o["src"] = srcTag;
          }
        }
        entry.close();
        entry = dir.openNextFile();
      }
      dir.close();
    };

    if (isSdMounted()) {
      lockSpiBus();
      scanDir(SD, "/", "sd");
      if (SD.exists("/gifs")) {
        scanDir(SD, "/gifs", "sd");
      }
      unlockSpiBus();
    }
    scanDir(LittleFS, "/", "flash");

    String out;
    serializeJson(doc, out);
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", out);
  });

  // GIF Delete API
  s_server.on("/api/gif/delete", HTTP_POST, []() {
    String file = s_server.arg("file");
    if (file.length() == 0 && s_server.hasArg("plain")) {
      JsonDocument req;
      deserializeJson(req, s_server.arg("plain"));
      file = req["file"] | "";
    }
    if (file.length() > 0 && !file.startsWith("/")) file = "/" + file;

    if (isGifModeActive() && getCurrentGifPath() == file) {
      requestStopGif();
      delay(30);
    }

    bool deleted = false;
    if (file.length() > 1) {
      if (isSdMounted()) {
        lockSpiBus();
        if (SD.exists(file)) {
          deleted = SD.remove(file);
        }
        unlockSpiBus();
      }
      if (!deleted && LittleFS.exists(file)) {
        deleted = LittleFS.remove(file);
      }
    }

    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(deleted ? 200 : 404, "text/plain", deleted ? "Deleted" : "File not found");
  });

  // SD Card Rescan / Remount API
  s_server.on("/api/sd/rescan", HTTP_POST, []() {
    bool ok = remountSdStorage();
    String json = String("{\"sd\":") + (ok ? "true" : "false") + "}";
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", json);
  });

  // GIF Playback Controls API
  s_server.on("/api/gif/play", HTTP_POST, []() {
    String file = s_server.arg("file");
    if (file.length() == 0 && s_server.hasArg("plain")) {
      JsonDocument req;
      deserializeJson(req, s_server.arg("plain"));
      file = req["file"] | "";
    }
    bool ok = requestPlayGif(file);
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    if (ok) {
      s_server.send(200, "text/plain", "Playing GIF animation on screen");
    } else {
      s_server.send(400, "text/plain", "No GIF found. Please upload or copy a .gif file to SD card!");
    }
  });

  s_server.on("/api/gif/stop", HTTP_POST, []() {
    requestStopGif();
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "text/plain", "Returned to Character Eyes");
  });

  s_server.on("/api/gif/status", HTTP_GET, []() {
    String json = String("{\"playing\":") + (isGifModeActive() ? "true" : "false") + "}";
    s_server.sendHeader("Access-Control-Allow-Origin", "*");
    s_server.sendHeader("Connection", "close");
    s_server.send(200, "application/json", json);
  });

  // WLED-Style Firmware Web OTA Update Endpoint
  s_server.on(
      "/update", HTTP_POST,
      []() {
        s_server.sendHeader("Connection", "close");
        s_server.send(200, "text/plain", (Update.hasError()) ? "FAIL" : "OK");
        s_otaRebootPending = true;
        s_rebootTimeMs = millis() + 1500;
      },
      []() {
        HTTPUpload &upload = s_server.upload();
        if (upload.status == UPLOAD_FILE_START) {
          Serial.printf("[OTA] Starting firmware update: %s\n",
                        upload.filename.c_str());
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            Update.printError(Serial);
          }
        } else if (upload.status == UPLOAD_FILE_WRITE) {
          if (Update.write(upload.buf, upload.currentSize) !=
              upload.currentSize) {
            Update.printError(Serial);
          }
        } else if (upload.status == UPLOAD_FILE_END) {
          if (Update.end(true)) {
            Serial.printf("[OTA] Firmware update complete! Total: %u bytes\n",
                          upload.totalSize);
          } else {
            Update.printError(Serial);
          }
        }
      });

  s_server.begin();
}

void loopDashboardServer() {
  s_server.handleClient();

  if (s_otaRebootPending && millis() > s_rebootTimeMs) {
    Serial.println("[SYSTEM] OTA successful. Rebooting into new firmware...");
    ESP.restart();
  }
}
