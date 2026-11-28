#pragma once
#include <Arduino.h>
#include <Wire.h>

// =============================================================================
// I2C IMU Driver for Seeed XIAO ESP32-S3 (QMI8658, LSM6DS3/LSM6DSO, MPU6050)
// =============================================================================

enum ImuType : uint8_t {
  IMU_NONE = 0,
  IMU_QMI8658,
  IMU_LSM6,
  IMU_MPU6050
};

struct ImuState {
  ImuType type = IMU_NONE;
  uint8_t addr = 0;
  bool ok = false;
  float ax = 0.0f; // Acceleration in g
  float ay = 0.0f;
  float az = 1.0f;
  float gx = 0.0f; // Angular velocity in deg/s
  float gy = 0.0f;
  float gz = 0.0f;
  uint32_t lastRetryMs = 0;
};

extern ImuState g_imu;

// Orientation settings for 1.47" Touch LCD Landscape mounting
static constexpr bool IMU_SWAP_XY_LANDSCAPE = true;
static constexpr bool IMU_INVERT_SCREEN_X   = false;
static constexpr bool IMU_INVERT_SCREEN_Y   = true;

bool initImu();
bool readImuSample();
const char* getImuName();
void mapImuToScreen(float& outAx, float& outAy, float& outGzRad, bool displayFlipped);
