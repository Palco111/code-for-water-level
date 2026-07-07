/* ============================================================================
   IoT WATER LEVEL MONITORING SYSTEM - FIRMWARE
   Based on schematic: IoT_Water Level.pdsprj
   ----------------------------------------------------------------------------
   HARDWARE SUMMARY:
     - ESP32 DEVKIT
     - 12 conductive water-level probes (LVL1 ... LVL12), LVL1 = lowest,
       LVL12 = highest, plus 1 COMMON GND PROBE shared by all of them.
     - 3x LC1BD04 modules (4 channels each) condition each probe signal
       and output a clean digital level into the ESP32 GPIOs.
     - 9V battery -> Buck DC-DC converter -> regulated supply.

   This sketch serves index.html from LittleFS (see the separate HTML file).
   Before uploading the sketch, upload the /data folder (containing
   index.html) to the ESP32's filesystem - instructions below.
   ============================================================================ */

#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>

// ---------------------------------------------------------------------------
// 1) WI-FI CREDENTIALS  -- EDIT THESE
// ---------------------------------------------------------------------------
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// ---------------------------------------------------------------------------
// 2) PROBE PIN MAP (matches the labeled GPIOs in the schematic)
//    Index 0 = LVL1 (lowest probe) ... Index 11 = LVL12 (highest probe)
// ---------------------------------------------------------------------------
const uint8_t NUM_PROBES = 12;
const uint8_t probePins[NUM_PROBES] = {
  34, 35, 32, 33,   // LVL1 - LVL4   (input-only pins, no internal pull resistor)
  25, 26, 27, 14,   // LVL5 - LVL8
  12, 13, 2, 15     // LVL9 - LVL12  (2 & 15 are strapping pins, used here only as inputs)
};

// LC1BD04 output is assumed ACTIVE-HIGH when wet (HIGH = water present).
// If your modules are wired active-low instead, flip this to false.
const bool PROBE_ACTIVE_HIGH = true;

// ---------------------------------------------------------------------------
// 3) DEBOUNCE / SAMPLING SETTINGS
// ---------------------------------------------------------------------------
const uint8_t  SAMPLES_PER_READ   = 5;     // majority-vote samples per probe
const uint16_t SAMPLE_DELAY_MS    = 4;      // delay between samples
const uint16_t LOOP_INTERVAL_MS   = 200;    // how often we re-scan probes

WebServer server(80);

bool probeWet[NUM_PROBES];
uint8_t  waterLevelPercent = 0;
uint8_t  highestWetIndex   = 0;   // 0..NUM_PROBES, 0 = empty
unsigned long lastScan = 0;

// ---------------------------------------------------------------------------
// Read one probe with simple majority-vote debouncing
// ---------------------------------------------------------------------------
bool readProbeDebounced(uint8_t pin) {
  uint8_t highCount = 0;
  for (uint8_t i = 0; i < SAMPLES_PER_READ; i++) {
    int v = digitalRead(pin);
    if (v == HIGH) highCount++;
    delay(SAMPLE_DELAY_MS);
  }
  bool isHigh = highCount > (SAMPLES_PER_READ / 2);
  return PROBE_ACTIVE_HIGH ? isHigh : !isHigh;
}

// ---------------------------------------------------------------------------
// Scan all probes, compute contiguous water level from the bottom up
// ---------------------------------------------------------------------------
void scanProbes() {
  for (uint8_t i = 0; i < NUM_PROBES; i++) {
    probeWet[i] = readProbeDebounced(probePins[i]);
  }

  // Find the highest probe that is wet AND every probe below it is also wet.
  uint8_t contiguous = 0;
  for (uint8_t i = 0; i < NUM_PROBES; i++) {
    if (probeWet[i]) {
      contiguous = i + 1;
    } else {
      break; // stop at first dry probe going upward
    }
  }
  highestWetIndex = contiguous;
  waterLevelPercent = (uint8_t)((contiguous * 100UL) / NUM_PROBES);
}

String levelStatus() {
  if (waterLevelPercent == 0)   return "EMPTY";
  if (waterLevelPercent < 25)   return "LOW";
  if (waterLevelPercent < 75)   return "NORMAL";
  if (waterLevelPercent < 100)  return "HIGH";
  return "FULL";
}

// ---------------------------------------------------------------------------
// JSON data endpoint -> polled by the dashboard every 300ms
// ---------------------------------------------------------------------------
void handleData() {
  String json = "{";
  json += "\"percent\":" + String(waterLevelPercent) + ",";
  json += "\"status\":\"" + levelStatus() + "\",";
  json += "\"probes\":[";
  for (uint8_t i = 0; i < NUM_PROBES; i++) {
    json += probeWet[i] ? "1" : "0";
    if (i < NUM_PROBES - 1) json += ",";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

// ---------------------------------------------------------------------------
// SETUP
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);

  for (uint8_t i = 0; i < NUM_PROBES; i++) {
    pinMode(probePins[i], INPUT);
  }

  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS mount failed! Did you upload the /data folder?");
  }

  Serial.println();
  Serial.print("Connecting to Wi-Fi: ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(300);
    Serial.print(".");
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nConnected!");
    Serial.print("Dashboard: http://");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWi-Fi connect failed - check credentials. Continuing offline.");
  }

  // Serve index.html (and any other files) straight from LittleFS
  server.serveStatic("/", LittleFS, "/").setDefaultFile("index.html");
  server.on("/data", handleData);
  server.begin();
  Serial.println("Web server started.");

  scanProbes(); // initial read
}

// ---------------------------------------------------------------------------
// LOOP
// ---------------------------------------------------------------------------
void loop() {
  server.handleClient();

  if (millis() - lastScan >= LOOP_INTERVAL_MS) {
    lastScan = millis();
    scanProbes();

    Serial.printf("Level: %3d%%  [%s]  Probes: ", waterLevelPercent, levelStatus().c_str());
    for (uint8_t i = 0; i < NUM_PROBES; i++) {
      Serial.print(probeWet[i] ? "1" : "0");
    }
    Serial.println();
  }
}
