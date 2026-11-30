#include "character_renderer.h"
#include "qr_helper.h"
#include "bahnschrift_fonts.h"
#include "imu_driver.h"
#include <math.h>

// =============================================================================
// Eye Physics & Animation State
// =============================================================================
static EyeBody s_eyes[2] = {
  { LEFT_HOME_CX,  LEFT_HOME_CY,  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 26.0f, 1.90f, 0.70f, 0.0f },
  { RIGHT_HOME_CX, RIGHT_HOME_CY, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 22.5f, 1.65f, 0.64f, 0.0f }
};

static uint8_t  s_colorIndex = 0; // Pure White default
static bool     s_manualMoodActive = false;
static PrinterMood s_manualMood = PrinterMood::IDLE;

// Gyro & Physics Filter States
static float s_fastLpfX   = 0.0f;
static float s_fastLpfY   = 0.0f;
static float s_slowBaseX  = 0.0f;
static float s_slowBaseY  = 0.0f;
static float s_prevRawAx  = 0.0f;
static float s_prevRawAy  = 0.0f;
static float s_prevOmegaZ = 0.0f;
static bool  s_motionInit = false;
static float s_shakeLevel = 0.0f;
static float s_squintTimer = 0.0f;

// Blinking State Machine
static float    s_globalBlink = 0.0f;
static bool     s_isBlinking  = false;
static uint32_t s_blinkStartMs = 0;
static uint32_t s_nextBlinkMs  = 3200;

// Toolhead Tracking Phase
static float s_toolheadPhase = 0.0f;
static float s_gearAngle     = 0.0f;
static float s_animPhase     = 0.0f;

// Bambu Green & Dark OLED Palette
static constexpr uint16_t COLOR_BG_BLACK     = 0x0000; // Pitch Black
static constexpr uint16_t COLOR_CARD_BG      = 0x0841; // Deep Obsidian Slate (#0A1014)
static constexpr uint16_t COLOR_CARD_BORDER  = 0x0AE2; // Dark Emerald Outline (#005C28)
static constexpr uint16_t COLOR_BAMBU_GREEN  = 0x07E0; // Vibrant Bambu Neon Green (#00F060)
static constexpr uint16_t COLOR_TEXT_WHITE   = 0xFFFF; // Pure Crisp White
static constexpr uint16_t COLOR_TEXT_MINT    = 0xAFDE; // High-Contrast Mint (#5CFDB0)
static constexpr uint16_t COLOR_AMBER_TEMP   = 0xFD20; // Warm Amber for Nozzle (#FFAA00)
static constexpr uint16_t COLOR_CYAN_TEMP    = 0x07FF; // Cyan for Bed & Cloud (#00F0FF)
static constexpr uint16_t COLOR_RED_ALERT    = 0xF800; // Bright Alert Red

static void drawPageDots(uint8_t activePage) {
  // Page dots removed per user request for pure clean display
  (void)activePage;
}

void initCharacterRenderer() {
  s_eyes[0].homeCx = LEFT_HOME_CX;
  s_eyes[0].homeCy = LEFT_HOME_CY;
  s_eyes[0].ox = 0.0f;
  s_eyes[0].oy = 0.0f;
  s_eyes[0].vx = 0.0f;
  s_eyes[0].vy = 0.0f;

  s_eyes[1].homeCx = RIGHT_HOME_CX;
  s_eyes[1].homeCy = RIGHT_HOME_CY;
  s_eyes[1].ox = 0.0f;
  s_eyes[1].oy = 0.0f;
  s_eyes[1].vx = 0.0f;
  s_eyes[1].vy = 0.0f;

  s_nextBlinkMs = millis() + 3000;
  s_colorIndex = 0;
  initImu();
}

void setCharacterColor(uint8_t idx) {
  if (idx < (sizeof(kEyeColors) / sizeof(kEyeColors[0]))) {
    s_colorIndex = idx;
  }
}

void setCharacterMoodOverride(PrinterMood mood, bool active) {
  s_manualMood = mood;
  s_manualMoodActive = active;
}

void triggerTouchWink(int touchX) {
  if (touchX < SCREEN_W / 2) {
    s_eyes[0].winkTimer = 0.38f;
    s_eyes[0].squashVel += 4.5f;
  } else {
    s_eyes[1].winkTimer = 0.38f;
    s_eyes[1].squashVel += 4.5f;
  }
}

void kickCharacterEyes(float minSpeed, float maxSpeed) {
  for (int i = 0; i < 2; ++i) {
    float dir = (random(0, 2) == 0) ? -1.0f : 1.0f;
    float spd = random((int)minSpeed, (int)maxSpeed);
    s_eyes[i].vx += dir * spd;
    s_eyes[i].vy = 0.0f;
    s_eyes[i].squashVel += (i == 0 ? 3.2f : -2.8f);
  }
}

