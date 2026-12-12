// ============================================================================
// Comms demo: UDP, TCP, HTTP, ESP-NOW, BLE — all bidirectional
// One sketch for both boards. Role (AP/peripheral vs STA/central) is chosen
// automatically from the chip model (ESP32-S3 => AP + BLE peripheral,
// ESP32-C6 => STA + BLE central).
//
// Board topology:
//   S3 (ESP32-S3): softAP "esp-hello"  IP 192.168.4.1  (BLE peripheral)
//   C6 (ESP32-C6): station             IP 192.168.4.2  (BLE central)
//
// LED blink patterns (sent=1 flash, received=method count):
//   UDP=1, TCP=2, HTTP=3, ESP-NOW=4, BLE=5
// ============================================================================

#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <esp_now.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEScan.h>
#include <BLEClient.h>
#include <BLEAdvertisedDevice.h>
#include <BLERemoteService.h>
#include <BLERemoteCharacteristic.h>
#include <BLEUtils.h>
#include <BLE2902.h>

// ---------------------------------------------------------------- helpers
bool IS_AP() {
  return String(ESP.getChipModel()).indexOf("S3") >= 0;
}
IPAddress peerIP() {
  return IS_AP() ? IPAddress(192, 168, 4, 2) : IPAddress(192, 168, 4, 1);
}

// ---------------------------------------------------------------- LED
#ifdef PIN_RGB_LED
#define LED_PIN PIN_RGB_LED
#else
#define LED_PIN 48
#endif

const int ledPins[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23 };
const int ledCount = sizeof(ledPins) / sizeof(ledPins[0]);

void ledOn(bool on) {
  if (IS_AP()) {
    digitalWrite(LED_PIN, on);
  } else {
    for (int i = 0; i < ledCount; i++) digitalWrite(ledPins[i], on ? HIGH : LOW);
  }
}

void ledFlash(int n) {
  for (int i = 0; i < n; i++) {
    ledOn(true);
    delay(130);
    ledOn(false);
    delay(130);
  }
}

void ledInit() {
  if (IS_AP()) {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
  } else {
    for (int i = 0; i < ledCount; i++) {
      pinMode(ledPins[i], OUTPUT);
      digitalWrite(ledPins[i], LOW);
    }
  }
}

// ---------------------------------------------------------------- WiFi
void setupWifi() {
  Serial.printf("Chip: %s\n", ESP.getChipModel());
  if (IS_AP()) {
    WiFi.softAP("esp-hello", "12345678", 1, 0);
    delay(300);
    Serial.printf("AP IP: %s\n", WiFi.softAPIP().toString().c_str());
    Serial.printf("AP MAC: %s\n", WiFi.softAPmacAddress().c_str());
  } else {
    WiFi.mode(WIFI_STA);
    WiFi.begin("esp-hello", "12345678");
    while (WiFi.status() != WL_CONNECTED) {
      delay(250);
      Serial.print(".");
    }
    Serial.printf("\nSTA IP: %s\n", WiFi.localIP().toString().c_str());
    Serial.printf("STA MAC: %s\n", WiFi.macAddress().c_str());
  }
}

// ---------------------------------------------------------------- UDP
WiFiUDP udp;
unsigned long lastUdpSend = 0;

int udpLocalPort()  { return IS_AP() ? 3333 : 3334; }
int udpPeerPort()   { return IS_AP() ? 3334 : 3333; }

void udpSetup() {
  udp.begin(udpLocalPort());
  Serial.printf("[UDP] bound %d, peer %s:%d\n", udpLocalPort(), peerIP().toString().c_str(), udpPeerPort());
}

void udpLoopSend() {
  if (millis() - lastUdpSend < 4000) return;
  lastUdpSend = millis();
  String msg = "hello world over UDP from " + String(IS_AP() ? "S3(AP)" : "C6(STA)");
  udp.beginPacket(peerIP(), udpPeerPort());
  udp.print(msg);
  udp.endPacket();
  Serial.printf("[UDP] TX -> %s:%d %s\n", peerIP().toString().c_str(), udpPeerPort(), msg.c_str());
  ledFlash(1);
}

