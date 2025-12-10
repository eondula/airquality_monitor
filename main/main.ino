#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <Adafruit_PM25AQI.h>

// ---- WiFi Credentials ----
const char* ssid = "";
const char* password = "gr3ateng1neer";

// ---- Google Geolocation API Key ----
String apiKey = "";

// ---- Device ID ----
const char* DEVICE_ID = "ESP32-AQ-001";

// ---- Backend Cloud Run API ----
String BACKEND_URL = 
  "https://airquality-backend-393779755172.us-east1.run.app/api/readings";

// ---- PM Sensor ----
Adafruit_PM25AQI aqi;

// ---- Sampling interval (10 sec for testing) ----
unsigned long lastSample = 0;
const unsigned long SAMPLE_INTERVAL = 10000;

// ---- Secure WiFi Client (Required for HTTPS) ----
WiFiClientSecure secureClient;

void setup() {
  Serial.begin(115200);
  delay(1500);

  // ---- Connect WiFi ----
  WiFi.begin(ssid, password);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    Serial.print(".");
    delay(300);
  }
  Serial.println("\nConnected!");

  // ---- Enable insecure mode for HTTPS (testing only) ----
  secureClient.setInsecure();

  // ---- Start PM Sensor ----
  Wire.begin();   // SDA=21, SCL=22
  if (!aqi.begin_I2C()) {
    Serial.println("Could not find PMSA003I sensor!");
    while (true);
  }
  Serial.println("PMSA003I sensor online!");

  lastSample = millis();
}

void loop() {

  if (millis() - lastSample >= SAMPLE_INTERVAL) {
    lastSample = millis();

    Serial.println("\n=============================");
    Serial.println("Sample triggered...");
    Serial.println("=============================");

    // -------------------------------------------------------------------
    // 1. Google Geolocation via HTTPS
    // -------------------------------------------------------------------
    int n = WiFi.scanNetworks();
    Serial.printf("Found %d networks\n", n);

    DynamicJsonDocument doc(4096);
    JsonArray wifiTowers = doc.createNestedArray("wifiAccessPoints");

    for (int i = 0; i < n; i++) {
      JsonObject ap = wifiTowers.createNestedObject();
      ap["macAddress"] = WiFi.BSSIDstr(i);
      ap["signalStrength"] = WiFi.RSSI(i);
    }

    String jsonBody;
    serializeJson(doc, jsonBody);

    HTTPClient http;
    String GEO_URL = "https://www.googleapis.com/geolocation/v1/geolocate?key=" + apiKey;
    http.begin(secureClient, GEO_URL);
    http.addHeader("Content-Type", "application/json");

    int rc = http.POST(jsonBody);
    Serial.printf("Google API Response: %d\n", rc);

    double lat = 0, lng = 0;

    if (rc > 0) {
      String payload = http.getString();
      Serial.println(payload);

      DynamicJsonDocument resp(1024);
      deserializeJson(resp, payload);

      lat = resp["location"]["lat"];
      lng = resp["location"]["lng"];
    }
    http.end();

    Serial.printf("Latitude:  %.6f\n", lat);
    Serial.printf("Longitude: %.6f\n", lng);

    // -------------------------------------------------------------------
    // 2. Read PM Sensor
    // -------------------------------------------------------------------
    PM25_AQI_Data data;

    int pm10 = -1, pm25 = -1, pm100 = -1;

    if (aqi.read(&data)) {
      pm10  = data.pm10_standard;
      pm25  = data.pm25_standard;
      pm100 = data.pm100_standard;

      Serial.println("\nAir Quality Readings:");
      Serial.printf("PM1.0  : %d µg/m3\n", pm10);
      Serial.printf("PM2.5  : %d µg/m3\n", pm25);
      Serial.printf("PM10   : %d µg/m3\n", pm100);
    } else {
      Serial.println("Failed to read PM sensor!");
    }

    // -------------------------------------------------------------------
    // 3. POST TO BACKEND (via HTTPS)
    // -------------------------------------------------------------------
    if (WiFi.status() == WL_CONNECTED) {

      HTTPClient http2;

      Serial.print("POST → ");
      Serial.println(BACKEND_URL);

      http2.begin(secureClient, BACKEND_URL);
      http2.addHeader("Content-Type", "application/json");

      // Build JSON payload
      DynamicJsonDocument out(512);
      out["deviceId"]  = DEVICE_ID;
      out["latitude"]  = lat;
      out["longitude"] = lng;
      out["pm10"]      = pm10;
      out["pm25"]      = pm25;
      out["pm100"]     = pm100;
      out["timestamp"] = millis();

      String output;
      serializeJson(out, output);

      Serial.println("--- Sending to Backend ---");
      Serial.println(output);

      int code = http2.POST(output);
      Serial.printf("Backend Response Code: %d\n", code);

      if (code > 0) {
        Serial.println("Response:");
        Serial.println(http2.getString());
      } else {
        Serial.println("POST failed — likely HTTPS cert or URL issue");
      }

      http2.end();
    }

    Serial.println("========================================\n");
  }
}
