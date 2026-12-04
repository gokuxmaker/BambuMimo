#pragma once
#include <Arduino.h>

// =============================================================================
// Animated GIF Player for Seeed 1.47" JD9853A LCD (320x172 DMA Sprite)
// =============================================================================

void initGifPlayer();
bool startGifPlayback(const char* path = "/anim.gif");
void stopGifPlayback();
bool isGifPlaying();
void updateGifFrame();
String getCurrentGifPath();
