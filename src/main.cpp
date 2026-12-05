#include <Arduino.h>
#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LittleFS.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <WiFi.h>

#include "bahnschrift_fonts.h"
#include "bambu_cloud.h"
#include "bambu_mqtt.h"
#include "bambu_telemetry.h"
#include "character_renderer.h"
#include "config.h"
#include "display_driver.h"
#include "gif_player.h"
#include "sd_storage.h"
#include "web_server.h"

// =============================================================================
// Global Hardware & State Instances
// =============================================================================
LGFX_XIAO_147 lcd;
LGFX_Sprite canvas(&lcd);
SafeTouch_AXS5106L touch;

BambuTelemetry g_telemetry;
portMUX_TYPE g_telemetryMux = portMUX_INITIALIZER_UNLOCKED;

static Preferences s_prefs;
static AppMode s_appMode = AppMode::CONNECTING;
static volatile uint8_t s_currentPage =
    0; // 0: Eyes, 1: Progress %, 2: Temps, 3: Job Time, 4: Network QR
static constexpr uint8_t TOTAL_PAGES = 5;
static bool s_displayFlipped = false;
static volatile bool s_autoCyclePages = false;
static uint32_t s_lastCycleMs = 0;

static volatile bool s_pendingRotationChange = false;
static volatile int s_pendingBrightness = -1;
static volatile bool s_pendingPlayGif = false;
static volatile bool s_pendingStopGif = false;
static String s_pendingGifPath = "/anim.gif";

// Increase Arduino loopTask stack size to 48 KB so LovyanGFX VLW font
// rasterizer alloca() has plenty of stack headroom for large fonts
size_t getArduinoLoopTaskStackSize(void) { return 49152; }

void requestDisplayBrightness(int b) {
  s_pendingBrightness = constrain(b, 10, 100);
}

void requestDisplayFlip() {
  s_prefs.begin(NVS_NAMESPACE, false);
  s_displayFlipped = !s_prefs.getBool("flipped", false);
  s_prefs.putBool("flipped", s_displayFlipped);
  s_prefs.end();
  s_pendingRotationChange = true;
}

bool requestPlayGif(const String &path) {
  String p = (path.length() > 0) ? path : String("/anim.gif");
  if (!p.startsWith("/")) p = "/" + p;

  bool exists = LittleFS.exists(p);
  if (!exists && isSdMounted()) {
    lockSpiBus();
    exists = SD.exists(p);
    if (!exists && p == "/anim.gif") {
      // Allow playing first .gif found on SD card
      exists = true;
    }
    unlockSpiBus();
  }
  if (!exists) {
    return false;
  }

  s_pendingGifPath = p;
  s_pendingStopGif = false;
  s_pendingPlayGif = true;
  return true;
}

void requestStopGif() {
  s_pendingPlayGif = false;
  s_pendingStopGif = true;
}

bool isGifModeActive() { return (s_appMode == AppMode::GIF_MODE); }

void setScreenPage(uint8_t page) {
  if (page < TOTAL_PAGES) {
    s_currentPage = page;
  }
}

uint8_t getScreenPage() { return s_currentPage; }

void setScreenAutoCycle(bool en) { s_autoCyclePages = en; }

bool getScreenAutoCycle() { return s_autoCyclePages; }

// =============================================================================
// Background FreeRTOS Worker Task for Core 0 (Network, WebServer, & TLS MQTT)
// =============================================================================
static TaskHandle_t s_netTaskHandle = nullptr;

