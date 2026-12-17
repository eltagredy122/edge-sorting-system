/**
 * @file esp32_s3_cam_sender.ino
 * @brief كود وحدة الرؤية الحاسوبية والإرسال اللاسلكي على كاميرا ESP32-S3-CAM
 * @details تقوم الكاميرا بإنشاء نقطة اتصال Wi-Fi (Access Point)، والتقاط الصور
 *          بصيغة RGB565، وتحليل منطقة المنتصف لاكتشاف اللون الأحمر أو الأزرق
 *          بجميع درجاتهما، والانتظار 1.5 ثانية لتثبيت المنتج على الستاند،
 *          ثم إرسال أمر الفرز لحظياً عبر بروتوكول UDP لبوردة ESP32 المستقبلة.
 */

#include "esp_camera.h"
#include <WiFi.h>
#include <WiFiUdp.h>

// =========================================================================
// 1. إعدادات شبكة الواي فاي وبروتوكول UDP (مطابقة تماماً لكود المستقبل)
// =========================================================================
const char* AP_SSID = "WasteSorter_Link";
const char* AP_PASS = "12345678";
const int   UDP_PORT = 4210;

// عنوان البث المباشر على شبكة SoftAP الافتراضية (192.168.4.x)
IPAddress broadcastIP(192, 168, 4, 255);
WiFiUDP udp;

// =========================================================================
// 2. تعريف أطراف الكاميرا لبوردة ESP32-S3-CAM (OV2640)
// =========================================================================
#define PWDN_GPIO_NUM     -1
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM     15
#define SIOD_GPIO_NUM      4
#define SIOC_GPIO_NUM      5

#define Y9_GPIO_NUM       16
#define Y8_GPIO_NUM       17
#define Y7_GPIO_NUM       18
#define Y6_GPIO_NUM       12
#define Y5_GPIO_NUM       10
#define Y4_GPIO_NUM        8
#define Y3_GPIO_NUM        9
#define Y2_GPIO_NUM       11
#define VSYNC_GPIO_NUM     6
#define HREF_GPIO_NUM      7
#define PCLK_GPIO_NUM     13

// =========================================================================
// 3. إعدادات خوارزمية اكتشاف الألوان والتوقيت
// =========================================================================
const float COLOR_THRESHOLD_RATIO       = 0.045f; // عتبة التشغيل عند ~5% من الكادر (4.5%)
const unsigned long SETTLE_DELAY_MS     = 1500;   // مهلة التثبيت (1.5 ثانية) على الستاند قبل حركة السيرفو
const int   MAX_MISSED_FRAMES           = 2;      // السماح بفقدان إطارين عابرين أثناء سحب اليد بدون تصفير المؤقت
const unsigned long COOLDOWN_MS         = 3000;   // فترة انتظار 3 ثوانٍ حتى يكمل السيرفو حركته ويعود

char pendingColor               = 'N'; // اللون الجاري تثبيته على الستاند ('P' أو 'W' أو 'N')
unsigned long colorFirstSeenMs  = 0;   // لحظة أول رؤية للون
int missedFramesCount           = 0;   // عداد الإطارات العابرة المفقودة أثناء التثبيت
unsigned long lastTriggerTime   = 0;
unsigned long lastDebugPrint    = 0;   // مؤقت لطباعة قراءات البكسلات كل نصف ثانية

/**
 * @brief تهيئة إعدادات مستشعر الكاميرا OV2640 بصيغة RGB565
 * @return true في حال نجاح التهيئة، و false في حال وجود خطأ في الكاميرا
 */
bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;

  // استخدام دقة 160x120 بصيغة RGB565 للمعالجة الفورية السريعة بدون استهلاك الذاكرة
  config.frame_size   = FRAMESIZE_QQVGA;
  config.pixel_format = PIXFORMAT_RGB565;
  config.grab_mode    = CAMERA_GRAB_LATEST;
  config.fb_location  = CAMERA_FB_IN_DRAM;
  config.fb_count     = 1;

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x\n", err);
    return false;
  }

  // ضبط توازن اللون الأبيض والتعريض التلقائي لاستقرار الألوان
  sensor_t *s = esp_camera_sensor_get();
  if (s != NULL) {
    s->set_whitebal(s, 1);
    s->set_awb_gain(s, 1);
    s->set_exposure_ctrl(s, 1);
    s->set_saturation(s, 1);
  }

  return true;
}

