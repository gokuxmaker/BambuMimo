#pragma once
#include <Arduino.h>
#include <qrcode.h>
#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LovyanGFX.hpp>

// =============================================================================
// High-Speed QR Code Generator & Renderer for LovyanGFX
// =============================================================================
inline int calculateQrVersion(size_t len) {
  if (len <= 25) return 2;  // 25x25
  if (len <= 47) return 3;  // 29x29
  if (len <= 70) return 4;  // 33x33
  return 5;                 // 37x37
}

inline void renderQrCode(LGFX_Sprite& sprite, const char* text, int x, int y, int scale = 3, int border = 2) {
  if (text == nullptr || strlen(text) == 0) return;

  size_t len = strlen(text);
  int version = calculateQrVersion(len);

  // Buffer calculation based on version
  uint8_t qrcodeData[qrcode_getBufferSize(version)];
  QRCode qrcode;
  qrcode_initText(&qrcode, qrcodeData, version, ECC_LOW, text);

  int qrSize = qrcode.size;
  int totalPixelSize = (qrSize + 2 * border) * scale;

  // Solid white quiet zone background
  sprite.fillRect(x, y, totalPixelSize, totalPixelSize, TFT_WHITE);

  // Black QR modules
  for (uint8_t r = 0; r < qrSize; r++) {
    for (uint8_t c = 0; c < qrSize; c++) {
      if (qrcode_getModule(&qrcode, c, r)) {
        sprite.fillRect(x + (c + border) * scale,
                        y + (r + border) * scale,
                        scale, scale, TFT_BLACK);
      }
    }
  }
}
