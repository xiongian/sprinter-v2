// #include <Arduino.h>
// #include <LiquidCrystal.h>
// #include <esp_now.h>
// #include <WiFi.h>

// // --- Pin Definitions ---
// const int LDR_PIN = 34;

// // --- Constants ---
// const float ADC_MAX = 4095.0;
// const float REF_VOLTAGE = 3.3;
// const float VOLTAGE_THRESHOLD = 0.1;
// const unsigned long LASER_CHECK_DURATION = 2000;
// const unsigned long LCD_UPDATE_INTERVAL = 100;
// const unsigned long HEARTBEAT_TIMEOUT_MS = 3000;
// const unsigned long LASER_RECHECK_INTERVAL = 1000;
// const unsigned long LASER_LOST_DURATION = 2000;

// // --- Start module MAC address ---
// uint8_t startAddress[] = {0xF4, 0x65, 0x0B, 0x40, 0xF0, 0x48};

// // --- LCD (RS, EN, D4, D5, D6, D7) ---
// LiquidCrystal lcd(22, 23, 18, 19, 21, 5);

// // --- State Machine ---
// enum State { HANDSHAKE, LASER_CHECK, IDLE, TIMING, STOPPED };
// volatile State currentState = HANDSHAKE;

// // --- Timer variables ---
// volatile unsigned long raceTimerStart = 0;
// unsigned long elapsedTime = 0;

// // --- Laser check variables ---
// unsigned long laserCheckStart = 0;
// bool laserCheckStarted = false;

// // --- LCD update tracking ---
// unsigned long lastLCDUpdate = 0;
// bool lcdNeedsRefresh = true;

// // --- Holding state ---
// volatile bool holdingActive = false;
// volatile unsigned long lastHoldingReceived = 0;

// // --- Heartbeat tracking ---
// volatile unsigned long lastHeartbeatReceived = 0;

// // --- Laser recheck in IDLE ---
// unsigned long lastLaserRecheck = 0;
// unsigned long laserLostStart = 0;
// bool laserLostTracking = false;

// // --- Handshake PING send timer ---
// unsigned long lastPingSend = 0;

// // --- Heartbeat send timer ---
// unsigned long lastHeartbeatSend = 0;

// // --- Intro tracking ---
// bool introComplete = false;

// // --- Helpers ---
// float readLDRVoltage() {
//   int raw = analogRead(LDR_PIN);
//   return (raw / ADC_MAX) * REF_VOLTAGE;
// }

// void sendMsg(const char* msg) {
//   esp_err_t result = esp_now_send(startAddress, (const uint8_t*)msg, strlen(msg));
//   if (result == ESP_OK) {
//     Serial.print("[SEND OK] ");
//     Serial.print(msg);
//     Serial.print(" at ");
//     Serial.println(millis());
//   } else {
//     Serial.print("[SEND FAILED] ");
//     Serial.print(msg);
//     Serial.print(" err=");
//     Serial.print(result);
//     Serial.print(" at ");
//     Serial.println(millis());
//   }
// }

// void showIdleScreen() {
//   lcd.clear();
//   lcd.setCursor(0, 0);
//   lcd.print("Yellow=Start");
//   lcd.setCursor(0, 1);
//   lcd.print("Blue=Reset");
// }

// // --- ESP-NOW Receive Callback ---
// void onReceive(const uint8_t *mac, const uint8_t *data, int len) {
//   char msg[64];
//   memcpy(msg, data, len);
//   msg[len] = '\0';

//   Serial.print("Received: ");
//   Serial.println(msg);

//   if (strcmp(msg, "HEARTBEAT") == 0) {
//     lastHeartbeatReceived = millis();
//     return;
//   }

