#include <Arduino.h>
#include <esp_now.h>
#include <WiFi.h>
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"

// --- Pin Definitions ---
const int YELLOW_BTN = 25;
const int BLUE_BTN = 26;
const int LED_PIN = 2;

// --- Constants ---
const unsigned long DEBOUNCE_MS = 50;
const unsigned long HOLDING_SEND_INTERVAL_MS = 200;
const unsigned long HEARTBEAT_INTERVAL_MS = 2500;
const unsigned long HEARTBEAT_TIMEOUT_MS = 8000;
const unsigned long MIN_HOLD_MS = 300;

// --- Finish module MAC address ---
uint8_t finishAddress[] = {0xF4, 0x65, 0x0B, 0x41, 0xCA, 0x54};

// --- State Machine ---
enum State { HANDSHAKE, LASER_CHECK, IDLE, TIMING };
volatile State currentState = HANDSHAKE;

// --- Timing variables ---
unsigned long lastHoldingSend = 0;
unsigned long lastHeartbeatSend = 0;

// --- Heartbeat tracking ---
volatile unsigned long lastHeartbeatReceived = 0;

// --- Button state (interrupt-driven) ---
volatile bool yellowPressFlag = false;
volatile unsigned long yellowPressTime = 0;
volatile bool bluePressFlag = false;
volatile unsigned long bluePressTime = 0;
bool yellowHeld = false;
unsigned long holdStartTime = 0;

void IRAM_ATTR yellowISR() {
  unsigned long now = millis();
  if (now - yellowPressTime >= DEBOUNCE_MS) {
    yellowPressFlag = true;
    yellowPressTime = now;
  }
}

void IRAM_ATTR blueISR() {
  unsigned long now = millis();
  if (now - bluePressTime >= DEBOUNCE_MS) {
    bluePressFlag = true;
    bluePressTime = now;
  }
}

// --- Helpers ---
void sendMsg(const char* msg) {
  esp_err_t result = esp_now_send(finishAddress, (const uint8_t*)msg, strlen(msg));
  if (result == ESP_OK) {
    Serial.print("[SEND OK] ");
    Serial.print(msg);
    Serial.print(" at ");
    Serial.println(millis());
  } else {
    Serial.print("[SEND FAILED] ");
    Serial.print(msg);
    Serial.print(" err=");
    Serial.print(result);
    Serial.print(" at ");
    Serial.println(millis());
  }
}

// --- ESP-NOW Receive Callback ---
void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
  char msg[64];
  memcpy(msg, data, len);
  msg[len] = '\0';

  Serial.print("Received: ");
  Serial.println(msg);

  if (strcmp(msg, "HEARTBEAT") == 0) {
    lastHeartbeatReceived = millis();
    return;
  }

  if (strcmp(msg, "PING") == 0) {
    if (currentState != HANDSHAKE) {
      currentState = HANDSHAKE;
      Serial.println("PING received outside handshake. Re-entering handshake.");
    }
    sendMsg("PONG");
    Serial.println("PING received, PONG sent. Waiting for ACK...");
    return;
  }
  else if (strcmp(msg, "ACK") == 0) {
    if (currentState == HANDSHAKE) {
      lastHeartbeatReceived = millis();
      lastHeartbeatSend = 0; // force immediate heartbeat
      currentState = LASER_CHECK;
      Serial.println("ACK received. Handshake complete. Waiting for laser alignment...");
    }
    return;
  }
  else if (strcmp(msg, "LASER_OK") == 0 && currentState == LASER_CHECK) {
    currentState = IDLE;
    Serial.println("Laser aligned. System ready.");
    Serial.println("Yellow=Start, Blue=Reset");
  }
  else if (strcmp(msg, "LASER_LOST") == 0 && currentState == IDLE) {
    currentState = LASER_CHECK;
    Serial.println("Laser lost. Waiting for realignment...");
  }
  else if (strncmp(msg, "STOP:", 5) == 0 && currentState == TIMING) {
    currentState = IDLE;
    Serial.print("Final time: ");
    Serial.print(msg + 5);
    Serial.println("s");
    Serial.println("Blue to reset");
  }
}

