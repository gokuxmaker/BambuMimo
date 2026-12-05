#include "sd_storage.h"
#include <SPI.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

static constexpr uint8_t SD_CS_PIN    = D6;
static constexpr uint8_t SPI_SCK_PIN  = D8;
static constexpr uint8_t SD_MISO_PIN  = D9;
static constexpr uint8_t SPI_MOSI_PIN = D10;

static SemaphoreHandle_t s_spiMutex = nullptr;
static bool s_sdMounted = false;

void lockSpiBus() {
  if (s_spiMutex) {
    xSemaphoreTakeRecursive(s_spiMutex, portMAX_DELAY);
  }
}

void unlockSpiBus() {
  if (s_spiMutex) {
    xSemaphoreGiveRecursive(s_spiMutex);
  }
}

static void sdCsIdle() {
  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);
}

bool initSdStorage() {
  if (!s_spiMutex) {
    s_spiMutex = xSemaphoreCreateRecursiveMutex();
  }

  lockSpiBus();
  sdCsIdle();
  SPI.begin(SPI_SCK_PIN, SD_MISO_PIN, SPI_MOSI_PIN, SD_CS_PIN);
  delay(20);

  const uint32_t freqs[] = {4000000, 1000000, 400000};
  for (uint8_t i = 0; i < sizeof(freqs) / sizeof(freqs[0]); ++i) {
    sdCsIdle();
    if (SD.begin(SD_CS_PIN, SPI, freqs[i])) {
      s_sdMounted = true;
      uint64_t cardMB = SD.cardSize() / (1024ULL * 1024ULL);
      Serial.printf("[SD] Mounted OK (%llu MB @ %lu Hz)\n", cardMB, (unsigned long)freqs[i]);
      sdCsIdle();
      unlockSpiBus();
      return true;
    }
  }

  s_sdMounted = false;
  sdCsIdle();
  Serial.println("[SD] No SD card detected (using LittleFS fallback).");
  unlockSpiBus();
  return false;
}

bool remountSdStorage() {
  lockSpiBus();
  if (s_sdMounted) {
    SD.end();
    s_sdMounted = false;
    delay(20);
  }
  unlockSpiBus();
  return initSdStorage();
}

bool isSdMounted() {
  return s_sdMounted;
}

fs::FS& getGifStorageFs() {
  if (s_sdMounted) {
    return SD;
  }
  return LittleFS;
}
