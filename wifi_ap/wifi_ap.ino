#include <WiFi.h>
#include <WiFiUdp.h>

#ifdef PIN_RGB_LED
#define LED_PIN PIN_RGB_LED
#else
#define LED_PIN 48
#endif

WiFiUDP udp;

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  bool ok = WiFi.softAP("esp-hello", "12345678");
  delay(200);
  Serial.print("AP up: ");
  Serial.println(ok ? "yes" : "no");
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
  udp.begin(3333);
  Serial.println("UDP listening on 3333");
}

void rxBlink() {
  for (int i = 0; i < 3; i++) {
    digitalWrite(LED_PIN, HIGH);
    delay(400);
    digitalWrite(LED_PIN, LOW);
    delay(200);
  }
}

void loop() {
  int n = udp.parsePacket();
  if (n > 0) {
    char buf[129];
    int len = udp.read(buf, 128);
    if (len > 0) {
      buf[len] = 0;
      Serial.printf("RX from %s: %s\n", udp.remoteIP().toString().c_str(), buf);
    }
    rxBlink();
  }
}