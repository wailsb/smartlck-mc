#include <Arduino.h>
#include <NimBLEDevice.h>

#define SERVICE_UUID      "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_RX "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHARACTERISTIC_TX "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"

static const int ACCESS_PINS[] = {0, 1, 2, 3};
static const int NUM_ACCESS_PINS = sizeof(ACCESS_PINS) / sizeof(ACCESS_PINS[0]);
static const int LED_PIN = 8; // Onboard LED on most ESP32-C3 SuperMinis (active-LOW)
static const unsigned long ACCESS_DURATION_MS = 3000;

// Inverted logic: default state is HIGH, active access state is LOW
static const uint8_t IDLE_PIN_STATE   = HIGH;
static const uint8_t ACCESS_PIN_STATE = LOW;

const char* ALLOWED_UIDS[] = {
  "UID-1001",
  "UID-2002",
  "ADMIN-999"
};
const int NUM_ALLOWED_UIDS = sizeof(ALLOWED_UIDS) / sizeof(ALLOWED_UIDS[0]);

NimBLEServer* pServer = nullptr;
NimBLECharacteristic* pTxCharacteristic = nullptr;

volatile bool pendingAccessGrant = false;
bool outputsActive = false;
unsigned long accessStartMillis = 0;

void setAccessOutputs(bool accessGranted) {
  uint8_t level = accessGranted ? ACCESS_PIN_STATE : IDLE_PIN_STATE;
  for (int i = 0; i < NUM_ACCESS_PINS; i++) {
    digitalWrite(ACCESS_PINS[i], level);
  }
}

void sendBleStatus(const String& msg) {
  Serial.println(msg);
  if (pTxCharacteristic != nullptr && pServer != nullptr && pServer->getConnectedCount() > 0) {
    pTxCharacteristic->setValue(msg.c_str());
    pTxCharacteristic->notify();
  }
}

bool isUidAuthorized(const String& uid) {
  for (int i = 0; i < NUM_ALLOWED_UIDS; i++) {
    if (uid.equals(ALLOWED_UIDS[i])) {
      return true;
    }
  }
  return false;
}

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo) override {
    digitalWrite(LED_PIN, LOW);
    Serial.println("Phone connected over BLE");
  }

  void onDisconnect(NimBLEServer* pServer, NimBLEConnInfo& connInfo, int reason) override {
    digitalWrite(LED_PIN, HIGH);
    Serial.println("Phone disconnected - advertising again");
    NimBLEDevice::startAdvertising();
  }
};

class RxCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pCharacteristic, NimBLEConnInfo& connInfo) override {
    std::string rawVal = pCharacteristic->getValue();
    if (rawVal.empty()) return;

    String receivedUid = String(rawVal.c_str());
    receivedUid.trim();

    Serial.print("Received UID: ");
    Serial.println(receivedUid);

    if (isUidAuthorized(receivedUid)) {
      pendingAccessGrant = true;
      sendBleStatus("ACCESS GRANTED: " + receivedUid);
    } else {
      sendBleStatus("ACCESS DENIED: " + receivedUid);
    }
  }
};

void setup() {
  for (int i = 0; i < NUM_ACCESS_PINS; i++) {
    pinMode(ACCESS_PINS[i], OUTPUT);
  }
  setAccessOutputs(false); // Start in default (HIGH) state

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);

  Serial.begin(115200);
  unsigned long startWait = millis();
  while (!Serial && (millis() - startWait < 3000)) {
    delay(10);
  }
  Serial.println("=== ESP32-C3 BLE Access Control Ready (Inverted GPIO 0-3) ===");

  NimBLEDevice::init("ESP32C3-Access");
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);

  pServer = NimBLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  NimBLEService* pService = pServer->createService(SERVICE_UUID);

  pTxCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_TX,
    NIMBLE_PROPERTY::NOTIFY
  );

  NimBLECharacteristic* pRxCharacteristic = pService->createCharacteristic(
    CHARACTERISTIC_RX,
    NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pRxCharacteristic->setCallbacks(new RxCallbacks());

  pService->start();

  NimBLEAdvertising* pAdvertising = NimBLEDevice::getAdvertising();
  pAdvertising->setName("ESP32C3-Access");
  pAdvertising->enableScanResponse(true);
  bool started = pAdvertising->start();

  Serial.print("Advertising BLE device: ESP32C3-Access (started=");
  Serial.print(started ? "YES" : "NO");
  Serial.println(")");
}

void loop() {
  if (pendingAccessGrant) {
    pendingAccessGrant = false;
    setAccessOutputs(true); // Switch GPIO 0-3 to LOW for 3 seconds
    outputsActive = true;
    accessStartMillis = millis();
    Serial.println("GPIO 0, 1, 2, 3 set LOW (access active) for 3 seconds");
  }

  if (outputsActive && (millis() - accessStartMillis >= ACCESS_DURATION_MS)) {
    setAccessOutputs(false); // Return GPIO 0-3 to default HIGH
    outputsActive = false;
    Serial.println("3 seconds elapsed -> GPIO 0, 1, 2, 3 returned to HIGH (idle)");
  }}