/**
 * @brief إرسال حرف الأمر لاسلكياً عبر UDP إلى بوردة الاستقبال
 * @param cmd حرف الأمر ('P' للأحمر، 'W' للأزرق)
 */
void sendUdpCommand(char cmd) {
  udp.beginPacket(broadcastIP, UDP_PORT);
  udp.write((uint8_t)cmd);
  udp.endPacket();
}

/**
 * @brief تحليل بكسلات منطقة المنتصف (ROI) في إطار RGB565 لتحديد اللون السائد
 * @param fb مؤشر إلى إطار الصورة الملتقطة
 * @return 'P' للأحمر، 'W' للأزرق، أو 'N' في حال عدم وجود لون واضح
 */
char detectDominantColor(camera_fb_t *fb) {
  int width  = fb->width;   // 160
  int height = fb->height;  // 120

  // ضبط الكادر ليحيط بصينية الفرز مع هامش أمان مريح
  int startX = (width * 14) / 100;  // 14%
  int endX   = (width * 92) / 100;  // 92%
  int startY = (height * 15) / 100; // 15%
  int endY   = (height * 93) / 100; // 93%

  long redPixels   = 0;
  long bluePixels  = 0;
  long totalPixels = 0;
  uint8_t centerR = 0, centerG = 0, centerB = 0;

  for (int y = startY; y < endY; y++) {
    for (int x = startX; x < endX; x++) {
      int idx = (y * width + x) * 2;
      // تجميع بايتَي البكسل بصيغة RGB565 (Big-Endian)
      uint16_t pixel = ((uint16_t)fb->buf[idx] << 8) | fb->buf[idx + 1];

      // استخراج قنوات الأحمر والأخضر والأزرق وتحويلها لنطاق (0 - 255)
      uint8_t r = ((pixel >> 11) & 0x1F) * 255 / 31;
      uint8_t g = ((pixel >> 5)  & 0x3F) * 255 / 63;
      uint8_t b = (pixel & 0x1F)         * 255 / 31;

      if (x == width / 2 && y == height / 2) {
        centerR = r;
        centerG = g;
        centerB = b;
      }

      totalPixels++;

      // 1. استبعاد الظلال الداكنة جداً والألوان الباهتة/البيضاء/الرمادية
      uint8_t maxVal = max(r, max(g, b));
      uint8_t minVal = min(r, min(g, b));
      uint8_t delta  = maxVal - minVal;

      if (maxVal < 38 || delta < 20) {
        continue;
      }

      float saturation = (float)delta / (float)maxVal;
      if (saturation < 0.20f) {
        continue;
      }

      // 2. حساب زاوية اللون (Hue: 0° - 360°) للتعرف على أي درجة من الأحمر أو الأزرق
      float hue = 0.0f;
      if (maxVal == r) {
        hue = 60.0f * ((float)(g - b) / (float)delta);
        if (hue < 0.0f) {
          hue += 360.0f;
        }
      } else if (maxVal == g) {
        hue = 60.0f * (2.0f + (float)(b - r) / (float)delta);
      } else {
        hue = 60.0f * (4.0f + (float)(r - g) / (float)delta);
      }

      // 3. التقاط جميع درجات الأحمر وعزل الخشب البيج (22° - 55°)
      if ((hue <= 16.0f || hue >= 332.0f) && r > g && r > b) {
        redPixels++;
      }
      // 4. التقاط جميع درجات الأزرق (كحلي غامق، أزرق ملكي، لبني/سماوي فاتح)
      else if (hue >= 182.0f && hue <= 262.0f && b > r) {
        bluePixels++;
      }
    }
  }

  float redRatio  = (float)redPixels  / (float)totalPixels;
  float blueRatio = (float)bluePixels / (float)totalPixels;

  // طباعة نسبة الألوان وعدد البكسلات الفعلي في Serial Monitor كل 500 مللي ثانية
  if (millis() - lastDebugPrint >= 500) {
    lastDebugPrint = millis();
    Serial.printf("[ROI %dx%d = %ld px] Center RGB=(%d,%d,%d) | Red: %.1f%% (%ld) | Blue: %.1f%% (%ld)\n",
                  (endX - startX), (endY - startY), totalPixels,
                  centerR, centerG, centerB,
                  redRatio * 100.0f, redPixels,
                  blueRatio * 100.0f, bluePixels);
  }

  if (redRatio >= COLOR_THRESHOLD_RATIO && redRatio > blueRatio) {
    return 'P';
  }
  if (blueRatio >= COLOR_THRESHOLD_RATIO && blueRatio > redRatio) {
    return 'W';
  }

  return 'N';
}