void setup() {
  WRITE_PERI_REG(RTC_CNTL_BROWN_OUT_REG, 0); // disable brownout detector
  Serial.begin(115200);

  pinMode(YELLOW_BTN, INPUT_PULLUP);
  pinMode(BLUE_BTN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  attachInterrupt(digitalPinToInterrupt(YELLOW_BTN), yellowISR, FALLING);
  attachInterrupt(digitalPinToInterrupt(BLUE_BTN), blueISR, FALLING);

  // Single short blink to confirm boot (minimize current draw)
  digitalWrite(LED_PIN, HIGH);
  delay(100);
  digitalWrite(LED_PIN, LOW);

  WiFi.mode(WIFI_STA);
  WiFi.setTxPower(WIFI_POWER_2dBm); // minimum TX power to lower current spikes
  WiFi.disconnect();
  delay(500);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    return;
  }

  esp_now_register_recv_cb(onReceive);

  // Add finish module as peer
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, finishAddress, 6);
  peer.channel = 0;
  peer.encrypt = false;
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);

  Serial.println("Start module ready. Waiting for PING from finish module...");
}

void loop() {
  unsigned long now = millis();

  // Heartbeat timeout — revert to HANDSHAKE if no heartbeat for 3s
  if (currentState != HANDSHAKE && now - lastHeartbeatReceived > HEARTBEAT_TIMEOUT_MS) {
    currentState = HANDSHAKE;
    yellowHeld = false;
    Serial.println("Heartbeat lost. Reverting to handshake.");
  }

  switch (currentState) {

    case HANDSHAKE:
      // Passive — wait for PING from finish module (handled in callback)
      break;

    case LASER_CHECK:
      // Waiting for LASER_OK from finish module — nothing to do
      break;

    case IDLE: {
      // Debug: log raw yellow pin value every 500ms
      static unsigned long lastYellowLog = 0;
      if (now - lastYellowLog >= 500) {
        Serial.print("[YELLOW RAW] ");
        Serial.println(digitalRead(YELLOW_BTN));
        lastYellowLog = now;
      }
      // Yellow button press (interrupt-driven) → enter timing
      if (yellowPressFlag) {
        yellowPressFlag = false;
        yellowHeld = true;
        holdStartTime = now;
        currentState = TIMING;
        Serial.print("[YELLOW PRESSED] at ");
        Serial.println(now);
        sendMsg("HOLDING");
        lastHoldingSend = now;
        Serial.println("Yellow held — waiting for release to start timer...");
      }
      // Blue button (interrupt-driven) → reset
      if (bluePressFlag) {
        bluePressFlag = false;
        Serial.print("[BLUE PRESSED] at ");
        Serial.println(now);
        sendMsg("RESET");
        Serial.println("Reset. Yellow=Start, Blue=Reset");
      }
      break;
    }
    case TIMING:
      if (yellowHeld) {
        // Send HOLDING periodically while in held state
        if (now - lastHoldingSend >= HOLDING_SEND_INTERVAL_MS) {
          sendMsg("HOLDING");
          lastHoldingSend = now;
        }
        // After minimum hold time, check for release
        if (now - holdStartTime >= MIN_HOLD_MS && digitalRead(YELLOW_BTN) == HIGH) {
          yellowHeld = false;
          Serial.print("[YELLOW RELEASED] at ");
          Serial.println(now);
          sendMsg("START");
          Serial.println("Timer started!");
        }
      }

      // Blue button (interrupt-driven) → reset
      if (bluePressFlag) {
        bluePressFlag = false;
        yellowHeld = false;
        currentState = IDLE;
        Serial.print("[BLUE PRESSED (TIMING)] at ");
        Serial.println(now);
        sendMsg("RESET");
        Serial.println("Reset. Yellow=Start, Blue=Reset");
      }
      break;
  }

  // Send heartbeat every 1s (in all states except HANDSHAKE)
  if (currentState != HANDSHAKE && now - lastHeartbeatSend >= HEARTBEAT_INTERVAL_MS) {
    sendMsg("HEARTBEAT");
    lastHeartbeatSend = now;
  }
}
