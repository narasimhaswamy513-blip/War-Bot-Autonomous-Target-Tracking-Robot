/*
  TurretCam_RedOrange_Flash.ino
  Board: ESP32-CAM (AI-Thinker), select "AI Thinker ESP32-CAM", PSRAM enabled

  Detects RED + ORANGE objects, sends over UART:
      errX,errY,found,size\n   @ 115200

  Flash LED (GPIO4) turns ON when red/orange is detected, OFF when lost.

  Wiring:
    ESP32-CAM GPIO14 (TX) -> Controller GPIO16 (RX2)
    ESP32-CAM GPIO13 (RX) <- Controller GPIO17 (TX2)  (optional)
    GND -> GND
*/

#include "esp_camera.h"
#include <WiFi.h>                       // [STREAM]

// ---------- Own WiFi network (access point) for live stream ----------   // [STREAM]
const char* AP_SSID = "TurretCam";      // [STREAM] WiFi name the ESP32-CAM creates
const char* AP_PASS = "CHANGE_ME_CAMERA_AP_PASSWORD";       // [STREAM] WiFi password (minimum 8 characters)
#define STREAM_JPEG_QUALITY  60         // [STREAM] 0-100 for frame2jpg (higher = better quality, slower)

WiFiServer streamServer(80);            // [STREAM]
WiFiClient streamClient;                // [STREAM]
bool apStarted = false;                 // [STREAM]

// ---------- AI-Thinker camera pins ----------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// ---------- Flash LED ----------
#define FLASH_PIN            4      // on-board white LED (AI-Thinker)
#define FLASH_OFF_DELAY_MS   600    // keep flash on this long after last detection

// ---------- UART to controller ----------
#define UART_TX_PIN 14
#define UART_RX_PIN 13

// ---------- Detection tuning ----------
#define FRAME_SIZE      FRAMESIZE_VGA   // 640x480 (more pixels on far objects)
#define SAMPLE_STEP     2               // check every 2nd pixel/row (speed)
#define MIN_PIXELS      10              // LOWER = detects farther objects (more false hits)
#define CONFIRM_FRAMES  2               // consecutive frames needed before found=1

// HSV thresholds
#define SAT_MIN         110             // 0-255, lower = accepts paler colours
#define VAL_MIN         60              // 0-255, lower = accepts darker colours
#define HUE_RED_LO      345             // red wraps: 345..360 and 0..RED_HI
#define HUE_RED_HI      12
#define HUE_ORANGE_HI   38              // orange: RED_HI+1 .. 38

// Errors are reported in QVGA units (320x240) so the controller gains stay the same.
#define ERR_SCALE_DIV   2

int hitFrames = 0;
bool flashOn = false;
unsigned long lastDetectMs = 0;

void setFlash(bool on) {
  if (on != flashOn) {
    flashOn = on;
    digitalWrite(FLASH_PIN, on ? HIGH : LOW);
  }
}

// Convert RGB888 to HSV: hue 0-359, sat/val 0-255
static inline void rgbToHsv(uint8_t r, uint8_t g, uint8_t b, int &h, int &s, int &v) {
  int mx = max(r, max(g, b));
  int mn = min(r, min(g, b));
  int d = mx - mn;
  v = mx;
  if (mx == 0) { s = 0; h = 0; return; }
  s = (d * 255) / mx;
  if (d == 0) { h = 0; return; }
  if (mx == r)      h = (60 * (g - b)) / d;
  else if (mx == g) h = 120 + (60 * (b - r)) / d;
  else              h = 240 + (60 * (r - g)) / d;
  if (h < 0) h += 360;
}

static inline bool isRedOrOrange(uint8_t r, uint8_t g, uint8_t b) {
  int h, s, v;
  rgbToHsv(r, g, b, h, s, v);
  if (s < SAT_MIN || v < VAL_MIN) return false;
  if (h >= HUE_RED_LO || h <= HUE_ORANGE_HI) return true;   // red + orange
  return false;
}

bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_RGB565;
  config.frame_size = FRAME_SIZE;
  config.jpeg_quality = 12;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  if (esp_camera_init(&config) != ESP_OK) return false;

  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_saturation(s, 1);      // stronger colours help far detection
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_gain_ctrl(s, 1);
  }
  return true;
}

