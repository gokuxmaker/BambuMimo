#include "gif_player.h"
#include "display_driver.h"
#include <AnimatedGIF.h>
#include <LittleFS.h>

static AnimatedGIF s_gif;
static File s_gifFile;
static bool s_playing = false;
static int s_xOffset = 0;
static int s_yOffset = 0;
static uint32_t s_nextFrameMs = 0;
static String s_currentPath = "/anim.gif";

static void* gifOpen(const char* szFilename, int32_t* pFileSize) {
  s_gifFile = LittleFS.open(szFilename, "r");
  if (s_gifFile) {
    *pFileSize = s_gifFile.size();
    return &s_gifFile;
  }
  return nullptr;
}

static void gifClose(void* pHandle) {
  File* f = static_cast<File*>(pHandle);
  if (f && *f) {
    f->close();
  }
}

static int32_t gifRead(GIFFILE* pFile, uint8_t* pBuf, int32_t iLen) {
  File* f = static_cast<File*>(pFile->fHandle);
  if (!f || !*f) return 0;
  int32_t bytesToRead = iLen;
  if ((pFile->iSize - pFile->iPos) < iLen) {
    bytesToRead = pFile->iSize - pFile->iPos;
  }
  if (bytesToRead <= 0) return 0;
  int32_t r = f->read(pBuf, bytesToRead);
  pFile->iPos = f->position();
  return r;
}

static int32_t gifSeek(GIFFILE* pFile, int32_t iPosition) {
  File* f = static_cast<File*>(pFile->fHandle);
  if (!f || !*f) return -1;
  f->seek(iPosition);
  pFile->iPos = f->position();
  return pFile->iPos;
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

bool startGifPlayback(const char* path) {
  if (!path || strlen(path) == 0) path = "/anim.gif";
  if (!LittleFS.exists(path)) {
    Serial.printf("[GIF] File %s not found in LittleFS\n", path);
    return false;
  }

  if (s_playing) {
    s_gif.close();
    s_playing = false;
  }

  s_gif.begin(LITTLE_ENDIAN_PIXELS);
  if (s_gif.open(path, gifOpen, gifClose, gifRead, gifSeek, gifDraw)) {
    s_currentPath = path;
    s_xOffset = (SCREEN_W - s_gif.getCanvasWidth()) / 2;
    s_yOffset = (SCREEN_H - s_gif.getCanvasHeight()) / 2;
    canvas.fillScreen(0x0000);
    s_playing = true;
    s_nextFrameMs = millis();
    Serial.printf("[GIF] Started %s (%dx%d, offset %d,%d)\n",
                  path, s_gif.getCanvasWidth(), s_gif.getCanvasHeight(), s_xOffset, s_yOffset);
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
    canvas.pushSprite(0, 0);
    s_nextFrameMs = now + max(16, delayMs);
  }
}