static void networkWorkerTask(void *pvParameters) {
  Serial.printf("[SYSTEM] Core 0 Network/MQTT Task started (affinity: %d)\n",
                xPortGetCoreID());

  bool serverStarted = false;
  bool mqttStarted = false;
  uint32_t lastWifiCheckMs = 0;

  for (;;) {
    uint32_t now = millis();

    if (s_appMode == AppMode::RUNNING || s_appMode == AppMode::GIF_MODE) {
      if (WiFi.status() == WL_CONNECTED) {
        lastWifiCheckMs = 0;

        if (!serverStarted) {
          serverStarted = true;
          initDashboardServer();
          Serial.println("[HTTP] Dashboard Web Server running on port 80.");
        }

        if (!mqttStarted) {
          mqttStarted = true;
          s_prefs.begin(NVS_NAMESPACE, true);
          uint8_t connMode =
              s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID);
          String cloudToken = s_prefs.getString("cloud_token", "");
          String cloudUser = s_prefs.getString("cloud_user", "");
          String cloudRegion = s_prefs.getString("cloud_region", "us");
          String savedIp = s_prefs.getString("bambu_ip", "");
          String savedSerial = s_prefs.getString("bambu_serial", "");
          String savedCode = s_prefs.getString("bambu_code", "");
          s_prefs.end();

          bool hasLocal = (savedIp.length() > 0 && savedSerial.length() > 0);
          bool hasCloud = (cloudToken.length() > 0 && savedSerial.length() > 0);
          if (hasCloud && cloudUser.length() == 0) {
            cloudUser = decodeJwtUsername(cloudToken);
          }

          if (connMode == (uint8_t)BambuConnMode::CLOUD) {
            if (hasCloud && cloudUser.length() > 0) {
              String mqttHost =
                  (cloudRegion.equalsIgnoreCase("cn") ? "cn.mqtt.bambulab.com"
                                                      : "us.mqtt.bambulab.com");
              initBambuMqttCloud(mqttHost.c_str(), cloudUser.c_str(),
                                 cloudToken.c_str(), savedSerial.c_str());
            }
          } else if (connMode == (uint8_t)BambuConnMode::LOCAL) {
            if (hasLocal) {
              initBambuMqttLocal(savedIp.c_str(), savedSerial.c_str(),
                                 savedCode.c_str());
            }
          } else {
            // HYBRID (recommended): prefer Local LAN path, fall back to Cloud if needed
            if (hasLocal) {
              initBambuMqttLocal(savedIp.c_str(), savedSerial.c_str(),
                                 savedCode.c_str());
            } else if (hasCloud && cloudUser.length() > 0) {
              String mqttHost =
                  (cloudRegion.equalsIgnoreCase("cn") ? "cn.mqtt.bambulab.com"
                                                      : "us.mqtt.bambulab.com");
              initBambuMqttCloud(mqttHost.c_str(), cloudUser.c_str(),
                                 cloudToken.c_str(), savedSerial.c_str());
            }
          }
        }

        // Hybrid automatic path failover if disconnected for > 15s
        static uint32_t lastHybridCheckMs = 0;
        if (!isBambuMqttConnected()) {
          if (lastHybridCheckMs == 0) {
            lastHybridCheckMs = now;
          } else if (now - lastHybridCheckMs > 15000) {
            lastHybridCheckMs = now;
            s_prefs.begin(NVS_NAMESPACE, true);
            uint8_t connMode =
                s_prefs.getUChar("conn_mode", (uint8_t)BambuConnMode::HYBRID);
            String cloudToken = s_prefs.getString("cloud_token", "");
            String cloudUser = s_prefs.getString("cloud_user", "");
            String cloudRegion = s_prefs.getString("cloud_region", "us");
            String savedIp = s_prefs.getString("bambu_ip", "");
            String savedSerial = s_prefs.getString("bambu_serial", "");
            String savedCode = s_prefs.getString("bambu_code", "");
            s_prefs.end();

            if (connMode == (uint8_t)BambuConnMode::HYBRID &&
                savedIp.length() > 0 && savedSerial.length() > 0 &&
                cloudToken.length() > 0) {
              if (cloudUser.length() == 0) {
                cloudUser = decodeJwtUsername(cloudToken);
              }
              bool currentlyCloud;
              portENTER_CRITICAL(&g_telemetryMux);
              currentlyCloud = g_telemetry.isCloudMode;
              portEXIT_CRITICAL(&g_telemetryMux);

              if (!currentlyCloud && cloudUser.length() > 0) {
                Serial.println("[HYBRID] Local unreachable, failing over to Bambu Cloud...");
                String mqttHost =
                    (cloudRegion.equalsIgnoreCase("cn") ? "cn.mqtt.bambulab.com"
                                                        : "us.mqtt.bambulab.com");
                initBambuMqttCloud(mqttHost.c_str(), cloudUser.c_str(),
                                   cloudToken.c_str(), savedSerial.c_str());
              } else {
                Serial.println("[HYBRID] Retrying Local LAN path...");
                initBambuMqttLocal(savedIp.c_str(), savedSerial.c_str(),
                                   savedCode.c_str());
              }
            }
          }
        } else {
          lastHybridCheckMs = 0;
        }

        loopDashboardServer();
        loopBambuMqtt();
      } else {
        // Disconnected from Wi-Fi: only reconnect if disconnected for > 15 seconds
        if (lastWifiCheckMs == 0) {
          lastWifiCheckMs = now;
        } else if (now - lastWifiCheckMs > 15000) {
          lastWifiCheckMs = now;
          Serial.println("[WIFI] Reconnecting to station...");
          WiFi.reconnect();
        }
      }
    } else if (s_appMode == AppMode::SETUP_AP) {
      loopSetupPortal();
    }

    // Yield 10ms to allow lwIP and IDLE0 task to pet hardware watchdog
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// Button Debounce
struct ButtonDebounce {
  int8_t pin;
  bool lastState;
  uint32_t lastChangeMs;

  explicit ButtonDebounce(int8_t p)
      : pin(p), lastState(HIGH), lastChangeMs(0) {}

  bool wasPressed() {
    bool raw = digitalRead(pin);
    uint32_t now = millis();
    if (raw != lastState) {
      lastChangeMs = now;
      lastState = raw;
    }
    if ((now - lastChangeMs) > 35) {
      static bool latched = false;
      if (raw == LOW && !latched) {
        latched = true;
        return true;
      }
      if (raw == HIGH) {
        latched = false;
      }
    }
    return false;
  }
};

static ButtonDebounce btn1{BTN_1_PIN};
static ButtonDebounce btn2{BTN_2_PIN};
static ButtonDebounce btnBoot{BTN_BOOT_PIN};

// =============================================================================
// Setup Application
// =============================================================================
void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n[SYSTEM] Booting MIMO (Professional Firmware)...");

  // Hardware Safety: Hold MicroSD CS pin HIGH to avoid SPI bus contention
  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);

  // Buttons with internal pull-ups
  pinMode(BTN_1_PIN, INPUT_PULLUP);
  pinMode(BTN_2_PIN, INPUT_PULLUP);
  pinMode(BTN_BOOT_PIN, INPUT_PULLUP);
  pinMode(BAT_ADC_PIN, INPUT);

  // Initialize LittleFS for GIF/media assets
  if (!LittleFS.begin(true)) {
    Serial.println("[FS] LittleFS Mount Failed (will reformat)");
  } else {
    Serial.println("[FS] LittleFS Mounted successfully.");
  }

  // Load preferences from NVS
  s_prefs.begin(NVS_NAMESPACE, false);
  s_displayFlipped = s_prefs.getBool("flipped", false);
  uint8_t savedColor = s_prefs.getUChar("eye_color", 0);
  String savedSsid = s_prefs.getString("wifi_ssid", "");
  String savedPass = s_prefs.getString("wifi_pass", "");
  s_prefs.end();

  // Initialize I2C and Touch Controller
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setClock(400000);
  Wire.setTimeOut(5);
  touch.begin();

  // Mount SD Card first (shares D8/D9/D10 SPI bus with LCD, CS=D6)
  initSdStorage();

  // Initialize Calibrated 50 MHz LovyanGFX Display
  lcd.init();
  lcd.setRotation(s_displayFlipped ? 3 : 1);
  lcd.setBrightness(255);
  canvas.setColorDepth(16);
  canvas.createSprite(SCREEN_W, SCREEN_H);

  initCharacterRenderer();
  setCharacterColor(savedColor);
  initGifPlayer();

  // Register Wi-Fi Event Listeners for clean status logging
  WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
    switch (event) {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP: {
      IPAddress ip = IPAddress(info.got_ip.ip_info.ip.addr);
      Serial.printf("\n[WIFI] Connected! Assigned IP: %s\n",
                    ip.toString().c_str());
      portENTER_CRITICAL(&g_telemetryMux);
      g_telemetry.wifiConnected = true;
      portEXIT_CRITICAL(&g_telemetryMux);
      break;
    }
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
      uint8_t reason = info.wifi_sta_disconnected.reason;
      Serial.printf("[WIFI] Disconnected (reason: %d)\n", reason);
      portENTER_CRITICAL(&g_telemetryMux);
      g_telemetry.wifiConnected = false;
      portEXIT_CRITICAL(&g_telemetryMux);
      break;
    }
    default:
      break;
    }
  });

  // Check if Boot button is held on startup (forces Setup AP Mode)
  bool forceSetup = (digitalRead(BTN_BOOT_PIN) == LOW);

  if (forceSetup || savedSsid.length() == 0) {
    Serial.println("[WIFI] No Wi-Fi credentials or forced setup -> Launching "
                   "AP Mode with QR Code...");
    s_appMode = AppMode::SETUP_AP;

    WiFi.mode(WIFI_AP);
    WiFi.softAPConfig(DEFAULT_AP_IP, DEFAULT_AP_GW, DEFAULT_AP_SUBNET);
    WiFi.softAP(DEFAULT_AP_SSID, DEFAULT_AP_PASS);

    initSetupPortal();
    Serial.printf("[AP] SoftAP '%s' active @ http://192.168.4.1/\n",
                  DEFAULT_AP_SSID);
  } else {
    // Start Wi-Fi station in background with zero blocking delay
    Serial.printf("[WIFI] Connecting to '%s' in background...\n",
                  savedSsid.c_str());
    s_appMode = AppMode::RUNNING;
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(
        false); // CRITICAL: Disable modem sleep for rock-solid stability!
    WiFi.setAutoReconnect(true);
    WiFi.begin(savedSsid.c_str(), savedPass.c_str());
  }

  // Spawn FreeRTOS Background Task on Core 0 for all Network, WebServer, & MQTT
  // at priority 3 (above MQTT priority 2 so WebServer never starves)
  xTaskCreatePinnedToCore(networkWorkerTask, "net_task", 16384, nullptr, 3,
                          &s_netTaskHandle,
                          0 // Pin to Core 0
  );
  Serial.println("[SYSTEM] Core 0 Network/MQTT Task spawned successfully.");

  // Play Mimo Boot Animation: Only Logo -> Smooth Transition to Eyes
  playStartupAnimation();

  // After transition finishes: Display ONLY the eyes (Screen 0) with zero
  // status messages
  s_currentPage = 0;
}

