#include "gif_player.h"
#include "display_driver.h"
#include "sd_storage.h"
#include <AnimatedGIF.h>
#include <LittleFS.h>
#include <SD.h>

static AnimatedGIF s_gif;
static File s_gifFile;
static fs::FS* s_activeFs = &LittleFS;
static bool s_playing = false;
static int s_xOffset = 0;
static int s_yOffset = 0;
static uint32_t s_nextFrameMs = 0;
static String s_currentPath = "/anim.gif";

static void* gifOpen(const char* szFilename, int32_t* pFileSize) {
  lockSpiBus();
  s_gifFile = s_activeFs->open(szFilename, FILE_READ);
  if (s_gifFile) {
    *pFileSize = s_gifFile.size();
    unlockSpiBus();
    return &s_gifFile;
  }
  unlockSpiBus();
  return nullptr;
}

static void gifClose(void* pHandle) {
  lockSpiBus();
  File* f = static_cast<File*>(pHandle);
  if (f && *f) {
    f->close();
  }
  unlockSpiBus();
}

static int32_t gifRead(GIFFILE* pFile, uint8_t* pBuf, int32_t iLen) {
  lockSpiBus();
  File* f = static_cast<File*>(pFile->fHandle);
  if (!f || !*f) {
    unlockSpiBus();
    return 0;
  }
  int32_t bytesToRead = iLen;
  if ((pFile->iSize - pFile->iPos) < iLen) {
    bytesToRead = pFile->iSize - pFile->iPos;
  }
  if (bytesToRead <= 0) {
    unlockSpiBus();
    return 0;
  }
  int32_t r = f->read(pBuf, bytesToRead);
  pFile->iPos = f->position();
  unlockSpiBus();
  return r;
}

static int32_t gifSeek(GIFFILE* pFile, int32_t iPosition) {
  lockSpiBus();
  File* f = static_cast<File*>(pFile->fHandle);
  if (!f || !*f) {
    unlockSpiBus();
    return -1;
  }
  f->seek(iPosition);
  pFile->iPos = f->position();
  int32_t pos = pFile->iPos;
  unlockSpiBus();
  return pos;
}

static void gifDraw(GIFDRAW* pDraw) {
  int y = s_yOffset + pDraw->iY + pDraw->y;
  if (y < 0 || y >= SCREEN_H) return;

  uint16_t* dst = static_cast<uint16_t*>(canvas.getBuffer());
  if (!dst) return;

  uint16_t* pal = pDraw->pPalette;
  uint8_t* src = pDraw->pPixels;
  int w = pDraw->iWidth;
  int x0 = s_xOffset + pDraw->iX;

  if (pDraw->ucDisposalMethod == 2) {
    for (int x = 0; x < w; ++x) {
      if (src[x] == pDraw->ucTransparent) {
        src[x] = pDraw->ucBackground;
      }
    }
    pDraw->ucHasTransparency = 0;
  }

  if (pDraw->ucHasTransparency) {
    uint8_t trans = pDraw->ucTransparent;
    for (int x = 0; x < w; ++x) {
      int px = x0 + x;
      if (px >= 0 && px < SCREEN_W && src[x] != trans) {
        dst[y * SCREEN_W + px] = pal[src[x]];
      }
    }
  } else {
    for (int x = 0; x < w; ++x) {
      int px = x0 + x;
      if (px >= 0 && px < SCREEN_W) {
        dst[y * SCREEN_W + px] = pal[src[x]];
      }
    }
  }
}

void initGifPlayer() {
  s_playing = false;
}

static bool resolveGifPath(const char* inPath, fs::FS*& outFs, String& outPath) {
  String p = (inPath && strlen(inPath) > 0) ? String(inPath) : String("/anim.gif");
  if (!p.startsWith("/")) p = "/" + p;

  if (isSdMounted()) {
    lockSpiBus();
    bool onSd = SD.exists(p);
    unlockSpiBus();
    if (onSd) {
      outFs = &SD;
      outPath = p;
      return true;
    }
  }

  if (LittleFS.exists(p)) {
    outFs = &LittleFS;
    outPath = p;
    return true;
  }

  // Fallback: if /anim.gif was requested and not found, pick first .gif on SD
  if (isSdMounted() && p == "/anim.gif") {
    lockSpiBus();
    File root = SD.open("/");
    if (root) {
      File entry = root.openNextFile();
      while (entry) {
        if (!entry.isDirectory()) {
          String name = entry.name();
          String lower = name;
          lower.toLowerCase();
          if (lower.endsWith(".gif")) {
            if (!name.startsWith("/")) name = "/" + name;
            entry.close();
            root.close();
            unlockSpiBus();
            outFs = &SD;
            outPath = name;
            return true;
          }
        }
        entry.close();
        entry = root.openNextFile();
      }
      root.close();
    }
    unlockSpiBus();
  }

  return false;
}

bool startGifPlayback(const char* path) {
  fs::FS* targetFs = &LittleFS;
  String resolvedPath;
  if (!resolveGifPath(path, targetFs, resolvedPath)) {
    Serial.printf("[GIF] File %s not found on SD or LittleFS\n", path ? path : "/anim.gif");
    return false;
  }

  if (s_playing) {
    s_gif.close();
    s_playing = false;
  }

  s_activeFs = targetFs;
  s_gif.begin(BIG_ENDIAN_PIXELS);
  if (s_gif.open(resolvedPath.c_str(), gifOpen, gifClose, gifRead, gifSeek, gifDraw)) {
    s_currentPath = resolvedPath;
    s_xOffset = (SCREEN_W - s_gif.getCanvasWidth()) / 2;
    s_yOffset = (SCREEN_H - s_gif.getCanvasHeight()) / 2;
    canvas.fillScreen(0x0000);
    s_playing = true;
    s_nextFrameMs = millis();
    Serial.printf("[GIF] Started %s (%dx%d, source=%s)\n",
                  resolvedPath.c_str(), s_gif.getCanvasWidth(), s_gif.getCanvasHeight(),
                  (s_activeFs == &SD) ? "SD" : "LittleFS");
    return true;
  }

  Serial.println("[GIF] Failed to open/decode GIF");
  return false;
}

void stopGifPlayback() {
  if (s_playing) {
    s_gif.close();
    s_playing = false;
    Serial.println("[GIF] Playback stopped");
  }
}

bool isGifPlaying() {
  return s_playing;
}

String getCurrentGifPath() {
  return s_currentPath;
}

void updateGifFrame() {
  if (!s_playing) return;
  uint32_t now = millis();
  if ((int32_t)(now - s_nextFrameMs) >= 0) {
    int delayMs = 40;
    int res = s_gif.playFrame(false, &delayMs);
    if (res == 0) {
      s_gif.reset();
      res = s_gif.playFrame(false, &delayMs);
      if (res < 0) {
        stopGifPlayback();
        return;
      }
    } else if (res < 0) {
      stopGifPlayback();
      return;
    }
    lockSpiBus();
    canvas.pushSprite(0, 0);
    unlockSpiBus();
    s_nextFrameMs = now + max(16, delayMs);
  }
}
