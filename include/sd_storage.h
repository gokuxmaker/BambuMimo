#pragma once
#include <Arduino.h>
#include <FS.h>
#include <SD.h>
#include <LittleFS.h>

// =============================================================================
// SD Card Storage Driver with SPI Bus Arbitration (XIAO ESP32-S3 Plus 1.47")
// Hardware pins: SD_CS=D6, SCK=D8, MISO=D9, MOSI=D10 (shared with LCD)
// =============================================================================

bool initSdStorage();
bool isSdMounted();
bool remountSdStorage();
fs::FS& getGifStorageFs();

void lockSpiBus();
void unlockSpiBus();
