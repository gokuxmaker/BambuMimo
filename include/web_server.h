#pragma once
#include <Arduino.h>

// =============================================================================
// Web Server, Captive Portal, REST API, & WLED-Style OTA Updater
// =============================================================================

void initSetupPortal();
void loopSetupPortal();

void initDashboardServer();
void loopDashboardServer();

void requestDisplayFlip();
void requestDisplayBrightness(int b);

bool requestPlayGif(const String& path = "");
void requestStopGif();
bool isGifModeActive();