//   if (strcmp(msg, "PONG") == 0) {
//     if (currentState == HANDSHAKE) {
//       sendMsg("ACK");
//       lastHeartbeatReceived = millis();
//       laserCheckStarted = false;
//       lcdNeedsRefresh = true;
//       currentState = LASER_CHECK;
//       Serial.println("PONG received, ACK sent. Handshake complete.");
//     }
//     return;
//   }
//   else if (strcmp(msg, "HOLDING") == 0 && (currentState == IDLE || currentState == TIMING)) {
//     Serial.print("[HOLDING RECEIVED] in state: ");
//     Serial.println(currentState == IDLE ? "IDLE" : "TIMING");
//     holdingActive = true;
//     lastHoldingReceived = millis();
//     if (currentState == IDLE) {
//       currentState = TIMING;
//       lcdNeedsRefresh = true;
//     }
//   }
//   else if (strcmp(msg, "START") == 0 && currentState == TIMING) {
//     holdingActive = false;
//     raceTimerStart = millis();
//     lcdNeedsRefresh = true;
//     Serial.println("Timer started!");
//   }
//   else if (strcmp(msg, "RESET") == 0) {
//     holdingActive = false;
//     raceTimerStart = 0;
//     elapsedTime = 0;
//     currentState = IDLE;
//     lcdNeedsRefresh = true;
//     Serial.println("Reset received. Ready for next run.");
//   }
// }

// void setup() {
//   Serial.begin(115200);

//   lcd.begin(16, 2);

//   WiFi.mode(WIFI_STA);
//   WiFi.disconnect();
//   delay(500);

//   if (esp_now_init() != ESP_OK) {
//     Serial.println("ESP-NOW init failed");
//     lcd.clear();
//     lcd.print("ESP-NOW FAIL");
//     return;
//   }

//   esp_now_register_recv_cb(onReceive);

//   // Add start module as peer
//   esp_now_peer_info_t peer = {};
//   memcpy(peer.peer_addr, startAddress, 6);
//   peer.channel = 0;
//   peer.encrypt = false;
//   peer.ifidx = WIFI_IF_STA;
//   esp_now_add_peer(&peer);

//   // Scrolling intro — "Welcome to Sprinter" for 5 seconds
//   lcd.clear();
//   lcd.setCursor(16, 0);  // Start off-screen right
//   lcd.print("Welcome to Sprinter");
//   unsigned long introStart = millis();
//   while (millis() - introStart < 5000) {
//     lcd.scrollDisplayLeft();
//     delay(300);
//   }
//   introComplete = true;

//   lcd.clear();
//   lcd.setCursor(0, 0);
//   lcd.print("Connecting...");
//   Serial.println("Finish module ready. Sending PINGs...");
// }

// void loop() {
//   unsigned long now = millis();

//   // Heartbeat timeout — revert to HANDSHAKE if no heartbeat for 3s
//   if (currentState != HANDSHAKE && now - lastHeartbeatReceived > HEARTBEAT_TIMEOUT_MS) {
//     currentState = HANDSHAKE;
//     holdingActive = false;
//     lcdNeedsRefresh = true;
//     lcd.clear();
//     lcd.setCursor(0, 0);
//     lcd.print("Connecting...");
//     Serial.println("Heartbeat lost. Reverting to handshake.");
//   }

//   switch (currentState) {

//     case HANDSHAKE:
//       // Send PING every 500ms — finish initiates handshake
//       if (now - lastPingSend >= 500) {
//         sendMsg("PING");
//         lastPingSend = now;
//       }
//       break;

//     case LASER_CHECK: {
//       float voltage = readLDRVoltage();

//       if (lcdNeedsRefresh) {
//         lcd.clear();
//         lcd.setCursor(0, 0);
//         lcd.print("Align laser...");
//         lcd.setCursor(0, 1);
//         lcd.print("V: ");
//         lcdNeedsRefresh = false;
//       }

//       // Update voltage display
//       if (now - lastLCDUpdate >= LCD_UPDATE_INTERVAL) {
//         lcd.setCursor(3, 1);
//         lcd.print(voltage, 3);
//         lcd.print("V   ");
//         lastLCDUpdate = now;
//       }