// =============================================================================
// Gyro Physics & Natural Animation Engine
// =============================================================================
void updateCharacterPhysics(float dt, bool displayFlipped) {
  // Clamp dt strictly so physics can never explode on latency spikes
  dt = constrain(dt, 0.005f, 0.025f);
  uint32_t now = millis();

  bool gotImu = false;
  if (g_imu.type != IMU_NONE) {
    gotImu = readImuSample();
  }
  if (!gotImu && (now - g_imu.lastRetryMs >= 2000)) {
    g_imu.lastRetryMs = now;
    initImu();
    if (g_imu.ok) gotImu = readImuSample();
  }

  float rawAx = 0.0f;
  float rawAy = 0.0f;
  float omegaZ = 0.0f;
  float gyroMagDps = 0.0f;

  if (gotImu) {
    mapImuToScreen(rawAx, rawAy, omegaZ, displayFlipped);
    gyroMagDps = sqrtf(g_imu.gx * g_imu.gx + g_imu.gy * g_imu.gy + g_imu.gz * g_imu.gz);

    if (!s_motionInit) {
      s_fastLpfX  = rawAx;
      s_fastLpfY  = rawAy;
      s_slowBaseX = rawAx;
      s_slowBaseY = rawAy;
      s_prevRawAx = rawAx;
      s_prevRawAy = rawAy;
      s_motionInit = true;
    } else {
      float fastAlpha = 1.0f - expf(-4.0f * dt);  // ~250ms catches wrist tilts & jolts
      float slowAlpha = 1.0f - expf(-0.45f * dt); // ~2.2s posture adaptation
      s_fastLpfX  += (rawAx - s_fastLpfX)  * fastAlpha;
      s_fastLpfY  += (rawAy - s_fastLpfY)  * fastAlpha;
      s_slowBaseX += (rawAx - s_slowBaseX) * slowAlpha;
      s_slowBaseY += (rawAy - s_slowBaseY) * slowAlpha;
    }

    float totalG = sqrtf(g_imu.ax * g_imu.ax + g_imu.ay * g_imu.ay + g_imu.az * g_imu.az);
    float dynShake = fabsf(totalG - 1.0f);
    float spinRate = fabsf(omegaZ);

    float instantExcite = constrain((dynShake - 0.16f) * 1.6f + (gyroMagDps - 45.0f) * 0.0045f + (spinRate - 1.2f) * 0.25f, 0.0f, 1.0f);
    if (instantExcite > s_shakeLevel) {
      s_shakeLevel = s_shakeLevel * 0.30f + instantExcite * 0.70f;
    } else {
      s_shakeLevel *= expf(-2.6f * dt);
    }
  } else {
    // Graceful figure-8 drift if IMU is absent
    float t = now * 0.001f;
    rawAx = s_fastLpfX = 0.50f * sinf(t * 1.4f);
    rawAy = s_fastLpfY = 0.35f * cosf(t * 0.95f);
    s_prevRawAx = rawAx;
    s_prevRawAy = rawAy;
    s_shakeLevel *= expf(-3.0f * dt);
  }

  // Tilt, jolt, and derivative lead calculations
  float tiltX = rawAx - 0.35f * s_slowBaseX;
  float tiltY = rawAy - 0.70f * s_slowBaseY;
  if (fabsf(tiltX) < 0.025f) tiltX = 0.0f;
  if (fabsf(tiltY) < 0.025f) tiltY = 0.0f;

  float joltX = rawAx - s_fastLpfX;
  float joltY = rawAy - s_fastLpfY;
  if (fabsf(joltX) < 0.022f) joltX = 0.0f;
  if (fabsf(joltY) < 0.022f) joltY = 0.0f;

  float rawDax = constrain((rawAx - s_prevRawAx) / dt, -20.0f, 20.0f);
  float rawDay = constrain((rawAy - s_prevRawAy) / dt, -20.0f, 20.0f);
  s_prevRawAx = rawAx;
  s_prevRawAy = rawAy;
  if (fabsf(rawDax) < 0.20f) rawDax = 0.0f;
  if (fabsf(rawDay) < 0.20f) rawDay = 0.0f;

  static float s_dAx = 0.0f;
  static float s_dAy = 0.0f;
  s_dAx += (rawDax - s_dAx) * 0.45f;
  s_dAy += (rawDay - s_dAy) * 0.45f;

  float dOmega = constrain((omegaZ - s_prevOmegaZ) / dt, -60.0f, 60.0f);
  s_prevOmegaZ = omegaZ;

  // Sensitivity gains (tilting sweeps eyes across screen)
  static constexpr float TILT_ACCEL_GAIN  = 2600.0f;
  static constexpr float JOLT_ACCEL_GAIN  = 6200.0f;
  static constexpr float DERIV_ACCEL_GAIN = 520.0f;

  for (int i = 0; i < 2; ++i) {
    EyeBody &e = s_eyes[i];

    if (e.winkTimer > 0.0f) {
      e.winkTimer = max(0.0f, e.winkTimer - dt);
    }

    float sideSign = (i == 0) ? -1.0f : 1.0f;
    float spinForceX = sideSign * (omegaZ * omegaZ * 34.0f);
    float spinForceY = sideSign * (dOmega * 64.0f);

    float wiggleX = 0.0f;
    float wiggleY = 0.0f;
    if (gyroMagDps > 55.0f) {
      float wiggleAmt = min(900.0f, (gyroMagDps - 55.0f) * 3.8f);
      float phase = now * 0.022f + i * 2.1f;
      wiggleX = cosf(phase) * wiggleAmt;
      wiggleY = sinf(phase * 1.3f) * wiggleAmt;
    }

    // Horizontal physics acceleration: tilt + dynamic jolt + derivative lead + spin + wiggle - return spring
    float ax = tiltX * TILT_ACCEL_GAIN + joltX * JOLT_ACCEL_GAIN + s_dAx * DERIV_ACCEL_GAIN + spinForceX + wiggleX - e.stiffness * e.ox;

    e.vx += ax * dt;
    float decay = expf(-e.damping * dt);
    e.vx *= decay;
    e.ox += e.vx * dt;

    // Keep Y strictly centered: zero vertical drift or movement
    e.vy = 0.0f;
    e.oy = 0.0f;

    // Juicy squash & stretch dynamics (reacts to horizontal motion, wall bounce, and tap wink)
    float targetSquash = constrain(fabsf(e.vx) * 0.00030f - fabsf(ax) * 0.00003f, -0.22f, 0.20f);
    e.squashVel += (150.0f * (targetSquash - e.squash) - 9.5f * e.squashVel) * dt;
    e.squash = constrain(e.squash + e.squashVel * dt, -0.26f, 0.24f);

    // Screen bounds on X-axis (side to side)
    float halfW = EYE_W * 0.5f;
    float minCx = SCREEN_PAD + halfW;
    float maxCx = SCREEN_W - SCREEN_PAD - halfW;

    float cx = e.homeCx + e.ox;

    if (cx < minCx) {
      e.ox = minCx - e.homeCx;
      if (e.vx < 0.0f) {
        e.squashVel += min(4.5f, fabsf(e.vx) * 0.012f);
        e.vx = -e.vx * e.restitution;
      }
    } else if (cx > maxCx) {
      e.ox = maxCx - e.homeCx;
      if (e.vx > 0.0f) {
        e.squashVel += min(4.5f, fabsf(e.vx) * 0.012f);
        e.vx = -e.vx * e.restitution;
      }
    }
  }

  // Prevent eye collision in center
  float leftRightEdge = (s_eyes[0].homeCx + s_eyes[0].ox) + EYE_W * 0.5f;
  float rightLeftEdge = (s_eyes[1].homeCx + s_eyes[1].ox) - EYE_W * 0.5f;
  float overlap = (leftRightEdge + MIN_EYE_GAP) - rightLeftEdge;
  if (overlap > 0.0f) {
    s_eyes[0].ox -= overlap * 0.5f;
    s_eyes[1].ox += overlap * 0.5f;
    if (s_eyes[0].vx > s_eyes[1].vx) {
      float avgVx = (s_eyes[0].vx + s_eyes[1].vx) * 0.5f;
      s_eyes[0].vx = avgVx - 20.0f;
      s_eyes[1].vx = avgVx + 20.0f;
    }
  }

  // Natural Blinking
  if (!s_isBlinking && now >= s_nextBlinkMs) {
    s_isBlinking = true;
    s_blinkStartMs = now;
  }
  if (s_isBlinking) {
    uint32_t elapsed = now - s_blinkStartMs;
    static constexpr uint32_t CLOSE_MS = 75;
    static constexpr uint32_t HOLD_MS  = 30;
    static constexpr uint32_t OPEN_MS  = 95;
    if (elapsed < CLOSE_MS) {
      s_globalBlink = elapsed / (float)CLOSE_MS;
    } else if (elapsed < CLOSE_MS + HOLD_MS) {
      s_globalBlink = 1.0f;
    } else if (elapsed < CLOSE_MS + HOLD_MS + OPEN_MS) {
      s_globalBlink = 1.0f - (elapsed - CLOSE_MS - HOLD_MS) / (float)OPEN_MS;
    } else {
      s_globalBlink = 0.0f;
      s_isBlinking = false;
      s_nextBlinkMs = now + (uint32_t)random(2800, 6200);
    }
  }

  // Dynamic gear turning and state animation phase
  BambuTelemetry curTelem;
  portENTER_CRITICAL(&g_telemetryMux);
  curTelem = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  PrinterMood curMood = s_manualMoodActive ? s_manualMood : curTelem.mood;
  float gearSpeed = 0.0f;
  if (curMood == PrinterMood::PRINTING) {
    gearSpeed = (curTelem.speedLevel == 4 ? 8.0f : (curTelem.speedLevel == 3 ? 4.5f : (curTelem.speedLevel == 1 ? 1.2f : 2.5f)));
  } else if (curTelem.stageId == 8 || curTelem.stageId == 19) {
    gearSpeed = 3.5f;
  } else if (curMood == PrinterMood::IDLE) {
    gearSpeed = 0.5f; // Gentle ambient rotation
  }
  s_gearAngle += gearSpeed * dt;
  if (s_gearAngle > 6.2831853f) s_gearAngle -= 6.2831853f;

  s_animPhase += 2.8f * dt;
  if (s_animPhase > 6.2831853f) s_animPhase -= 6.2831853f;
}