void udpLoopRecv() {
  int n = udp.parsePacket();
  if (n > 0) {
    char buf[160];
    int l = udp.read(buf, 159);
    if (l > 0) {
      buf[l] = 0;
      Serial.printf("[UDP] RX from %s:%d %s\n", udp.remoteIP().toString().c_str(), udp.remotePort(), buf);
    }
    ledFlash(1);
  }
}

// ---------------------------------------------------------------- TCP
WiFiServer tcpServer(IS_AP() ? 7000 : 7001);
WiFiClient tcpClients[2];
unsigned long lastTcpSend = 0;

void tcpSetup() {
  tcpServer.begin();
  Serial.printf("[TCP] server on port %d\n", IS_AP() ? 7000 : 7001);
}

void tcpLoopServer() {
  for (int i = 0; i < 2; i++) {
    if (!tcpClients[i] || !tcpClients[i].connected()) {
      WiFiClient c = tcpServer.accept();
      if (c) {
        c.setTimeout(300);
        tcpClients[i] = c;
        Serial.printf("[TCP] client %d connected\n", i);
      }
    } else {
      while (tcpClients[i].available()) {
        String line = tcpClients[i].readStringUntil('\n');
        line.trim();
        if (line.length()) {
          Serial.printf("[TCP] RX: %s\n", line.c_str());
          tcpClients[i].print("ECHO:" + line + "\r\n");
          ledFlash(2);
        }
      }
    }
  }
}

void tcpLoopSend() {
  if (millis() - lastTcpSend < 7000) return;
  lastTcpSend = millis();
  int peerPort = IS_AP() ? 7001 : 7000;
  WiFiClient c;
  if (c.connect(peerIP(), peerPort, 2000)) {
    c.setTimeout(500);
    String msg = "hello world over TCP from " + String(IS_AP() ? "S3(AP)" : "C6(STA)");
    c.print(msg + "\r\n");
    Serial.printf("[TCP] TX -> %s:%d %s\n", peerIP().toString().c_str(), peerPort, msg.c_str());
    ledFlash(2);
    delay(200);
    while (c.available()) {
      String line = c.readStringUntil('\n');
      line.trim();
      if (line.length()) Serial.printf("[TCP] RX (echo): %s\n", line.c_str());
    }
  } else {
    Serial.println("[TCP] TX failed, peer server not up yet");
  }
  c.stop();
}

// ---------------------------------------------------------------- HTTP
WebServer httpServer(IS_AP() ? 80 : 81);
unsigned long lastHttpGet = 0;

void httpSetup() {
  httpServer.on("/", []() {
    httpServer.send(200, "text/plain", String("Hello from ") + (IS_AP() ? "S3(AP)" : "C6(STA)") + " HTTP server");
  });
  httpServer.on("/hello", []() {
    httpServer.send(200, "text/plain", String("hello world over HTTP from ") + (IS_AP() ? "S3(AP)" : "C6(STA)"));
  });
  httpServer.begin();
  Serial.printf("[HTTP] server on port %d\n", IS_AP() ? 80 : 81);
}

void httpLoopServer() {
  httpServer.handleClient();
}

void httpLoopGet() {
  if (millis() - lastHttpGet < 9000) return;
  lastHttpGet = millis();
  int peerPort = IS_AP() ? 81 : 80;
  HTTPClient h;
  String url = "http://" + peerIP().toString() + ":" + String(peerPort) + "/hello";
  h.begin(url);
  h.setTimeout(2000);
  int code = h.GET();
  if (code > 0) {
    String body = h.getString();
    Serial.printf("[HTTP] GET %s -> %d %s\n", url.c_str(), code, body.c_str());
    h.end();
    ledFlash(3);
  } else {
    Serial.printf("[HTTP] GET %s failed (%d)\n", url.c_str(), code);
    h.end();
  }
}

