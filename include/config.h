#pragma once
#include <Arduino.h>

// =============================================================================
// Project:     MIMO - Smart Bambu Monitor
// Target:      Seeed Studio XIAO ESP32-S3 Plus (1.47" Touch LCD, 320x172)
// =============================================================================

// -----------------------------------------------------------------------------
// 1. Hardware Pin Definitions
// -----------------------------------------------------------------------------
static constexpr int8_t I2C_SDA_PIN    = 5;   // D4 (I2C SDA for Touch AXS5106L)
static constexpr int8_t I2C_SCL_PIN    = 6;   // D5 (I2C SCL for Touch AXS5106L)
static constexpr int8_t SD_CS_PIN      = 43;  // D6 (Must be held HIGH to prevent SPI bus collision)
static constexpr int8_t TOUCH_INT_PIN  = 44;  // D7 (Touch controller INT)
static constexpr int8_t BTN_1_PIN      = 11;  // D19: Physical Button 1 / User Key A (Next Page)
static constexpr int8_t BTN_2_PIN      = 42;  // D15: Physical Button 2 / User Key B (Prev Page / Flip 180)
static constexpr int8_t BTN_BOOT_PIN   = 0;   // Onboard BOOT Button (Quick View Toggle)
static constexpr int8_t BAT_ADC_PIN    = 10;  // D16: Battery ADC (ADC1_CH9 via 316k/160k divider)
static constexpr float  DIVIDER_RATIO  = (316.0f + 160.0f) / 160.0f; // 2.975x ratio

// -----------------------------------------------------------------------------
// 2. Display & Geometry Parameters
// -----------------------------------------------------------------------------
static constexpr int SCREEN_W = 320;
static constexpr int SCREEN_H = 172;

// Expressive Solid Eye Geometry (Centered for 320x172 LCD - Wide First Version Spacing)
static constexpr int EYE_W = 76;
static constexpr int EYE_H = 120;
static constexpr int EYE_R = 30;

static constexpr float LEFT_HOME_CX  = 74.0f;
static constexpr float LEFT_HOME_CY  = 86.0f;
static constexpr float RIGHT_HOME_CX = 246.0f;
static constexpr float RIGHT_HOME_CY = 86.0f;

static constexpr float MIN_EYE_GAP   = 14.0f;
static constexpr float SCREEN_PAD    = 4.0f;

// -----------------------------------------------------------------------------
// 3. Application State & Enums
// -----------------------------------------------------------------------------
enum class AppMode {
  SETUP_AP,       // Initial setup portal with QR Code & AP
  CONNECTING,     // Connecting to Wi-Fi station
  RUNNING,        // Normal operation (Character / Dashboard / Telemetry)
  GIF_MODE        // Playing uploaded custom GIF
};

enum class BambuConnMode {
  CLOUD = 0,      // Cloud only: uses Bambu Cloud MQTT
  LOCAL = 1,      // Local only: connects directly to printer over LAN
  HYBRID = 2      // Hybrid (recommended): combines cloud and local, auto-selects better path
};

enum class PrinterMood {
  IDLE,           // Calm, relaxed, breathing
  PREPARING,      // Attentive upward gaze (Heating, bed leveling, homing)
  PRINTING,       // Active toolhead tracking raster scan
  PAUSED,         // Inquisitive / questioning gaze (?_o)
  FINISH,         // Ecstatic celebration happy curves (^ ^)
  ERROR,          // Distressed squinting (> <)
  MANUAL          // User-forced expression via Web Dashboard
};

enum class EyeColorPreset {
  WHITE   = 0,    // 0xFFFF
  CYAN    = 1,    // 0x07FF
  GREEN   = 2,    // 0x07E0
  AMBER   = 3,    // 0xFDE0
  MAGENTA = 4,    // 0xF81F
  RED     = 5     // 0xF800
};

// -----------------------------------------------------------------------------
// 4. Default Network & Bambu Settings
// -----------------------------------------------------------------------------
#define DEFAULT_AP_SSID        "Mimo-Setup"
#define DEFAULT_AP_PASS        ""                     // Open AP for friction-free setup
#define DEFAULT_AP_IP          IPAddress(192, 168, 4, 1)
#define DEFAULT_AP_GW          IPAddress(192, 168, 4, 1)
#define DEFAULT_AP_SUBNET      IPAddress(255, 255, 255, 0)

#define BAMBU_MQTT_PORT        8883
#define BAMBU_MQTT_USER        "bblp"
#define NVS_NAMESPACE          "bambu_comp"