// Mini eye helper for avatar icons
static void drawMiniEye(int cx, int cy, int w, int h, int r, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  int x = cx - (w / 2);
  int y = cy - (h / 2);
  r = constrain(r, 0, min(w, h) / 2);
  canvas.fillSmoothRoundRect(x, y, w, h, r, color);
}

// Draw variable-sized solid eye with squash and blink support
static void drawCustomSolidEye(float cx, float cy, float w, float h, float r, float squash, float blinkAmt, uint16_t color) {
  float stretchY = 1.0f + squash;
  float stretchX = 1.0f / sqrtf(max(0.40f, stretchY));
  float lidOpen = constrain(1.0f - blinkAmt, 0.0f, 1.0f);

  int32_t drawW = constrain((int32_t)lroundf(w * stretchX), (int32_t)14, (int32_t)120);
  int32_t drawH = constrain((int32_t)lroundf(h * stretchY * lidOpen), (int32_t)2, (int32_t)142);
  int32_t drawR = min((int32_t)r, min(drawW, drawH) / 2);

  int32_t drawX = (int32_t)lroundf(cx - drawW * 0.5f);
  int32_t drawY = (int32_t)lroundf(cy - drawH * 0.5f);

  if (drawH <= 3) {
    canvas.fillRoundRect(drawX, drawY, drawW, max((int32_t)2, drawH), 1, color);
  } else {
    canvas.fillSmoothRoundRect(drawX, drawY, drawW, drawH, drawR, color);
  }
}