//       if (voltage > VOLTAGE_THRESHOLD) {
//         if (!laserCheckStarted) {
//           laserCheckStarted = true;
//           laserCheckStart = now;
//           lcd.setCursor(0, 0);
//           lcd.print("Hold steady...  ");
//         }
//         if (now - laserCheckStart >= LASER_CHECK_DURATION) {
//           sendMsg("LASER_OK");
//           currentState = IDLE;
//           laserLostTracking = false;
//           lcdNeedsRefresh = true;
//           Serial.println("Laser aligned. Sending LASER_OK.");
//         }
//       } else {
//         if (laserCheckStarted) {
//           laserCheckStarted = false;
//           lcd.setCursor(0, 0);
//           lcd.print("Align laser...  ");
//         }
//       }
//       break;
//     }

//     case IDLE:
//       if (lcdNeedsRefresh) {
//         showIdleScreen();
//         lcdNeedsRefresh = false;
//       }
//       // Recheck laser alignment every 1s — require sustained loss before declaring LASER_LOST
//       if (now - lastLaserRecheck >= LASER_RECHECK_INTERVAL) {
//         lastLaserRecheck = now;
//         if (readLDRVoltage() < VOLTAGE_THRESHOLD) {
//           if (!laserLostTracking) {
//             laserLostTracking = true;
//             laserLostStart = now;
//           } else if (now - laserLostStart >= LASER_LOST_DURATION) {
//             currentState = LASER_CHECK;
//             laserCheckStarted = false;
//             laserLostTracking = false;
//             lcdNeedsRefresh = true;
//             sendMsg("LASER_LOST");
//             Serial.println("Laser lost during IDLE. Reverting to alignment.");
//           }
//         } else {
//           laserLostTracking = false;
//         }
//       }
//       break;

//     case TIMING:
//       if (holdingActive) {
//         // Show 0.00s while button is held
//         if (lcdNeedsRefresh) {
//           lcd.clear();
//           lcd.setCursor(0, 0);
//           lcd.print("Time: 0.00s");
//           lcd.setCursor(0, 1);
//           lcd.print("Release to go");
//           lcdNeedsRefresh = false;
//         }
//         // If no HOLDING received for 500ms, button was likely released
//         // Just wait for the START message — don't auto-start the timer
//         if (now - lastHoldingReceived > 500) {
//           lcd.setCursor(0, 1);
//           lcd.print("Starting...   ");
//         }
//       } else if (raceTimerStart > 0) {
//         // Active timing — update display
//         unsigned long elapsed = now - raceTimerStart;

//         if (now - lastLCDUpdate >= LCD_UPDATE_INTERVAL) {
//           float secs = elapsed / 1000.0;
//           lcd.setCursor(0, 0);
//           lcd.print("Time: ");
//           lcd.print(secs, 2);
//           lcd.print("s   ");
//           lcd.setCursor(0, 1);
//           lcd.print("Running...      ");
//           lastLCDUpdate = now;
//         }

//         // Check for beam break
//         float voltage = readLDRVoltage();
//         if (voltage < VOLTAGE_THRESHOLD) {
//           elapsedTime = elapsed;
//           float finalSecs = elapsedTime / 1000.0;

//           // Send stop message with time
//           char buf[32];
//           snprintf(buf, sizeof(buf), "STOP:%.2f", finalSecs);
//           sendMsg(buf);

//           // Display final time
//           lcd.clear();
//           lcd.setCursor(0, 0);
//           lcd.print("Final: ");
//           lcd.print(finalSecs, 2);
//           lcd.print("s");
//           lcd.setCursor(0, 1);
//           lcd.print("Blue=Reset");

//           currentState = STOPPED;
//           Serial.print("Beam broken! Time: ");
//           Serial.print(finalSecs, 2);
//           Serial.println("s");
//         }
//       }
//       break;

//     case STOPPED:
//       // Waiting for RESET — handled in callback
//       break;
//   }

//   // Send heartbeat every 1s (in all states except HANDSHAKE)
//   if (currentState != HANDSHAKE && now - lastHeartbeatSend >= 1000) {
//     sendMsg("HEARTBEAT");
//     lastHeartbeatSend = now;
//   }
// }
