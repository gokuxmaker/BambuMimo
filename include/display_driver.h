#pragma once
#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LovyanGFX.hpp>
#include <Wire.h>
#include "config.h"

// =============================================================================
// Calibrated LovyanGFX Driver for Seeed 1.47" JD9853A IPS (80 MHz SPI DMA)
// =============================================================================
class LGFX_XIAO_147 : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789  _panel_instance;
  lgfx::Bus_SPI       _bus_instance;
  lgfx::Light_PWM     _light_instance;

public:
  LGFX_XIAO_147() {
    {
      auto cfg = _bus_instance.config();
      cfg.spi_host    = SPI2_HOST;
      cfg.spi_mode    = 0;
      cfg.freq_write  = 50000000;         // 50 MHz rock-solid hardware SPI (validated rate)
      cfg.freq_read   = 16000000;
      cfg.spi_3wire   = false;
      cfg.use_lock    = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;  // Hardware DMA

      cfg.pin_sclk = 7; // D8 (SCK)
      cfg.pin_mosi = 9; // D10 (MOSI)
      cfg.pin_miso = 8; // D9 (MISO)
      cfg.pin_dc   = 4; // D3 (DC)

      _bus_instance.config(cfg);
      _panel_instance.setBus(&_bus_instance);
    }

    {
      auto cfg = _panel_instance.config();
      cfg.pin_cs           = 3;     // D2 (CS)
      cfg.pin_rst          = 13;    // Hardware Reset
      cfg.pin_busy         = -1;
      cfg.panel_width      = 172;   // Native width
      cfg.panel_height     = 320;   // Native height
      cfg.offset_x         = 34;    // Column offset
      cfg.offset_y         = 0;

      // Calibration for Seeed 1.47" JD9853A IPS:
      cfg.offset_rotation  = 4;     // Fixes horizontal mirror
      cfg.invert           = false; // Inversion disabled
      cfg.rgb_order        = false; // BGR channel mapping

      cfg.readable         = false;
      cfg.dlen_16bit       = false;
      cfg.bus_shared       = true;

      _panel_instance.config(cfg);
    }

    {
      auto cfg = _light_instance.config();
      cfg.pin_bl      = 12; // LCD_BL
      cfg.invert      = false;
      cfg.freq        = 44100;
      cfg.pwm_channel = 7;

      _light_instance.config(cfg);
      _panel_instance.setLight(&_light_instance);
    }

    setPanel(&_panel_instance);
  }
};

extern LGFX_XIAO_147 lcd;
extern LGFX_Sprite   canvas;

// =============================================================================
// Non-Blocking AXS5106L I2C Capacitive Touch Driver
// =============================================================================
class SafeTouch_AXS5106L {
  static constexpr uint8_t I2C_ADDR   = 0x63;
  static constexpr uint8_t DATA_REG   = 0x01;
  static constexpr uint8_t REPORT_LEN = 14;

  bool     _lastPressed  = false;
  uint32_t _lastPollMs   = 0;
  bool     _touchPresent = false;

public:
  bool begin() {
    pinMode(TOUCH_INT_PIN, INPUT_PULLUP);
    Wire.beginTransmission(I2C_ADDR);
    _touchPresent = (Wire.endTransmission() == 0);
    return _touchPresent;
  }

  bool getTouch(uint16_t* outX, uint16_t* outY, bool flipped180) {
    if (!_touchPresent) return false;

    if (digitalRead(TOUCH_INT_PIN) != LOW && !_lastPressed) return false;

    uint32_t now = millis();
    if (now - _lastPollMs < 15) return _lastPressed;
    _lastPollMs = now;

    Wire.beginTransmission(I2C_ADDR);
    Wire.write(DATA_REG);
    if (Wire.endTransmission(true) != 0) {
      _lastPressed = false;
      return false;
    }

    if (Wire.requestFrom(I2C_ADDR, REPORT_LEN) < REPORT_LEN) {
      _lastPressed = false;
      return false;
    }

    uint8_t buf[REPORT_LEN];
    for (int i = 0; i < REPORT_LEN; i++) buf[i] = Wire.read();

    uint8_t touchNum = buf[1];
    if (touchNum == 0) {
      _lastPressed = false;
      return false;
    }

    // Native portrait coords
    uint16_t raw_x = ((uint16_t)(buf[2] & 0x0F) << 8) | buf[3];
    uint16_t raw_y = ((uint16_t)(buf[4] & 0x0F) << 8) | buf[5];

    // Map to Landscape (320 x 172)
    uint16_t land_x = raw_y;
    uint16_t land_y = (raw_x < 172) ? (171 - raw_x) : 0;

    if (flipped180) {
      land_x = (land_x < SCREEN_W) ? (SCREEN_W - 1 - land_x) : 0;
      land_y = (land_y < SCREEN_H) ? (SCREEN_H - 1 - land_y) : 0;
    }

    if (outX) *outX = constrain(land_x, (uint16_t)0, (uint16_t)(SCREEN_W - 1));
    if (outY) *outY = constrain(land_y, (uint16_t)0, (uint16_t)(SCREEN_H - 1));

    _lastPressed = true;
    return true;
  }
};

extern SafeTouch_AXS5106L touch;

// =============================================================================
// Battery Voltage ADC Helper
// =============================================================================
inline float readBatteryVoltage() {
  uint32_t sumMv = 0;
  static constexpr uint8_t SAMPLES = 10;
  for (uint8_t i = 0; i < SAMPLES; ++i) {
    sumMv += analogReadMilliVolts(BAT_ADC_PIN);
    delayMicroseconds(100);
  }
  float pinVolt = (sumMv / (float)SAMPLES) / 1000.0f;
  return pinVolt * DIVIDER_RATIO;
}

inline uint8_t batteryPercentFromVoltage(float v) {
  if (v >= 4.20f) return 100;
  if (v <= 3.30f) return 0;
  return (uint8_t)constrain((int)((v - 3.30f) / (4.20f - 3.30f) * 100.0f), 0, 100);
}