// ---------------------------------------------------------------- ESP-NOW
const uint8_t broadcastAddr[] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
unsigned long lastEspNowSend = 0;

void espNowRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  const uint8_t *mac = info->src_addr;
  String msg = "";
  for (int i = 0; i < len; i++) msg += (char)data[i];
  Serial.printf("[ESP-NOW] RX from %02X:%02X:%02X:%02X:%02X:%02X %s\n",
    mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], msg.c_str());
  ledFlash(4);
}

void espNowSetup() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("[ESP-NOW] init failed");
    return;
  }
  esp_now_register_recv_cb(espNowRecv);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcastAddr, 6);
  peer.channel = 0;
  peer.ifidx = IS_AP() ? WIFI_IF_AP : WIFI_IF_STA;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
  Serial.println("[ESP-NOW] ready");
}

void espNowLoopSend() {
  if (millis() - lastEspNowSend < 5000) return;
  lastEspNowSend = millis();
  String msg = "hello world over ESP-NOW from " + String(IS_AP() ? "S3(AP)" : "C6(STA)");
  esp_err_t r = esp_now_send((uint8_t *)broadcastAddr, (uint8_t *)msg.c_str(), msg.length());
  Serial.printf("[ESP-NOW] TX -> broadcast %s (%s)\n", msg.c_str(), r == ESP_OK ? "ok" : "fail");
  ledFlash(4);
}

// ---------------------------------------------------------------- BLE
#define BLE_SVC_UUID BLEUUID((uint16_t)0xFFE0)
#define BLE_TX_UUID  BLEUUID((uint16_t)0xFFE1)
#define BLE_RX_UUID  BLEUUID((uint16_t)0xFFE2)

class BleServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer *s) {
    Serial.println("[BLE] client connected");
  }
  void onDisconnect(BLEServer *s) {
    Serial.println("[BLE] client disconnected, re-advertising");
    s->startAdvertising();
  }
};

class BleWriteCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) {
    String v = c->getValue();
    Serial.printf("[BLE] RX (write): %s\n", v.c_str());
    ledFlash(5);
  }
};

BLECharacteristic *bleTx = NULL;
bool bleConnected = false;

void bleSetupPeripheral() {
  BLEDevice::init("ESP-HELLO-S3");
  BLEServer *srv = BLEDevice::createServer();
  srv->setCallbacks(new BleServerCallbacks());
  BLEService *svc = srv->createService(BLE_SVC_UUID);
  bleTx = svc->createCharacteristic(BLE_TX_UUID, BLECharacteristic::PROPERTY_NOTIFY);
  bleTx->addDescriptor(new BLE2902());
  BLECharacteristic *rx = svc->createCharacteristic(BLE_RX_UUID, BLECharacteristic::PROPERTY_WRITE);
  rx->setCallbacks(new BleWriteCallbacks());
  svc->start();
  srv->getAdvertising()->addServiceUUID(BLE_SVC_UUID);
  srv->getAdvertising()->start();
  Serial.println("[BLE] peripheral up (ESP-HELLO-S3)");
}

unsigned long lastBleNotify = 0;
void bleLoopPeripheral() {
  if (millis() - lastBleNotify < 2000) return;
  lastBleNotify = millis();
  if (bleConnected) {
    String msg = "hello world over BLE from S3(AP)";
    bleTx->setValue((uint8_t *)msg.c_str(), msg.length());
    bleTx->notify();
    Serial.printf("[BLE] TX (notify): %s\n", msg.c_str());
    ledFlash(5);
  }
}

// ----- central (C6) -----
bool bleFound = false;
String bleFoundMac = "";
unsigned long lastBleTry = 0;
unsigned long lastBleWrite = 0;
bool bleCentralUp = false;
BLEClient *bleClient = NULL;
BLERemoteCharacteristic *bleRemoteTx = NULL;
BLERemoteCharacteristic *bleRemoteRx = NULL;

