#pragma once
#include <Arduino.h>
#include "config.h"
#include "display_driver.h"
#include "bambu_telemetry.h"

// =============================================================================
// Character Eye Animations, Layouts, & Graphics Engine with Gyro Physics
// =============================================================================

struct EyeColorRGB {
  uint16_t color;
  const char* name;
};

static const EyeColorRGB kEyeColors[] = {
  { 0xFFFF, "Pure White" },   // 0
  { 0x07FF, "Cyber Cyan" },   // 1
  { 0x07E0, "Matrix Green" }, // 2
  { 0xFDE0, "Sunset Amber" }, // 3
  { 0xF81F, "Cyber Magenta"}, // 4
  { 0xF800, "Plasma Red" }    // 5
};

struct EyeBody {
  float homeCx, homeCy; // Resting center in screen coords
  float ox, oy;         // Dynamic offset from resting center (px)
  float vx, vy;         // Velocity (px/s)
  float squash;         // Vertical stretch (>0 tall/narrow, <0 flat/wide)
  float squashVel;      // Spring velocity for squash/stretch
  float stiffness;      // Return spring constant
  float damping;        // Viscous damping
  float restitution;    // Wall bounce restitution
  float winkTimer;      // >0 when winking from touch tap
};

void initCharacterRenderer();
void playStartupAnimation();
void updateCharacterPhysics(float dt, bool displayFlipped);
void renderSetupScreen(const char* apSsid, const char* url);
void renderConnectedSplash(const char* ipStr);
void renderCharacterView();
void renderProgressHeroView();
void renderTemperatureView();
void renderPrintJobView();
void renderBedLevelingView();
void renderMechanicalLiveView();
void renderNetworkView(const char* ipStr, const char* ssidStr, int rssi);
void triggerTouchWink(int touchX);
void kickCharacterEyes(float minSpeed, float maxSpeed);
void setCharacterColor(uint8_t idx);
void setCharacterMoodOverride(PrinterMood mood, bool active);
void setScreenPage(uint8_t page);
uint8_t getScreenPage();
void setScreenAutoCycle(bool en);
bool getScreenAutoCycle();