// Draw pure solid rounded rectangle eye with subpixel antialiasing
static void drawSolidEye(float cx, float cy, float squash, float blinkAmt, uint16_t color) {
  drawCustomSolidEye(cx, cy, EYE_W, EYE_H, EYE_R, squash, blinkAmt, color);
}

// Draw happy curved celebration eyes (^ ^) with antialiased wide line segments
static void drawHappyEye(int cx, int cy, int w, int h, uint16_t color) {
  int halfW = w / 2;
  int baseY = cy + h / 4;
  int peakY = cy - h / 3;

  int prevX = -halfW;
  float norm0 = (float)prevX / (float)halfW;
  int prevY = baseY - (int)((1.0f - norm0 * norm0) * (baseY - peakY));

  for (int x = -halfW + 4; x <= halfW; x += 4) {
    float norm = (float)x / (float)halfW;
    int curY = baseY - (int)((1.0f - norm * norm) * (baseY - peakY));
    canvas.drawWideLine(cx + prevX, prevY, cx + x, curY, 3.5f, color);
    prevX = x;
    prevY = curY;
  }
}

// Draw distressed squinting > < alert eyes with antialiased wide lines
static void drawSquintEye(int cx, int cy, int size, bool isLeft, uint16_t color) {
  int halfS = size / 2;
  if (isLeft) {
    // '>' shape
    canvas.drawWideLine(cx - halfS, cy - halfS, cx + halfS, cy, 3.5f, color);
    canvas.drawWideLine(cx + halfS, cy, cx - halfS, cy + halfS, 3.5f, color);
  } else {
    // '<' shape
    canvas.drawWideLine(cx + halfS, cy - halfS, cx - halfS, cy, 3.5f, color);
    canvas.drawWideLine(cx - halfS, cy, cx + halfS, cy + halfS, 3.5f, color);
  }
}

// Draw rotating mechanical gear with involute-style teeth and axle spokes
static void drawGear(float cx, float cy, float rOut, float rIn, int teeth, float angleRad, uint16_t colGear, uint16_t colHole) {
  int totalSteps = teeth * 4;
  float stepAngle = 6.2831853f / totalSteps;

  canvas.fillCircle((int)cx, (int)cy, (int)rIn, colGear);

  for (int t = 0; t < teeth; t++) {
    float a0 = angleRad + (t * 4) * stepAngle;
    float a1 = angleRad + (t * 4 + 1) * stepAngle;

    int xIn0  = (int)(cx + rIn  * cosf(a0));
    int yIn0  = (int)(cy + rIn  * sinf(a0));
    int xOut0 = (int)(cx + rOut * cosf(a0));
    int yOut0 = (int)(cy + rOut * sinf(a0));
    int xOut1 = (int)(cx + rOut * cosf(a1));
    int yOut1 = (int)(cy + rOut * sinf(a1));
    int xIn1  = (int)(cx + rIn  * cosf(a1));
    int yIn1  = (int)(cy + rIn  * sinf(a1));

    canvas.fillTriangle(xIn0, yIn0, xOut0, yOut0, xOut1, yOut1, colGear);
    canvas.fillTriangle(xIn0, yIn0, xOut1, yOut1, xIn1, yIn1, colGear);
  }

  int holeR = max(3, (int)(rIn * 0.35f));
  canvas.fillCircle((int)cx, (int)cy, holeR, colHole);
  canvas.drawCircle((int)cx, (int)cy, holeR, 0x2104);

  // 4 mechanical spokes
  for (int k = 0; k < 4; k++) {
    float sa = angleRad + k * 1.5707963f;
    int sx0 = (int)(cx + (float)holeR * cosf(sa));
    int sy0 = (int)(cy + (float)holeR * sinf(sa));
    int sx1 = (int)(cx + (rIn - 2.0f) * cosf(sa));
    int sy1 = (int)(cy + (rIn - 2.0f) * sinf(sa));
    canvas.drawLine(sx0, sy0, sx1, sy1, colHole);
  }
}

