#include "bambu_cloud.h"
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <mbedtls/base64.h>
#include <vector>

// -----------------------------------------------------------------------------
// JWT Token Payload Decoding
// -----------------------------------------------------------------------------
String decodeJwtUsername(const String& token) {
  int firstDot = token.indexOf('.');
  if (firstDot < 0) return "";
  int secondDot = token.indexOf('.', firstDot + 1);
  if (secondDot < 0) return "";

  String payloadB64 = token.substring(firstDot + 1, secondDot);
  payloadB64.replace('-', '+');
  payloadB64.replace('_', '/');
  while ((payloadB64.length() % 4) != 0) {
    payloadB64 += '=';
  }

  size_t maxLen = payloadB64.length();
  std::vector<unsigned char> decoded(maxLen + 1, 0);
  size_t olen = 0;
  int res = mbedtls_base64_decode(decoded.data(), maxLen, &olen,
                                  (const unsigned char*)payloadB64.c_str(), payloadB64.length());
  if (res != 0 || olen == 0) return "";
  decoded[olen] = '\0';

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, (char*)decoded.data(), olen);
  if (err) return "";

  if (doc["username"].is<const char*>()) {
    const char* u = doc["username"];
    if (strlen(u) > 0) return String(u);
  }
  if (doc["uid"].is<long long>()) {
    long long uid = doc["uid"];
    if (uid > 0) return "u_" + String((unsigned long)uid);
  } else if (doc["uid"].is<const char*>()) {
    const char* uidStr = doc["uid"];
    if (strlen(uidStr) > 0) return "u_" + String(uidStr);
  }

  return "";
}

// -----------------------------------------------------------------------------
// Fetch UID from Preference API
// -----------------------------------------------------------------------------
String bambuCloudGetUid(const String& apiBase, const String& token) {
  if (token.length() == 0) return "";

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(10);

  HTTPClient https;
  String url = apiBase + "/v1/design-user-service/my/preference";

  if (!https.begin(client, url)) return "";

  https.addHeader("User-Agent", "Mimo/1.0");
  https.addHeader("Accept", "application/json");
  https.addHeader("Accept-Encoding", "identity");
  https.addHeader("Authorization", "Bearer " + token);

  int httpCode = https.GET();
  String username = "";

  if (httpCode >= 200 && httpCode < 300) {
    String payload = https.getString();
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, payload);
    if (!err) {
      JsonObject data = doc["data"];
      if (!data.isNull()) {
        if (data["uid"].is<long long>()) {
          username = "u_" + String((unsigned long)data["uid"].as<long long>());
        } else if (data["uidStr"].is<const char*>()) {
          username = "u_" + String(data["uidStr"].as<const char*>());
        }
      }
    }
  }

  https.end();
  return username;
}

// -----------------------------------------------------------------------------
// Account Sign-in (Email + Password)
// -----------------------------------------------------------------------------
bool bambuCloudLogin(const String& apiBase, const String& email, const String& password,
                     String& outToken, String& outLoginType, String& outErr) {
  outToken = "";
  outLoginType = "";
  outErr = "";

  Serial.printf("[CLOUD] Login to %s (freeHeap=%u, internal=%u, dns=%s)\n",
                apiBase.c_str(), ESP.getFreeHeap(),
                heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                WiFi.dnsIP().toString().c_str());

  WiFiClientSecure* client = new WiFiClientSecure();
  if (!client) {
    outErr = "Out of memory creating TLS client";
    return false;
  }
  client->setInsecure();
  client->setTimeout(15);
  client->setHandshakeTimeout(15);

  HTTPClient https;
  https.setTimeout(15000);
  String url = apiBase + "/v1/user-service/user/login";

  if (!https.begin(*client, url)) {
    delete client;
    outErr = "Failed to initialize HTTPS connection";
    return false;
  }

  https.addHeader("User-Agent", "Mimo/1.0");
  https.addHeader("Content-Type", "application/json");
  https.addHeader("Accept", "application/json");
  https.addHeader("Accept-Encoding", "identity");

  JsonDocument reqDoc;
  reqDoc["account"] = email;
  reqDoc["password"] = password;
  String reqBody;
  serializeJson(reqDoc, reqBody);

  int httpCode = https.POST(reqBody);
  String respBody = https.getString();
  https.end();
  delete client;

  Serial.printf("[CLOUD] POST %s -> httpCode=%d\n", url.c_str(), httpCode);

  if (httpCode <= 0) {
    outErr = "HTTP Connection error: " + https.errorToString(httpCode);
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, respBody);
  if (err) {
    Serial.printf("[CLOUD] JSON err (%s), body: %s\n", err.c_str(), respBody.c_str());
    if (httpCode == 403) {
      outErr = "Blocked by Cloudflare (HTTP 403). Please use 'Paste Access Token' instead.";
    } else {
      outErr = "Invalid JSON response from Bambu Cloud (HTTP " + String(httpCode) + ")";
    }
    return false;
  }

  JsonObject data = doc["data"];

  // Direct login success with token
  if (!data.isNull() && data["accessToken"].is<const char*>()) {
    outToken = String(data["accessToken"].as<const char*>());
    return true;
  }
  if (doc["accessToken"].is<const char*>()) {
    outToken = String(doc["accessToken"].as<const char*>());
    return true;
  }

  // 2-Step Verification or Email Code required
  if (!data.isNull() && data["loginType"].is<const char*>()) {
    outLoginType = String(data["loginType"].as<const char*>());
    outErr = "Verification code required (" + outLoginType + ")";
    return false;
  }
  if (doc["loginType"].is<const char*>()) {
    outLoginType = String(doc["loginType"].as<const char*>());
    outErr = "Verification code required (" + outLoginType + ")";
    return false;
  }

  if (doc["error"].is<const char*>()) {
    outErr = String(doc["error"].as<const char*>());
  } else if (doc["message"].is<const char*>()) {
    outErr = String(doc["message"].as<const char*>());
  } else {
    outErr = "Login rejected (HTTP " + String(httpCode) + ")";
  }
  return false;
}