// [STREAM] Accept a new viewer and send the MJPEG header
void handleNewStreamClient() {
  WiFiClient c = streamServer.available();
  if (!c) return;

  // read and discard the HTTP request (short timeout so detection isn't blocked)
  unsigned long t0 = millis();
  while (c.connected() && millis() - t0 < 200) {
    if (c.available()) {
      String line = c.readStringUntil('\n');
      if (line == "\r" || line.length() == 0) break;   // end of headers
    }
  }

  if (streamClient && streamClient.connected()) streamClient.stop();   // only one viewer
  streamClient = c;
  streamClient.setNoDelay(true);
  streamClient.print("HTTP/1.1 200 OK\r\n"
                     "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
                     "Cache-Control: no-cache\r\n"
                     "Connection: close\r\n\r\n");
}

// [STREAM] Convert the current RGB565 frame to JPEG and push it to the viewer
void sendStreamFrame(camera_fb_t *fb) {
  if (!streamClient || !streamClient.connected()) return;

  uint8_t *jpg = NULL;
  size_t jpgLen = 0;
  if (!frame2jpg(fb, STREAM_JPEG_QUALITY, &jpg, &jpgLen)) return;

  streamClient.print("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: ");
  streamClient.print(jpgLen);
  streamClient.print("\r\n\r\n");
  streamClient.write(jpg, jpgLen);
  streamClient.print("\r\n");

  free(jpg);
}

void setup() {
  Serial.begin(115200);
  Serial1.begin(115200, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);

  pinMode(FLASH_PIN, OUTPUT);
  digitalWrite(FLASH_PIN, LOW);   // flash off at start

  if (!initCamera()) {
    Serial.println("Camera init failed");
    while (true) delay(1000);
  }
  Serial.println("Camera ready: tracking RED + ORANGE, flash on detect");

  // [STREAM] Create the ESP32-CAM's own WiFi network and start the stream server
  WiFi.mode(WIFI_AP);
  apStarted = WiFi.softAP(AP_SSID, AP_PASS);
  if (apStarted) {
    streamServer.begin();
    Serial.print("WiFi AP started: ");
    Serial.println(AP_SSID);
    Serial.print("Live stream: http://");
    Serial.println(WiFi.softAPIP());   // default 192.168.4.1
  } else {
    Serial.println("AP start failed - tracking continues without live stream");
  }
}

void loop() {
  if (apStarted) handleNewStreamClient();   // [STREAM]

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) { delay(10); return; }

  const int W = fb->width;
  const int H = fb->height;
  const uint8_t *buf = fb->buf;

  long sumX = 0, sumY = 0;
  int count = 0;

  for (int y = 0; y < H; y += SAMPLE_STEP) {
    for (int x = 0; x < W; x += SAMPLE_STEP) {
      int i = (y * W + x) * 2;
      uint16_t px = ((uint16_t)buf[i] << 8) | buf[i + 1];   // RGB565, high byte first
      uint8_t r = ((px >> 11) & 0x1F) << 3;
      uint8_t g = ((px >> 5)  & 0x3F) << 2;
      uint8_t b = (px & 0x1F) << 3;

      if (isRedOrOrange(r, g, b)) {
        sumX += x;
        sumY += y;
        count++;
      }
    }
  }

  sendStreamFrame(fb);   // [STREAM] must happen before the frame buffer is returned

  esp_camera_fb_return(fb);

  int errX = 0, errY = 0, found = 0;

  if (count >= MIN_PIXELS) {
    hitFrames++;
    int cx = sumX / count;
    int cy = sumY / count;
    errX = (cx - W / 2) / ERR_SCALE_DIV;   // + = object right of centre
    errY = (cy - H / 2) / ERR_SCALE_DIV;   // + = object below centre
    if (hitFrames >= CONFIRM_FRAMES) found = 1;
  } else {
    hitFrames = 0;
  }

  // ---- Flashlight control ----
  if (found) {
    lastDetectMs = millis();
    setFlash(true);
  } else if (flashOn && millis() - lastDetectMs > FLASH_OFF_DELAY_MS) {
    setFlash(false);
  }

  Serial1.printf("%d,%d,%d,%d\n", errX, errY, found, count);
  Serial.printf("ex=%d ey=%d found=%d count=%d flash=%d\n", errX, errY, found, count, flashOn);
}