// =============================================================================
// Page 0: Pure Character View (ONLY EYES ON FIRST PAGE)
// =============================================================================
void renderCharacterView() {
  canvas.fillScreen(COLOR_BG_BLACK);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  PrinterMood effectiveMood = s_manualMoodActive ? s_manualMood : cur.mood;

  // Stop the finish celebration look (^ ^) after 10 seconds of finishing the print
  static bool s_eyeInFinish = false;
  static uint32_t s_eyeFinishStartMs = 0;

  if (effectiveMood == PrinterMood::FINISH) {
    if (!s_eyeInFinish) {
      s_eyeInFinish = true;
      s_eyeFinishStartMs = millis();
    }
    if (millis() - s_eyeFinishStartMs > 10000) {
      effectiveMood = PrinterMood::IDLE;
    }
  } else {
    s_eyeInFinish = false;
    s_eyeFinishStartMs = 0;
  }

  // Auto Bed Leveling dynamic animation on Avatar screen during bed probing
  if (cur.stageId == 1 || (cur.stageDesc[0] != '\0' && strstr(cur.stageDesc, "Leveling") != nullptr)) {
    renderBedLevelingView();
    return;
  }

  // Toolhead motion lead while 3D printing (horizontal tracking only)
  float toolheadGazeX = 0.0f;
  if (effectiveMood == PrinterMood::PRINTING) {
    float speedMult = (cur.speedLevel == 4) ? 3.5f : (cur.speedLevel == 3 ? 2.5f : 1.5f);
    s_toolheadPhase += 0.05f * speedMult;
    if (s_toolheadPhase > 6.28318f) s_toolheadPhase -= 6.28318f;
    toolheadGazeX = sinf(s_toolheadPhase) * 14.0f;
  }

  uint16_t eyeColor = kEyeColors[s_colorIndex].color;
  if (effectiveMood == PrinterMood::ERROR) eyeColor = COLOR_RED_ALERT;
  else if (effectiveMood == PrinterMood::PAUSED) eyeColor = COLOR_AMBER_TEMP;

  for (int i = 0; i < 2; ++i) {
    const EyeBody &e = s_eyes[i];

    float blinkAmt = s_globalBlink;
    if (e.winkTimer > 0.0f) {
      blinkAmt = max(blinkAmt, 0.95f);
    }

    float cx = e.homeCx + e.ox + toolheadGazeX;
    float cy = e.homeCy; // ALWAYS strictly centered vertically!

    if (effectiveMood == PrinterMood::FINISH) {
      drawHappyEye((int)lroundf(cx), (int)lroundf(cy), EYE_W, EYE_H, eyeColor);
    } else if (effectiveMood == PrinterMood::ERROR) {
      drawSquintEye((int)lroundf(cx), (int)lroundf(cy), 54, (i == 0), eyeColor);
    } else {
      drawSolidEye(cx, cy, e.squash, blinkAmt, eyeColor);
    }
  }

  // Pure clean display - only eyes on first page!
}

// =============================================================================
// Page 1: Hero Print Progress (Matches Reference - Massive Centered 168pt Digits)
// =============================================================================
void renderProgressHeroView() {
  canvas.fillScreen(COLOR_BG_BLACK);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  // Subtle page navigation dots in upper right
  drawPageDots(1);

  // Massive Hero Digits (168pt Bahnschrift, pure centered - 72% screen height!)
  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_168);

  uint16_t numColor = COLOR_TEXT_WHITE;
  if (cur.mood == PrinterMood::ERROR) {
    numColor = COLOR_RED_ALERT;
  } else if (cur.mood == PrinterMood::PAUSED) {
    numColor = COLOR_AMBER_TEMP;
  }

  canvas.setTextColor(numColor, COLOR_BG_BLACK);
  canvas.drawString(String(cur.percent), 160, 86);
  canvas.unloadFont();

  // Small, dim "%" sign in the bottom-right corner
  canvas.loadFont(bahnschrift_18);
  canvas.setTextDatum(lgfx::bottom_right);
  canvas.setTextColor(0x4208, COLOR_BG_BLACK);
  canvas.drawString("%", SCREEN_W - 10, SCREEN_H - 10);
  canvas.unloadFont();

  // Bottom Sleek Progress Bar (3px high at bottom edge)
  int progW = constrain((int)(SCREEN_W * (cur.percent / 100.0f)), 0, SCREEN_W);
  if (progW > 0) {
    canvas.fillRect(0, SCREEN_H - 3, progW, 3, COLOR_BAMBU_GREEN);
  }
}

// =============================================================================
// Page 2: Thermals & Environmental Gauges (84pt Hero Temperature Digits)
// =============================================================================
void renderTemperatureView() {
  canvas.fillScreen(COLOR_BG_BLACK);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  // Subtle vertical divider between Nozzle and Bed
  canvas.drawFastVLine(160, 14, 144, 0x18E3);

  // --- Left Column: Nozzle Temp ---
  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_AMBER_TEMP, COLOR_BG_BLACK);
  canvas.drawString("NOZZLE", 80, 22);

  // Big 84pt Nozzle Reading (pure bold raw number)
  canvas.loadFont(bahnschrift_84);
  canvas.setTextColor(COLOR_TEXT_WHITE, COLOR_BG_BLACK);
  String nozStr = String((int)cur.nozzleTemp);
  canvas.drawString(nozStr, 80, 78);

  // Target temp (24pt)
  canvas.loadFont(bahnschrift_24);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_BG_BLACK);
  String nozTgt = "/ " + String((int)cur.nozzleTarget) + "\u00B0C";
  canvas.drawString(nozTgt, 80, 136);

  // --- Right Column: Bed Temp ---
  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_CYAN_TEMP, COLOR_BG_BLACK);
  canvas.drawString("BED", 240, 22);

  // Big 84pt Bed Reading (pure bold raw number)
  canvas.loadFont(bahnschrift_84);
  canvas.setTextColor(COLOR_TEXT_WHITE, COLOR_BG_BLACK);
  String bedStr = String((int)cur.bedTemp);
  canvas.drawString(bedStr, 240, 78);

  // Target temp (24pt)
  canvas.loadFont(bahnschrift_24);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_BG_BLACK);
  String bedTgt = "/ " + String((int)cur.bedTarget) + "\u00B0C";
  canvas.drawString(bedTgt, 240, 136);

  canvas.unloadFont();
}

