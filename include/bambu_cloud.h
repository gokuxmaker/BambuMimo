#pragma once
#include <Arduino.h>
#include <vector>

// =============================================================================
// Bambu Lab Cloud Service Client (REST API + Token Auth + Device Binding)
// =============================================================================

struct BambuCloudDeviceInfo {
  String devId;
  String name;
  String model;
  bool   online = false;
};

// Decodes the JWT access token and extracts the Bambu username ("u_<uid>" or "username")
String decodeJwtUsername(const String& token);

// Fetches UID from preference API if not decoded directly from JWT
String bambuCloudGetUid(const String& apiBase, const String& token);

// Authenticates via Bambu account credentials (Email + Password)
bool bambuCloudLogin(const String& apiBase, const String& email, const String& password,
                     String& outToken, String& outLoginType, String& outErr);

// Submits 2-step verification code (sent via email / 2FA)
bool bambuCloudSubmitVerifyCode(const String& apiBase, const String& email, const String& code,
                               String& outToken, String& outErr);

// Discovers all 3D printers bound to the authenticated Bambu account
bool bambuCloudFetchDevices(const String& apiBase, const String& token,
                            std::vector<BambuCloudDeviceInfo>& outDevices, String& outErr);
