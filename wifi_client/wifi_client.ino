#include <WiFi.h>
#include <WiFiUdp.h>

WiFiUDP udp;

const int ledPins[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23 };

void ledSet(bool on) {
  for (unsigned int i = 0; i < sizeof(ledPins) / sizeof(ledPins[0]); i++) {
    digitalWrite(ledPins[i], on ? HIGH : LOW);
  }
}

void ledSendPattern() {
  for (int i = 0; i < 2; i++) {
    ledSet(true);
    delay(120);
    ledSet(false);
    delay(120);
  }
}

void setup() {
  Serial.begin(115200);
  for (unsigned int i = 0; i < sizeof(ledPins) / sizeof(ledPins[0]); i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LOW);
  }
  WiFi.mode(WIFI_STA);
  WiFi.begin("esp-hello", "12345678");
  while (WiFi.status() != WL_CONNECTED) {
    delay(200);
    Serial.print(".");
  }
  Serial.println("\nconnected");
  udp.begin(3334);
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    udp.beginPacket(IPAddress(192, 168, 4, 1), 3333);
    udp.print("hello world from C6");
    udp.endPacket();
    ledSendPattern();
  }
  delay(2000);
}