// =============================================================================
// Page 3: Print Job & Remaining Time (68pt Hero Time)
// =============================================================================
void renderPrintJobView() {
  canvas.fillScreen(COLOR_BG_BLACK);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  drawPageDots(3);

  // Top Label (18pt)
  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_BG_BLACK);
  canvas.drawString("TIME REMAINING", 160, 18);

  // Big 68pt Remaining Time
  canvas.loadFont(bahnschrift_68);
  canvas.setTextColor(COLOR_TEXT_WHITE, COLOR_BG_BLACK);
  int hrs = cur.remainingMin / 60;
  int mins = cur.remainingMin % 60;
  String timeStr;
  if (cur.remainingMin <= 0 && cur.mood != PrinterMood::PRINTING) {
    timeStr = "--";
  } else if (hrs > 0) {
    timeStr = String(hrs) + "h " + String(mins) + "m";
  } else {
    timeStr = String(mins) + "m";
  }
  canvas.drawString(timeStr, 160, 66);

  // Layer Progress (24pt)
  canvas.loadFont(bahnschrift_24);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_BG_BLACK);
  String lyrStr = "LAYER " + String(cur.currentLayer) + " / " + String(cur.totalLayers);
  canvas.drawString(lyrStr, 160, 114);

  // File Name (18pt)
  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(0x9CF3, COLOR_BG_BLACK);
  String fName = (strlen(cur.fileName) > 0) ? String(cur.fileName) : "Idle / Standby";
  if (fName.length() > 28) {
    fName = fName.substring(0, 25) + "...";
  }
  canvas.drawString(fName, 160, 150);

  canvas.unloadFont();
}

// =============================================================================
// Page 4: Bed Leveling Live Animation (3D Perspective Bed Wireframe Grid)
// =============================================================================
void renderBedLevelingView() {
  canvas.fillScreen(COLOR_BG_BLACK);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  // Top Title: Clean "AUTO BED LEVELING" (No LiDAR / Micro-LiDAR)
  canvas.setTextDatum(lgfx::top_center);
  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_BG_BLACK);
  canvas.drawString("AUTO BED LEVELING", 160, 10);

  // 3D Perspective Bed Wireframe Grid
  for (int i = 0; i < 6; i++) {
    int y = 52 + i * 16;
    int xPad = 28 + i * 13;
    canvas.drawLine(xPad, y, SCREEN_W - xPad, y, 0x1B06);
  }
  for (int j = 0; j < 7; j++) {
    int xTop = 52 + j * 36;
    int xBot = 28 + j * 44;
    canvas.drawLine(xTop, 52, xBot, 132, 0x1B06);
  }

  // Moving Bed Leveling Scanline
  float scanRatio = 0.5f + 0.5f * sinf(s_animPhase * 1.5f);
  int scanY = 52 + (int)(scanRatio * 80.0f);
  int xLeft = 28 + (int)(scanRatio * 65.0f);
  int xRight = SCREEN_W - xLeft;

  // Toolhead Carriage & Probe Sensor at Top
  canvas.fillRoundRect(142, 28, 36, 12, 3, COLOR_CARD_BG);
  canvas.drawRoundRect(142, 28, 36, 12, 3, COLOR_BAMBU_GREEN);
  // Sensor probe pin / contact beam down to bed
  canvas.drawLine(160, 40, 160, scanY, COLOR_CYAN_TEMP);
  canvas.fillCircle(160, scanY, 3, COLOR_BAMBU_GREEN);

  canvas.drawFastHLine(xLeft, scanY, xRight - xLeft, COLOR_BAMBU_GREEN);
  canvas.drawFastHLine(xLeft + 4, scanY - 1, xRight - xLeft - 8, COLOR_CYAN_TEMP);

  // Probed Bed Matrix Contact Points (4x3 matrix)
  for (int py = 0; py < 3; py++) {
    for (int px = 0; px < 4; px++) {
      int dotX = 68 + px * 62;
      int dotY = 66 + py * 26;
      if (abs(scanY - dotY) < 10) {
        canvas.fillCircle(dotX, dotY, 4, COLOR_BAMBU_GREEN);
        canvas.drawCircle(dotX, dotY, 7, COLOR_CYAN_TEMP);
      } else if (scanY > dotY) {
        canvas.fillCircle(dotX, dotY, 3, COLOR_BAMBU_GREEN);
      } else {
        canvas.fillCircle(dotX, dotY, 2, 0x2A69);
      }
    }
  }

  // Bottom Status Text: "BED MESH CALIBRATION"
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_BG_BLACK);
  canvas.drawString("BED MESH CALIBRATION", 160, 146);

  canvas.unloadFont();
}