// -----------------------------------------------------------------------------
// Verification Code Submission
// -----------------------------------------------------------------------------
bool bambuCloudSubmitVerifyCode(const String& apiBase, const String& email, const String& code,
                               String& outToken, String& outErr) {
  outToken = "";
  outErr = "";

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(15);

  HTTPClient https;
  String url = apiBase + "/v1/user-service/user/login";

  if (!https.begin(client, url)) {
    outErr = "Failed to connect to verification server";
    return false;
  }

  https.addHeader("User-Agent", "Mimo/1.0");
  https.addHeader("Content-Type", "application/json");
  https.addHeader("Accept", "application/json");
  https.addHeader("Accept-Encoding", "identity");

  JsonDocument reqDoc;
  reqDoc["account"] = email;
  reqDoc["code"] = code;
  String reqBody;
  serializeJson(reqDoc, reqBody);

  int httpCode = https.POST(reqBody);
  String respBody = https.getString();
  https.end();

  if (httpCode <= 0) {
    outErr = "Connection error: " + https.errorToString(httpCode);
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, respBody);
  if (err) {
    outErr = "Invalid JSON response from server";
    return false;
  }

  JsonObject data = doc["data"];
  if (!data.isNull() && data["accessToken"].is<const char*>()) {
    outToken = String(data["accessToken"].as<const char*>());
    return true;
  }
  if (doc["accessToken"].is<const char*>()) {
    outToken = String(doc["accessToken"].as<const char*>());
    return true;
  }

  if (doc["error"].is<const char*>()) {
    outErr = String(doc["error"].as<const char*>());
  } else if (doc["message"].is<const char*>()) {
    outErr = String(doc["message"].as<const char*>());
  } else {
    outErr = "Verification failed (HTTP " + String(httpCode) + ")";
  }
  return false;
}

// -----------------------------------------------------------------------------
// Discover Bound Printers
// -----------------------------------------------------------------------------
bool bambuCloudFetchDevices(const String& apiBase, const String& token,
                            std::vector<BambuCloudDeviceInfo>& outDevices, String& outErr) {
  outDevices.clear();
  outErr = "";

  if (token.length() == 0) {
    outErr = "Access token is empty";
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();
  client.setTimeout(15);

  HTTPClient https;
  String url = apiBase + "/v1/iot-service/api/user/bind";

  if (!https.begin(client, url)) {
    outErr = "Failed to reach Bambu IoT service";
    return false;
  }

  https.addHeader("User-Agent", "Mimo/1.0");
  https.addHeader("Accept", "application/json");
  https.addHeader("Accept-Encoding", "identity");
  https.addHeader("Authorization", "Bearer " + token);

  int httpCode = https.GET();
  String respBody = https.getString();
  https.end();

  if (httpCode < 200 || httpCode >= 300) {
    outErr = "Failed to fetch devices (HTTP " + String(httpCode) + ")";
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, respBody);
  if (err) {
    outErr = "Invalid JSON returned by device query";
    return false;
  }

  JsonArray devices = doc["devices"].as<JsonArray>();
  if (devices.isNull()) {
    JsonObject data = doc["data"];
    if (!data.isNull()) {
      devices = data["devices"].as<JsonArray>();
    }
  }

  if (devices.isNull() || devices.size() == 0) {
    outErr = "No printers bound to this Bambu account";
    return false;
  }

  for (JsonObject dev : devices) {
    BambuCloudDeviceInfo info;
    info.devId  = dev["dev_id"] | "";
    info.name   = dev["name"] | dev["dev_model_name"] | "Bambu Printer";
    info.model  = dev["dev_model_name"] | "Bambu";
    info.online = dev["online"] | false;
    if (info.devId.length() > 0) {
      outDevices.push_back(info);
    }
  }

  return (!outDevices.empty());
}