void bleNotifyHandler(BLERemoteCharacteristic *c, uint8_t *data, size_t len, bool isNotify) {
  String msg = "";
  for (size_t i = 0; i < len; i++) msg += (char)data[i];
  Serial.printf("[BLE] RX (notify): %s\n", msg.c_str());
  ledFlash(5);
}

class BleScanCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice adv) {
    if (adv.haveName() && adv.getName() == "ESP-HELLO-S3") {
      bleFound = true;
      bleFoundMac = String(adv.getAddress().toString().c_str());
      Serial.printf("[BLE] found peripheral %s\n", bleFoundMac.c_str());
      BLEDevice::getScan()->stop();
    }
  }
};

void bleSetupCentral() {
  BLEDevice::init("ESP-HELLO-C6");
  BLEScan *scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new BleScanCallbacks());
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(99);
  Serial.println("[BLE] central up, scanning for ESP-HELLO-S3");
}

void bleLoopCentral() {
  if (!bleClient || !bleCentralUp) {
    if (millis() - lastBleTry > 10000) {
      lastBleTry = millis();
      if (!bleFound) {
        Serial.println("[BLE] scanning...");
        BLEDevice::getScan()->start(3, true);
      }
      if (bleFound) {
        Serial.println("[BLE] connecting...");
        BLEAddress addr(bleFoundMac.c_str());
        bleClient = BLEDevice::createClient();
        if (bleClient->connect(addr)) {
          bleClient->setMTU(517);
          BLERemoteService *svc = bleClient->getService(BLE_SVC_UUID);
          if (svc) {
            bleRemoteTx = svc->getCharacteristic(BLE_TX_UUID);
            bleRemoteRx = svc->getCharacteristic(BLE_RX_UUID);
            if (bleRemoteTx) bleRemoteTx->registerForNotify(bleNotifyHandler);
            if (bleRemoteRx) {
              String m = "hello world over BLE from C6(STA)";
              bleRemoteRx->writeValue((uint8_t *)m.c_str(), m.length(), true);
              Serial.printf("[BLE] TX (write): %s\n", m.c_str());
              ledFlash(5);
            }
            bleCentralUp = true;
            Serial.println("[BLE] connected");
          } else {
            Serial.println("[BLE] service not found");
            bleClient->disconnect();
          }
        } else {
          Serial.println("[BLE] connect failed");
        }
      }
    }
    return;
  }
  if (bleClient->isConnected() && bleRemoteRx && (millis() - lastBleWrite > 2000)) {
    lastBleWrite = millis();
    String m = "hello world over BLE from C6(STA)";
    if (bleRemoteRx->writeValue((uint8_t *)m.c_str(), m.length(), true)) {
      Serial.printf("[BLE] TX (write): %s\n", m.c_str());
      ledFlash(5);
    }
  } else if (!bleClient->isConnected()) {
    Serial.println("[BLE] lost connection, resuming scan");
    bleCentralUp = false;
    bleFound = false;
    bleRemoteRx = NULL;
    bleRemoteTx = NULL;
  }
}

// ---------------------------------------------------------------- setup/loop
void setup() {
  Serial.begin(115200);
  delay(200);
  lastUdpSend = lastTcpSend = lastHttpGet = lastEspNowSend = lastBleNotify = lastBleTry = lastBleWrite = millis();
  ledInit();
  setupWifi();
  udpSetup();
  tcpSetup();
  httpSetup();
  espNowSetup();
  if (IS_AP()) {
    bleSetupPeripheral();
  } else {
    bleSetupCentral();
  }
  Serial.println("--- all methods up ---");
}

void loop() {
  udpLoopRecv();
  udpLoopSend();
  tcpLoopServer();
  tcpLoopSend();
  httpLoopServer();
  httpLoopGet();
  espNowLoopSend();
  if (IS_AP()) {
    bleLoopPeripheral();
  } else {
    bleLoopCentral();
  }
}