void renderMechanicalLiveView() {
  renderBedLevelingView();
}

// =============================================================================
// Page 5: Diagnostics & Permanent IP QR Code View (Bambu Green & Dark Theme)
// =============================================================================
void renderNetworkView(const char* ipStr, const char* ssidStr, int rssi) {
  canvas.fillScreen(COLOR_BG_BLACK);

  // Left side: Clean QR Code (no green box)
  String dashUrl = "http://" + String(ipStr) + "/";
  renderQrCode(canvas, dashUrl.c_str(), 10, 16, 4, 2);

  // Right side: Diagnostics Card
  canvas.fillRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BG);
  canvas.drawRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BORDER);

  canvas.setTextDatum(lgfx::top_left);
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_CARD_BG);
  canvas.drawString("WEB DASHBOARD IP", 156, 18);

  // Page Indicator (Page 4)
  drawPageDots(4);

  // Big 24pt IP Address
  canvas.loadFont(bahnschrift_24);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_CARD_BG);
  canvas.drawString(ipStr, 156, 32);

  int y = 56;
  int dy = 16;
  canvas.loadFont(bahnschrift_14);

  auto drawRow = [&](const char* lbl, const String& val, uint16_t col = COLOR_TEXT_WHITE) {
    canvas.setTextDatum(lgfx::top_left);
    canvas.setTextColor(COLOR_TEXT_MINT, COLOR_CARD_BG);
    canvas.drawString(lbl, 156, y);
    canvas.setTextDatum(lgfx::top_right);
    canvas.setTextColor(col, COLOR_CARD_BG);
    canvas.drawString(val, 304, y);
    y += dy;
  };

  drawRow("Wi-Fi:", ssidStr, COLOR_TEXT_WHITE);
  drawRow("Signal:", String(rssi) + " dBm", COLOR_BAMBU_GREEN);

  BambuTelemetry cur;
  portENTER_CRITICAL(&g_telemetryMux);
  cur = g_telemetry;
  portEXIT_CRITICAL(&g_telemetryMux);

  String modeStr = cur.isCloudMode ? "Cloud MQTT" : "Local LAN";
  drawRow("Mode:", modeStr, COLOR_CYAN_TEMP);
  drawRow("Status:", (cur.mqttConnected ? "Online" : cur.connStatusMsg), (cur.mqttConnected ? COLOR_BAMBU_GREEN : COLOR_RED_ALERT));
  drawRow("IMU:", getImuName(), COLOR_BAMBU_GREEN);
  canvas.unloadFont();
}

// =============================================================================
// Setup & Splash Screens
// =============================================================================
void renderSetupScreen(const char* apSsid, const char* url) {
  canvas.fillScreen(COLOR_BG_BLACK);

  renderQrCode(canvas, url, 10, 16, 4, 2);

  canvas.fillRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BG);
  canvas.drawRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BORDER);

  canvas.fillRoundRect(154, 20, 152, 22, 4, COLOR_BAMBU_GREEN);
  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(TFT_BLACK, COLOR_BAMBU_GREEN);
  canvas.drawString("WI-FI SETUP ACCESS POINT", 230, 31);

  canvas.setTextDatum(lgfx::top_left);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_CARD_BG);
  canvas.drawString("1. Connect Wi-Fi:", 156, 48);

  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_CARD_BG);
  canvas.drawString(apSsid, 156, 62);

  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_CARD_BG);
  canvas.drawString("2. Open Browser:", 156, 86);

  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_TEXT_WHITE, COLOR_CARD_BG);
  canvas.drawString("192.168.4.1", 156, 100);

  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_CARD_BG);
  canvas.drawString("Scan QR to configure", 230, 138);
  canvas.unloadFont();
}

void renderConnectedSplash(const char* ipStr) {
  canvas.fillScreen(COLOR_BG_BLACK);

  String fullUrl = "http://" + String(ipStr) + "/";
  renderQrCode(canvas, fullUrl.c_str(), 10, 16, 4, 2);

  canvas.fillRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BG);
  canvas.drawRoundRect(148, 14, 164, 144, 8, COLOR_CARD_BORDER);

  canvas.fillRoundRect(154, 20, 152, 22, 4, COLOR_BAMBU_GREEN);
  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(TFT_BLACK, COLOR_BAMBU_GREEN);
  canvas.drawString("WI-FI CONNECTED", 230, 31);

  canvas.setTextDatum(lgfx::top_left);
  canvas.setTextColor(COLOR_TEXT_MINT, COLOR_CARD_BG);
  canvas.drawString("Web Dashboard IP:", 156, 52);

  canvas.loadFont(bahnschrift_18);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_CARD_BG);
  canvas.drawString(ipStr, 156, 68);

  canvas.setTextDatum(lgfx::middle_center);
  canvas.loadFont(bahnschrift_14);
  canvas.setTextColor(COLOR_TEXT_WHITE, COLOR_CARD_BG);
  canvas.drawString("Dashboard is LIVE", 230, 110);
  canvas.setTextColor(COLOR_BAMBU_GREEN, COLOR_CARD_BG);
  canvas.drawString("Scan QR code to open", 230, 132);
  canvas.unloadFont();
}

