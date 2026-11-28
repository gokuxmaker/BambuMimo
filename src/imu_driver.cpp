#include "imu_driver.h"
#include "config.h"

ImuState g_imu;

static int16_t le16(const uint8_t *p) {
  return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t be16(const uint8_t *p) {
  return (int16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static bool i2cWrite8(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

static bool i2cRead(uint8_t addr, uint8_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0)
    return false;

  size_t got = Wire.requestFrom((int)addr, (int)len);
  if (got != len)
    return false;

  for (size_t i = 0; i < len; ++i) {
    buf[i] = Wire.read();
  }
  return true;
}

static bool i2cRead8(uint8_t addr, uint8_t reg, uint8_t *val) {
  return i2cRead(addr, reg, val, 1);
}

static bool initQmi(uint8_t addr) {
  uint8_t who = 0;
  if (!i2cRead8(addr, 0x00, &who))
    return false;
  if (who == 0x00 || who == 0xFF)
    return false;

  i2cWrite8(addr, 0x02, 0x60); // CTRL1: 50Hz, Enable Accel
  i2cWrite8(addr, 0x03, 0x03); // CTRL2: 8g, 50Hz
  i2cWrite8(addr, 0x04, 0x53); // CTRL3: 512dps, 50Hz
  i2cWrite8(addr, 0x08, 0x03); // CTRL7: Enable Accel & Gyro
  delay(20);

  uint8_t data[12] = {};
  if (!i2cRead(addr, 0x35, data, sizeof(data)))
    return false;

  g_imu.type = IMU_QMI8658;
  g_imu.addr = addr;
  g_imu.ok = true;
  Serial.printf("[IMU] QMI8658 detected at 0x%02X (WHO=0x%02X)\n", addr, who);
  return true;
}

static bool initLsm(uint8_t addr) {
  uint8_t who = 0;
  if (!i2cRead8(addr, 0x0F, &who))
    return false;
  if (who != 0x69 && who != 0x6A && who != 0x6C)
    return false;

  i2cWrite8(addr, 0x10, 0x60); // CTRL1_XL: 416Hz, 2g
  i2cWrite8(addr, 0x11, 0x60); // CTRL2_G: 416Hz, 250dps
  delay(20);

  g_imu.type = IMU_LSM6;
  g_imu.addr = addr;
  g_imu.ok = true;
  Serial.printf("[IMU] LSM6 detected at 0x%02X (WHO=0x%02X)\n", addr, who);
  return true;
}

static bool initMpu6050(uint8_t addr) {
  uint8_t who = 0;
  if (!i2cRead8(addr, 0x75, &who))
    return false;
  if (who != 0x68 && who != 0x70 && who != 0x71 && who != 0x72)
    return false;

  i2cWrite8(addr, 0x6B, 0x01); // PWR_MGMT_1: Wake up, PLL with X gyro
  i2cWrite8(addr, 0x1C, 0x00); // ACCEL_CONFIG: +/- 2g
  i2cWrite8(addr, 0x1B, 0x08); // GYRO_CONFIG: +/- 500dps
  delay(20);

  g_imu.type = IMU_MPU6050;
  g_imu.addr = addr;
  g_imu.ok = true;
  Serial.printf("[IMU] MPU6050 detected at 0x%02X (WHO=0x%02X)\n", addr, who);
  return true;
}

bool initImu() {
  g_imu.type = IMU_NONE;
  g_imu.addr = 0;
  g_imu.ok = false;

  if (initQmi(0x6B) || initQmi(0x6A) || initLsm(0x6A) || initLsm(0x6B) ||
      initMpu6050(0x68) || initMpu6050(0x69)) {
    return true;
  }

  Serial.println("[IMU] Not found on I2C bus (will use simulated kinematics)");
  return false;
}

bool readImuSample() {
  if (g_imu.type == IMU_QMI8658) {
    uint8_t d[12] = {};
    if (!i2cRead(g_imu.addr, 0x35, d, sizeof(d))) {
      g_imu.ok = false;
      return false;
    }
    g_imu.ax = le16(&d[0]) / 16384.0f;
    g_imu.ay = le16(&d[2]) / 16384.0f;
    g_imu.az = le16(&d[4]) / 16384.0f;
    g_imu.gx = le16(&d[6]) / 64.0f;
    g_imu.gy = le16(&d[8]) / 64.0f;
    g_imu.gz = le16(&d[10]) / 64.0f;
    g_imu.ok = true;
    return true;
  }

  if (g_imu.type == IMU_LSM6) {
    uint8_t d[12] = {};
    if (!i2cRead(g_imu.addr, 0x22, d, sizeof(d))) {
      g_imu.ok = false;
      return false;
    }
    g_imu.gx = le16(&d[0]) * 0.00875f;
    g_imu.gy = le16(&d[2]) * 0.00875f;
    g_imu.gz = le16(&d[4]) * 0.00875f;
    g_imu.ax = le16(&d[6]) * 0.000061f;
    g_imu.ay = le16(&d[8]) * 0.000061f;
    g_imu.az = le16(&d[10]) * 0.000061f;
    g_imu.ok = true;
    return true;
  }

  if (g_imu.type == IMU_MPU6050) {
    uint8_t d[14] = {};
    if (!i2cRead(g_imu.addr, 0x3B, d, sizeof(d))) {
      g_imu.ok = false;
      return false;
    }
    g_imu.ax = be16(&d[0]) / 16384.0f;
    g_imu.ay = be16(&d[2]) / 16384.0f;
    g_imu.az = be16(&d[4]) / 16384.0f;
    g_imu.gx = be16(&d[8]) / 65.5f;
    g_imu.gy = be16(&d[10]) / 65.5f;
    g_imu.gz = be16(&d[12]) / 65.5f;
    g_imu.ok = true;
    return true;
  }

  return false;
}

const char* getImuName() {
  switch (g_imu.type) {
  case IMU_QMI8658: return "QMI8658";
  case IMU_LSM6:    return "LSM6";
  case IMU_MPU6050: return "MPU6050";
  default:          return "None (Simulated)";
  }
}

void mapImuToScreen(float& outAx, float& outAy, float& outGzRad, bool displayFlipped) {
  float sx = IMU_SWAP_XY_LANDSCAPE ? g_imu.ay : g_imu.ax;
  float sy = IMU_SWAP_XY_LANDSCAPE ? g_imu.ax : g_imu.ay;

  if (IMU_INVERT_SCREEN_X) sx = -sx;
  if (IMU_INVERT_SCREEN_Y) sy = -sy;

  if (displayFlipped) {
    sx = -sx;
    sy = -sy;
  }

  outAx = sx;
  outAy = sy;
  outGzRad = g_imu.gz * 0.01745329f;
}
