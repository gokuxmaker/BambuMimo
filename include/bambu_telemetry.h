#pragma once
#include <Arduino.h>
#include "config.h"

// =============================================================================
// Bambu Lab 3D Printer Telemetry State & Data Models
// =============================================================================
struct BambuTelemetry {
  PrinterMood mood = PrinterMood::IDLE;
  char        gcodeState[20] = "DISCONNECTED";
  char        stageDesc[32]  = "Offline";
  char        fileName[48]   = "";
  int         percent        = 0;
  int         remainingMin   = 0;
  float       nozzleTemp     = 0.0f;
  float       nozzleTarget   = 0.0f;
  float       bedTemp        = 0.0f;
  float       bedTarget      = 0.0f;
  int         speedLevel     = 2; // 1=Silent, 2=Standard, 3=Sport, 4=Ludicrous
  int         speedMag       = 100;
  int         currentLayer   = 0;
  int         totalLayers    = 0;
  int         stageId        = -1;
  uint32_t    lastReportMs   = 0;
  uint32_t    reportCount    = 0;
  bool        mqttConnected  = false;
  bool        wifiConnected  = false;
  bool        isCloudMode    = true;
  char        connStatusMsg[64] = "Waiting for configuration";
  float       batteryVolt    = 4.10f;
  uint8_t     batteryPct     = 95;
};

// Global thread-safe telemetry and mutex
extern BambuTelemetry g_telemetry;
extern portMUX_TYPE   g_telemetryMux;

// Translate Bambu Stage IDs to clear user-friendly descriptions
inline const char* getBambuStageDesc(int stageId) {
  switch (stageId) {
    case 0:  return "Printing";
    case 1:  return "Auto Bed Leveling";
    case 2:  return "Heatbed Preheating";
    case 3:  return "Sweeping XY Mech";
    case 4:  return "Changing Filament";
    case 5:  return "M400 Pause";
    case 6:  return "Filament Runout";
    case 7:  return "Heating Hotend";
    case 8:  return "Calibrating Extrusion";
    case 9:  return "Scanning Bed Surface";
    case 10: return "Inspecting 1st Layer";
    case 11: return "Identifying Plate";
    case 12: return "Calibrating Micro-LiDAR";
    case 13: return "Homing Toolhead";
    case 14: return "Cleaning Nozzle Tip";
    case 15: return "Checking Extruder";
    case 16: return "User Paused";
    case 17: return "Front Cover Falling";
    case 18: return "Calibrating LiDAR";
    case 19: return "Calibrating Flow";
    case 20: return "Nozzle Temp Error";
    case 21: return "Bed Temp Error";
    case 22: return "Filament Unloading";
    case 23: return "Step Skipped";
    case 24: return "Filament Loading";
    case 25: return "Motor Noise Calib";
    case 26: return "AMS Lost";
    case 27: return "Low Fan Speed";
    default: return "Processing";
  }
}

// Convert Bambu gcode_state string to PrinterMood
inline PrinterMood mapGcodeStateToMood(const char* stateStr, int stageId) {
  if (stateStr == nullptr || strlen(stateStr) == 0) return PrinterMood::IDLE;

  String s = stateStr;
  s.toUpperCase();

  if (s.indexOf("FAIL") >= 0 || s.indexOf("ERR") >= 0 || s.indexOf("CANCEL") >= 0 || stageId == 17 || stageId == 20 || stageId == 21) {
    return PrinterMood::ERROR;
  }
  if (s.indexOf("PAUSE") >= 0 || stageId == 6 || stageId == 16) {
    return PrinterMood::PAUSED;
  }
  if (s.indexOf("FINISH") >= 0 || s.indexOf("DONE") >= 0 || s.indexOf("COMPLETE") >= 0) {
    return PrinterMood::FINISH;
  }
  if (s.indexOf("PREPARE") >= 0 || s.indexOf("HEAT") >= 0 || s.indexOf("INIT") >= 0 || (stageId >= 1 && stageId <= 15)) {
    return PrinterMood::PREPARING;
  }
  if (s.indexOf("RUNNING") >= 0 || s.indexOf("PRINTING") >= 0) {
    return PrinterMood::PRINTING;
  }
  if (s.indexOf("IDLE") >= 0 || s.indexOf("WAIT") >= 0) {
    return PrinterMood::IDLE;
  }
  return PrinterMood::IDLE;
}