// =============================================================================
// Mimo Simple Name Renderer with Smooth Fading
// =============================================================================
static void drawMimoNameFaded(float alpha) {
  if (alpha <= 0.005f) return;
  uint8_t v = (uint8_t)(constrain(alpha, 0.0f, 1.0f) * 255.0f);
  uint16_t textCol = canvas.color565(v, v, v);

  canvas.loadFont(bahnschrift_36);
  canvas.setTextSize(1.5f);
  canvas.setTextDatum(lgfx::middle_center);
  canvas.setTextColor(textCol, COLOR_BG_BLACK);
  canvas.drawString("mimo", SCREEN_W / 2, SCREEN_H / 2);
  canvas.setTextSize(1.0f);
  canvas.unloadFont();
}

// =============================================================================
// Mimo Boot Animation: Simple "mimo" Name -> Smooth Transition to Eyes -> Only Eyes
// =============================================================================
void playStartupAnimation() {
  uint32_t startMs = millis();
  uint16_t eyeColor = kEyeColors[s_colorIndex].color;
  constexpr uint32_t DURATION_MS = 2800; // 2.8s total duration

  while (millis() - startMs < DURATION_MS) {
    uint32_t elapsed = millis() - startMs;
    float t = elapsed / 1000.0f;

    // Quick skip if screen touched or button pressed
    uint16_t tx, ty;
    if (touch.getTouch(&tx, &ty, false) || digitalRead(BTN_1_PIN) == LOW || digitalRead(BTN_BOOT_PIN) == LOW) {
      break;
    }

    canvas.fillScreen(COLOR_BG_BLACK);

    // Calculate "mimo" text brightness / alpha
    float nameAlpha = 0.0f;
    if (t < 0.35f) {
      // 1. Soft fade-in of "mimo"
      float inP = constrain(t / 0.35f, 0.0f, 1.0f);
      nameAlpha = sinf(inP * 1.570796f);
    } else if (t < 1.25f) {
      // 2. Pure "mimo" held crisp and centered (ONLY NAME, NO STATUS)
      nameAlpha = 1.0f;
    } else if (t < 1.75f) {
      // 3. Smooth transition: "mimo" fades out as eye slits emerge
      nameAlpha = constrain(1.0f - (t - 1.25f) / 0.50f, 0.0f, 1.0f);
    }

    // Draw "mimo" name if visible
    if (nameAlpha > 0.005f) {
      drawMimoNameFaded(nameAlpha);
    }

    // Emerging eyes during & after transition
    if (t >= 1.25f && t < 1.75f) {
      // Eye slits emerge at home coordinates (74, 86) and (246, 86) as logo fades
      float p = constrain((t - 1.25f) / 0.50f, 0.0f, 1.0f);
      float eyeW = 40.0f + 36.0f * p;
      float eyeH = 2.0f + 5.0f * p;
      drawCustomSolidEye(LEFT_HOME_CX,  LEFT_HOME_CY,  eyeW, eyeH, 2.0f, 0.0f, 0.0f, eyeColor);
      drawCustomSolidEye(RIGHT_HOME_CX, RIGHT_HOME_CY, eyeW, eyeH, 2.0f, 0.0f, 0.0f, eyeColor);
    } else if (t >= 1.75f && t < 2.30f) {
      // Eyes open smoothly vertically (cubic ease out)
      float openP = constrain((t - 1.75f) / 0.55f, 0.0f, 1.0f);
      float ease = 1.0f - powf(1.0f - openP, 3.0f);
      float eyeW = 76.0f;
      float eyeH = 7.0f + 113.0f * ease;
      float eyeR = constrain(eyeH * 0.25f, 3.0f, (float)EYE_R);
      float squash = 0.12f * sinf(openP * 3.14159f);

      drawCustomSolidEye(LEFT_HOME_CX,  LEFT_HOME_CY,  eyeW, eyeH, eyeR, squash, 0.0f, eyeColor);
      drawCustomSolidEye(RIGHT_HOME_CX, RIGHT_HOME_CY, eyeW, eyeH, eyeR, squash, 0.0f, eyeColor);
    } else if (t >= 2.30f && t < 2.65f) {
      // Natural friendly blink to settle into idle state
      float blinkP = constrain((t - 2.30f) / 0.35f, 0.0f, 1.0f);
      float blinkAmt = sinf(blinkP * 3.14159f) * 0.85f;

      drawCustomSolidEye(LEFT_HOME_CX,  LEFT_HOME_CY,  EYE_W, EYE_H, EYE_R, 0.0f, blinkAmt, eyeColor);
      drawCustomSolidEye(RIGHT_HOME_CX, RIGHT_HOME_CY, EYE_W, EYE_H, EYE_R, 0.0f, blinkAmt, eyeColor);
    } else if (t >= 2.65f) {
      // Settle in pure resting position
      drawCustomSolidEye(LEFT_HOME_CX,  LEFT_HOME_CY,  EYE_W, EYE_H, EYE_R, 0.0f, 0.0f, eyeColor);
      drawCustomSolidEye(RIGHT_HOME_CX, RIGHT_HOME_CY, EYE_W, EYE_H, EYE_R, 0.0f, 0.0f, eyeColor);
    }

    canvas.pushSprite(0, 0);
    delay(16);
  }
}