/**
 * @brief تهيئة الكاميرا وشبكة الواي فاي عند بدء التشغيل
 */
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n=== Starting ESP32-S3-CAM Optical Sorter ===");

  if (!initCamera()) {
    Serial.println("Restarting due to camera error...");
    delay(2000);
    ESP.restart();
  }

  // التخلص من أول 10 إطارات حتى يستقر توازن الإضاءة والألوان تلقائياً
  for (int i = 0; i < 10; i++) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (fb) {
      esp_camera_fb_return(fb);
    }
    delay(50);
  }

  // إنشاء شبكة الواي فاي الخاصة بالنظام (Access Point)
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  delay(200);

  udp.begin(UDP_PORT);
  Serial.print("WiFi AP Started: ");
  Serial.println(AP_SSID);
  Serial.print("Camera AP IP: ");
  Serial.println(WiFi.softAPIP());
  Serial.println("Ready to detect RED ('P') and BLUE ('W')...");
}

/**
 * @brief الحلقة الرئيسية لالتقاط الصور وتحليلها وإرسال الأوامر لاسلكياً
 */
void loop() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    delay(50);
    return;
  }

  // التحقق من انتهاء فترة انتظار حركة بوابة السيرفو
  if (millis() - lastTriggerTime < COOLDOWN_MS) {
    esp_camera_fb_return(fb);
    delay(50);
    return;
  }

  char detected = detectDominantColor(fb);
  esp_camera_fb_return(fb);

  if (detected == 'P' || detected == 'W') {
    missedFramesCount = 0;

    // إذا كان لوناً جديداً يظهر لأول مرة، ابدأ مؤقت التثبيت على الستاند
    if (pendingColor != detected) {
      pendingColor = detected;
      colorFirstSeenMs = millis();
      Serial.printf("%s detected -> Waiting %.1fs to settle on stand...\n",
                    (detected == 'P') ? "RED" : "BLUE",
                    SETTLE_DELAY_MS / 1000.0f);
    } 
    // إذا استمر وجود نفس اللون على الستاند طوال مدة التثبيت، نفّذ الفرز الآن
    else if (millis() - colorFirstSeenMs >= SETTLE_DELAY_MS) {
      Serial.printf("%s Settled on Stand -> Sending '%c' via UDP\n",
                    (detected == 'P') ? "RED" : "BLUE",
                    detected);
      sendUdpCommand(detected);
      lastTriggerTime = millis();
      pendingColor = 'N';
      colorFirstSeenMs = 0;
    }
  } 
  else {
    // إذا اختفى اللون مؤقتاً (مثل مرور اليد أثناء السحب)، انتظر إطارين قبل الإلغاء
    if (pendingColor != 'N') {
      missedFramesCount++;
      if (missedFramesCount > MAX_MISSED_FRAMES) {
        Serial.println("Object removed before settling -> Timer reset.");
        pendingColor = 'N';
        colorFirstSeenMs = 0;
        missedFramesCount = 0;
      }
    }
  }

  delay(120);
}