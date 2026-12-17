/**
 * esp32_wifi_receiver.ino
 */

#include <WiFi.h>
#include <WiFiUdp.h>
#include <ESP32Servo.h>

// =========================================================================
// 1. إعدادات شبكة الواي فاي وبروتوكول UDP (مطابقة لإعدادات الكاميرا)
// =========================================================================
const char* AP_SSID = "WasteSorter_Link";
const char* AP_PASS = "12345678";
const int   UDP_PORT = 4210;

// =========================================================================
// 2. إعدادات البنات وزوايا حركة السيرفو
// =========================================================================
const int SERVO_PIN    = 13;   // سلك إشارة السيرفو متصل برجل D13
const int LED_PIN      = 2;    // اللمبة الزرقاء المدمجة على البوردة
const int ANGLE_CENTER = 90;   // وضع الاستعداد (البوابة في المنتصف)
const int ANGLE_RED    = 145;  // زاوية إمالة البوابة لمسار اللون الأحمر ('P')
const int ANGLE_BLUE   = 35;   // زاوية إمالة البوابة لمسار اللون الأزرق ('W')
const int HOLD_TIME_MS = 1200; // مدة انتظار سقوط المنتج قبل العودة للمنتصف

// إنشاء كائنات الاتصال والسيرفو
WiFiUDP udp;
Servo sorterServo;

void dropItem(int tiltAngle) {
  // تحريك السيرفو مباشرة إلى الزاوية المطلوبة بدون تدرج بطيء
  sorterServo.write(tiltAngle);
  delay(HOLD_TIME_MS);

  // إعادة السيرفو مباشرة إلى وضع المنتصف (90 درجة)
  sorterServo.write(ANGLE_CENTER);
  delay(300);

  // تفريغ أي حزم UDP متراكمة وصلت أثناء حركة البوابة لمنع التكرار
  while (udp.parsePacket() > 0) {
    udp.read();
  }
}

/**
 * @brief دالة التهيئة عند تشغيل البوردة
 */
void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(LED_PIN, OUTPUT);

  // ضبط تردد السيرفو القياسي (50Hz) وتمركزه عند 90 درجة
  sorterServo.setPeriodHertz(50);
  sorterServo.attach(SERVO_PIN, 500, 2400);
  sorterServo.write(ANGLE_CENTER);
  delay(500);

  // بدء الاتصال بشبكة الكاميرا اللاسلكية
  WiFi.mode(WIFI_STA);
  WiFi.begin(AP_SSID, AP_PASS);
  Serial.print("Connecting to Camera WiFi...");

  // تومض اللمبة الزرقاء باستمرار أثناء البحث عن شبكة الكاميرا
  while (WiFi.status() != WL_CONNECTED) {
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    delay(250);
    Serial.print(".");
  }

  // تثبيت إضاءة اللمبة الزرقاء عند نجاح الاتصال وبدء الاستماع للأوامر
  digitalWrite(LED_PIN, HIGH);
  Serial.println("\nConnected! Waiting for UDP commands...");
  udp.begin(UDP_PORT);
}

/**
 * @brief الحلقة الرئيسية لاستقبال أوامر الألوان وتنفيذ الحركة
 */
void loop() {
  // إعادة الاتصال تلقائياً في حال انقطاع الشبكة لأي سبب
  if (WiFi.status() != WL_CONNECTED) {
    digitalWrite(LED_PIN, !digitalRead(LED_PIN));
    delay(250);
    return;
  }

  int packetSize = udp.parsePacket();
  if (packetSize > 0) {
    char cmd = udp.read();

    if (cmd == 'P') {
      Serial.println("Red Detected -> Tilting RED (145 deg)");
      dropItem(ANGLE_RED);
    } 
    else if (cmd == 'W') {
      Serial.println("Blue Detected -> Tilting BLUE (35 deg)");
      dropItem(ANGLE_BLUE);
    }
  }

  delay(10);
}