// =============================================================================
// Main Execution Loop (Dedicated to Core 1: 66+ FPS Ultra-Smooth Graphics &
// IMU)
// =============================================================================
void loop() {
  uint32_t now = millis();

  // ---------------------------------------------------------------------------
  // 1. Setup AP Mode (Captive Portal + QR Code)
  // ---------------------------------------------------------------------------
  if (s_appMode == AppMode::SETUP_AP) {
    // Render Setup Card with QR Code (throttled to 4 FPS to leave CPU idle)
    static uint32_t lastQrDrawMs = 0;
    if (now - lastQrDrawMs > 250) {
      lastQrDrawMs = now;
      renderSetupScreen(DEFAULT_AP_SSID, "http://192.168.4.1");
      canvas.pushSprite(0, 0);
    }
    delay(10);
    return;
  }

  // ---------------------------------------------------------------------------
  // 1.5. Thread-safe GIF Start / Stop Requests from Core 0
  // ---------------------------------------------------------------------------
  if (s_pendingPlayGif) {
    s_pendingPlayGif = false;
    if (startGifPlayback(s_pendingGifPath.c_str())) {
      s_appMode = AppMode::GIF_MODE;
    }
  }
  if (s_pendingStopGif) {
    s_pendingStopGif = false;
    stopGifPlayback();
    s_appMode = AppMode::RUNNING;
  }

  if (s_appMode == AppMode::GIF_MODE) {
    if (s_pendingRotationChange) {
      s_pendingRotationChange = false;
      lcd.setRotation(s_displayFlipped ? 3 : 1);
    }
    if (s_pendingBrightness >= 0) {
      lcd.setBrightness((uint8_t)(s_pendingBrightness * 2.55f));
      s_pendingBrightness = -1;
    }

    // Touch tap or physical buttons exit GIF mode back to Character Eyes
    uint16_t touchX, touchY;
    if (touch.getTouch(&touchX, &touchY, s_displayFlipped) ||
        btn1.wasPressed() || btnBoot.wasPressed()) {
      stopGifPlayback();
      s_appMode = AppMode::RUNNING;
      return;
    }
    if (btn2.wasPressed()) {
      s_displayFlipped = !s_displayFlipped;
      lcd.setRotation(s_displayFlipped ? 3 : 1);
    }

    updateGifFrame();
    delay(2);
    return;
  }

  // ---------------------------------------------------------------------------
  // 2. Normal Running Mode (Station + Eyes + Telemetry Dashboard)
  // ---------------------------------------------------------------------------

  // Handle safe thread-safe display requests from Web Server (Core 0)
  if (s_pendingRotationChange) {
    s_pendingRotationChange = false;
    lcd.setRotation(s_displayFlipped ? 3 : 1);
  }
  if (s_pendingBrightness >= 0) {
    lcd.setBrightness((uint8_t)(s_pendingBrightness * 2.55f));
    s_pendingBrightness = -1;
  }

  // Hardware Touch Input: Tap anywhere (including on eyes) advances directly to
  // next page
  uint16_t touchX, touchY;
  if (touch.getTouch(&touchX, &touchY, s_displayFlipped)) {
    static uint32_t lastTapMs = 0;
    if (now - lastTapMs > 250) {
      lastTapMs = now;
      s_currentPage = (s_currentPage + 1) % TOTAL_PAGES;
    }
  }

  // Automatic Screen Page Rotation (if enabled)
  if (s_autoCyclePages && (now - s_lastCycleMs > 8000)) {
    s_lastCycleMs = now;
    s_currentPage = (s_currentPage + 1) % TOTAL_PAGES;
  }

  // Physical Button 1: Next View
  if (btn1.wasPressed()) {
    s_currentPage = (s_currentPage + 1) % TOTAL_PAGES;
    kickCharacterEyes(120, 240);
    Serial.printf("[BUTTON 1] Current Page: %d\n", s_currentPage);
  }

  // Physical Button 2: Flip Display 180°
  if (btn2.wasPressed()) {
    s_displayFlipped = !s_displayFlipped;
    lcd.setRotation(s_displayFlipped ? 3 : 1);
    s_prefs.begin(NVS_NAMESPACE, false);
    s_prefs.putBool("flipped", s_displayFlipped);
    s_prefs.end();
    kickCharacterEyes(140, 260);
    Serial.printf("[BUTTON 2] Display flipped: %d\n", s_displayFlipped);
  }

  // Onboard BOOT Button: Cycle to Next Page
  if (btnBoot.wasPressed()) {
    s_currentPage = (s_currentPage + 1) % TOTAL_PAGES;
    kickCharacterEyes(140, 260);
    Serial.printf("[BOOT] Advanced View: %d\n", s_currentPage);
  }

  // High-Precision ~66.7 FPS Render & Physics Timing (15ms lock)
  static uint32_t s_lastFrameUs = 0;
  uint32_t nowUs = micros();
  uint32_t elapsedUs = nowUs - s_lastFrameUs;

  if (elapsedUs >= 15000) {
    s_lastFrameUs = nowUs;
    float dt = constrain(elapsedUs * 1e-6f, 0.005f, 0.025f);

    updateCharacterPhysics(dt, s_displayFlipped);

    // Auto-switch to page 0 when bed leveling begins so animation shows
    // automatically
    static int s_prevStageId = -1;
    BambuTelemetry curTelem;
    portENTER_CRITICAL(&g_telemetryMux);
    curTelem = g_telemetry;
    portEXIT_CRITICAL(&g_telemetryMux);
    if ((curTelem.stageId == 1 ||
         (curTelem.stageDesc[0] != '\0' &&
          strstr(curTelem.stageDesc, "Leveling") != nullptr)) &&
        s_prevStageId != curTelem.stageId) {
      s_currentPage = 0;
    }
    s_prevStageId = curTelem.stageId;

    switch (s_currentPage) {
    case 0:
      renderCharacterView();
      break;
    case 1:
      renderProgressHeroView();
      break;
    case 2:
      renderTemperatureView();
      break;
    case 3:
      renderPrintJobView();
      break;
    case 4:
      renderNetworkView(WiFi.localIP().toString().c_str(), WiFi.SSID().c_str(),
                        WiFi.RSSI());
      break;
    }

    // Push Frame to Display via 50 MHz SPI DMA (with SPI bus arbitration)
    lockSpiBus();
    canvas.pushSprite(0, 0);
    unlockSpiBus();
  }
}
