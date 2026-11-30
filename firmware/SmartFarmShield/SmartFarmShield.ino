#include "CloudConfig.h"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <ESP32Servo.h>
#include <SPI.h>
#include <MFRC522.h>

#define ENABLE_USER_AUTH
#define ENABLE_DATABASE

#include <ESP_SSLClient.h>
#include <FirebaseClient.h>
#include <ArduinoJson.h>
#include <time.h>

// =====================================
// WIFI DETAILS
// =====================================

char ssid[] = WIFI_SSID;
char pass[] = WIFI_PASSWORD;

// =====================================
// PIN DEFINITIONS
// =====================================

// Food ultrasonic + servo
#define FEEDER_TRIG 21
#define FEEDER_ECHO 19
#define SERVO_PIN 13

// Water sensor + relay
#define WATER_SENSOR_PIN 35
#define RELAY_PIN 23

// LDR + LED
#define LDR_PIN 34
#define LED_PIN 2

// Flame + buzzer
#define FLAME_PIN 27
#define BUZZER_PIN 25

// RFID RC522
#define RFID_SS_PIN 16
#define RFID_RST_PIN 22
#define RFID_SCK_PIN 14
#define RFID_MISO_PIN 26
#define RFID_MOSI_PIN 17
#define IR_PIN 32
#define IR_DETECTED LOW

// =====================================
// OBJECTS
// =====================================

Servo feederServo;
MFRC522 rfid(RFID_SS_PIN, RFID_RST_PIN);
BlynkTimer timer;

// =====================================
// CALIBRATION
// =====================================

const float FOOD_FULL = 13.0;
const float FOOD_LOW = 15.0;

const int WATER_LOW = 1000;
const int WATER_FULL = 2000;

const int LIGHT_DARK_ON = 2300;
const int LIGHT_BRIGHT_OFF = 1800;


bool stableIR = false;
bool lastRawIR = false;
bool waitingForRFID = false;
bool entryAuthorized = false;

unsigned long irChangeTime = 0;
unsigned long irDetectionTime = 0;
unsigned long authorizedScanTime = 0;

const unsigned long RFID_WAIT = 5000;
const unsigned long IR_DEBOUNCE = 100;


#define RELAY_ON LOW
#define RELAY_OFF HIGH

#define FLAME_DETECTED LOW

#define BUZZER_ON HIGH
#define BUZZER_OFF LOW

// =====================================
// STATES
// =====================================

bool feederOpen = false;
bool feederTimedOut = false;
bool manualFood = false;
bool manualPumpOff = false;

int manualLight = -1;

unsigned long feederStart = 0;
unsigned long manualLightStart = 0;
unsigned long manualPumpStop = 0;

const unsigned long FEED_TIMEOUT = 10000;
const unsigned long MANUAL_FEED_MS = 1500;

const int CLOSED_ANGLE = 0;
const int OPEN_ANGLE = 90;

unsigned long rfidScanMillis = 0;

bool lastRFIDAuthorized = false;
bool pumpRunning = false;
bool pumpTimedOut = false;
bool lightOn = false;

bool rfidIntruderAlert = false;
bool rfidTelemetryPending = false;

bool previousFlame = false;

unsigned long pumpStartTime = 0;

const unsigned long PUMP_TIMEOUT = 30000;

String lastRFID = "";
String lastAnimal = "None";

int waterLevel = 0;
int ldrValue = 0;
float foodDistance = -1;

// =====================================
// ULTRASONIC DISTANCE
// =====================================

float readDistance(int trig, int echo) {

  float readings[5];
  int valid = 0;

  for (int i = 0; i < 5; i++) {

    digitalWrite(trig, LOW);
    delayMicroseconds(5);

    digitalWrite(trig, HIGH);
    delayMicroseconds(10);
    digitalWrite(trig, LOW);

    unsigned long duration =
        pulseIn(echo, HIGH, 5000);

    float distance = duration * 0.0343 / 2.0;

    if (duration > 0 &&
        distance >= 2.0 &&
        distance <= 20.0) {

      readings[valid++] = distance;
    }

    unsigned long waitStart = millis();

while (millis() - waitStart < 60) {
  cloudLoop();
  delay(1);
}
  }

  if (valid < 3) return -1;

  for (int i = 0; i < valid - 1; i++) {

    for (int j = i + 1; j < valid; j++) {

      if (readings[i] > readings[j]) {

        float temp = readings[i];
        readings[i] = readings[j];
        readings[j] = temp;
      }
    }
  }

  return readings[valid / 2];
}

// =====================================
// FOOD DISPENSER
// =====================================

void checkFood() {

  foodDistance =
      readDistance(FEEDER_TRIG, FEEDER_ECHO);

  Serial.print("Food Distance: ");
  Serial.println(foodDistance);

  static int errorCount = 0;

  if (foodDistance < 2.0 ||
      foodDistance > 20.0) {

    errorCount++;

    Serial.print("Invalid reading count: ");
    Serial.println(errorCount);

    if (errorCount >= 3) {

      feederServo.write(CLOSED_ANGLE);

      feederOpen = false;
      manualFood = false;

      Serial.println("FOOD SENSOR ERROR");
    }

    return;
  }

  errorCount = 0;

  if (feederOpen && manualFood &&
      millis() - feederStart >= MANUAL_FEED_MS) {

    feederServo.write(CLOSED_ANGLE);

    feederOpen = false;
    manualFood = false;

    return;
  }

  if (foodDistance <= FOOD_FULL) {
    feederTimedOut = false;
  }

  if (!feederOpen &&
      foodDistance >= FOOD_LOW) {

    feederOpen = true;
    feederStart = millis();

    feederServo.write(OPEN_ANGLE);

    Serial.println("FOOD LOW - SERVO OPEN");
  }

  else if (feederOpen &&
           foodDistance <= FOOD_FULL) {

    feederOpen = false;
    manualFood = false;

    feederServo.write(CLOSED_ANGLE);

    Serial.println("FOOD FULL - SERVO CLOSED");
  }
}

// =====================================
// WATER PUMP
// =====================================

void setPump(bool turnOn) {

  pumpRunning = turnOn;

  digitalWrite(
    RELAY_PIN,
    turnOn ? RELAY_ON : RELAY_OFF
  );

  if (turnOn) {

    pumpStartTime = millis();

    Serial.println("PUMP ON");
  }

  else {

    Serial.println("PUMP OFF");
  }
}

void checkWater() {

  waterLevel = analogRead(WATER_SENSOR_PIN);

  Serial.print("Water Level: ");
  Serial.println(waterLevel);

  // Safety timeout

  if (pumpRunning &&
      millis() - pumpStartTime >= PUMP_TIMEOUT) {

    setPump(false);

    pumpTimedOut = true;

    Serial.println("PUMP TIMEOUT - SAFETY STOP");
  }

  // Stop when full

  if (pumpRunning &&
      waterLevel >= WATER_FULL) {

    setPump(false);

    Serial.println("WATER FULL");

    if (Blynk.connected()) {

      Blynk.logEvent(
        "water_refilled",
        "Water container filled"
      );
    }
  }

  if (manualPumpOff &&
      millis() - manualPumpStop >= 30000) {

    manualPumpOff = false;
  }

  // Start when low

  if (!pumpRunning &&
      !pumpTimedOut &&
      !manualPumpOff &&
      !previousFlame &&
      waterLevel <= WATER_LOW) {

    setPump(true);

    if (Blynk.connected()) {

      Blynk.logEvent(
        "low_water",
        "Water level low"
      );
    }
  }

  Serial.print("Pump Command: ");
  Serial.println(pumpRunning ? "ON" : "OFF");
}

// =====================================
// AUTOMATIC LIGHTING
// =====================================

void checkLight() {

  ldrValue = analogRead(LDR_PIN);

  Serial.print("LDR Value: ");
  Serial.println(ldrValue);

  if (manualLight != -1 &&
      millis() - manualLightStart < 30000) {

    return;
  }

  manualLight = -1;

  if (!lightOn &&
      ldrValue >= LIGHT_DARK_ON) {

    lightOn = true;

    digitalWrite(LED_PIN, HIGH);

    Serial.println("LIGHT ON");
  }

  else if (lightOn &&
           ldrValue <= LIGHT_BRIGHT_OFF) {

    lightOn = false;

    digitalWrite(LED_PIN, LOW);

    Serial.println("LIGHT OFF");
  }
}

// =====================================
// RFID SECURITY - NO IR SENSOR
// =====================================

void securityAlert(bool alert) {

  bool changed = (rfidIntruderAlert != alert);

  rfidIntruderAlert = alert;
  rfidTelemetryPending = true;

  if (Blynk.connected()) {

    Blynk.virtualWrite(V6, alert ? 1 : 0);

    if (alert && changed) {
      Blynk.logEvent(
        "intrusion_alert",
        "Unauthorized farm entry"
      );
    }
  }
}


void checkRFID() {

  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  String uid = "";

  for (byte i = 0; i < rfid.uid.size; i++) {

    if (rfid.uid.uidByte[i] < 0x10) {
      uid += "0";
    }

    uid += String(rfid.uid.uidByte[i], HEX);
  }

  uid.toUpperCase();

  lastRFID = uid;
  rfidScanMillis = millis();

  lastRFIDAuthorized = (uid == "61502517");

  rfidTelemetryPending = true;

  Serial.print("RFID UID: ");
  Serial.println(uid);

  if (lastRFIDAuthorized) {

    lastAnimal = "Farmer";

    authorizedScanTime = millis();

    // Allow one authenticated entry
    entryAuthorized = !stableIR;

    waitingForRFID = false;

    securityAlert(false);

    Serial.println("FARMER AUTHORIZED");
    Serial.println("INTRUSION CLEARED");

  } else {

    entryAuthorized = false;
    waitingForRFID = false;

    lastAnimal =
      uid == "CA68F405" ? "Intruder" : "Unknown";

    securityAlert(true);

    Serial.println("UNAUTHORIZED RFID");
    Serial.println("INTRUSION ALERT!");
  }

  if (Blynk.connected()) {

    Blynk.virtualWrite(V7, lastRFID);
    Blynk.virtualWrite(V8, lastAnimal);
  }

  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

void checkIR() {

  bool rawIR =
    digitalRead(IR_PIN) == IR_DETECTED;

  // Filter unstable sensor readings
  if (rawIR != lastRawIR) {

    lastRawIR = rawIR;
    irChangeTime = millis();
  }

  if (millis() - irChangeTime >= IR_DEBOUNCE &&
      rawIR != stableIR) {

    stableIR = rawIR;

    if (stableIR) {

      Serial.println("IR: PERSON DETECTED");

      if (entryAuthorized &&
          millis() - authorizedScanTime <= RFID_WAIT) {

        entryAuthorized = false;
        waitingForRFID = false;

        securityAlert(false);

        Serial.println("AUTHORIZED ENTRY");

      } else {

        entryAuthorized = false;
        waitingForRFID = true;
        irDetectionTime = millis();

        Serial.println("WAITING FOR RFID SCAN");
      }

    } else {

      Serial.println("IR: NO PERSON");
    }
  }

  // RFID authentication timeout
  if (waitingForRFID &&
      millis() - irDetectionTime >= RFID_WAIT) {

    waitingForRFID = false;
    entryAuthorized = false;

    securityAlert(true);

    Serial.println("NO RFID AUTHENTICATION");
    Serial.println("INTRUSION DETECTED!");
  }

  // Expire unused RFID permission
  if (entryAuthorized &&
      millis() - authorizedScanTime > RFID_WAIT) {

    entryAuthorized = false;
  }
} 

// =====================================
// FLAME + BUZZER
// =====================================

void checkFlame() {

  bool flameDetected =
      digitalRead(FLAME_PIN) == FLAME_DETECTED;

  digitalWrite(
    BUZZER_PIN,
    flameDetected ? BUZZER_ON : BUZZER_OFF
  );

  if (flameDetected && !previousFlame) {

    Serial.println("FIRE DETECTED!");

    if (Blynk.connected()) {

      Blynk.logEvent(
        "fire_alert",
        "Fire detected in shed"
      );
    }
  }

  if (flameDetected && pumpRunning) {

    setPump(false);
  }

  previousFlame = flameDetected;
}

// =====================================
// BLYNK DATA
// =====================================

void sendBlynkData() {

  if (!Blynk.connected()) {
    return;
  }

  Blynk.virtualWrite(V0, feederOpen ? 1 : 0);
  Blynk.virtualWrite(V1, waterLevel);
  Blynk.virtualWrite(V2, ldrValue);
  Blynk.virtualWrite(V3, previousFlame ? 1 : 0);
  Blynk.virtualWrite(V5, pumpRunning ? 1 : 0);

  Blynk.virtualWrite(
    V6, rfidIntruderAlert ? 1 : 0
  );

  Blynk.virtualWrite(V7, lastRFID);
  Blynk.virtualWrite(V8, lastAnimal);
}

// =====================================
// WIFI / BLYNK RECONNECT
// =====================================
void maintainConnection() {

  if (WiFi.status() != WL_CONNECTED)
    return;

  if (USE_BLYNK && !Blynk.connected())
    Blynk.connect(100);
}
  

// =====================================
// FIREBASE DASHBOARD
// =====================================

WiFiClient cloudTCP;
ESP_SSLClient cloudTLS;
AsyncClientClass cloudClient(cloudTLS);

UserAuth cloudAuth(
  FIREBASE_API_KEY,
  FIREBASE_EMAIL,
  FIREBASE_PASSWORD
);

FirebaseApp cloudApp;
RealtimeDatabase cloudDB;

bool cloudStarted = false;
bool cloudBusy = false;

unsigned long cloudLast = 0;
unsigned int cloudPhase = 0;

String commandPath;
String commandAction;

const char *TELEMETRY =
    "/devices/esp32_01/telemetry";

const char *COMMANDS =
    "/commands/esp32_01";

uint64_t epochMs() {

  return (uint64_t)time(nullptr) * 1000ULL;
}

// =====================================
// FIREBASE AUTHENTICATION DEBUG
// =====================================

void cloudAuthResult(AsyncResult &r) {

  if (r.isError()) {
    Serial.printf(
      "FIREBASE AUTH ERROR [%d]: %s\n",
      r.error().code(),
      r.error().message().c_str()
    );
  }

  if (r.isEvent()) {
    Serial.println(
      "AUTH EVENT: " + r.eventLog().message()
    );
  }

  if (r.isDebug()) {
    Serial.println(
      "AUTH DEBUG: " + r.debug()
    );
  }
}

// Function declaration

void cloudResult(AsyncResult &r);

void writeCommandStatus(const char *status) {

  cloudBusy = true;

  cloudDB.set<String>(
    cloudClient,
    commandPath + "/status",
    String(status),
    cloudResult,
    "final"
  );
}

// =====================================
// WEBSITE MANUAL CONTROLS
// =====================================

bool executeDashboardCommand() {

  if (commandAction == "dispense_food") {

    if (foodDistance < 0 ||
        foodDistance <= FOOD_FULL ||
        feederTimedOut ||
        feederOpen) {

      return false;
    }

    manualFood = true;
    feederOpen = true;
    feederStart = millis();

    feederServo.write(OPEN_ANGLE);
  }

  else if (commandAction == "start_pump") {

    if (pumpTimedOut ||
        previousFlame ||
        waterLevel >= WATER_FULL) {

      return false;
    }

    manualPumpOff = false;

    if (!pumpRunning) {

      setPump(true);
    }
  }

  else if (commandAction == "stop_pump") {

    if (pumpRunning) {

      setPump(false);
    }

    manualPumpOff = true;
    manualPumpStop = millis();
  }

  else if (commandAction == "light_on" ||
           commandAction == "light_off") {

    lightOn = commandAction == "light_on";

    manualLight = lightOn ? 1 : 0;
    manualLightStart = millis();

    digitalWrite(
      LED_PIN,
      lightOn ? HIGH : LOW
    );
  }

  else {

    return false;
  }

  Serial.println(
    "Dashboard command accepted: " + commandAction
  );

  return true;
}

// =====================================
// FIREBASE RESPONSE - FIXED
// =====================================

void cloudResult(AsyncResult &r) {

  String task = r.uid();

  if (r.isEvent()) {

    Serial.println(
      "Firebase Event: " + r.eventLog().message()
    );
  }

  if (r.isDebug()) {

    Serial.println(
      "Firebase Debug: " + r.debug()
    );
  }

  if (r.isError()) {

    Serial.printf(
      "Firebase %s: %s\n",
      task.c_str(),
      r.error().message().c_str()
    );

    cloudBusy = false;

    if (task == "telemetry" && lastRFID.length()) {

      rfidTelemetryPending = true;
    }

    return;
  }

  if (!r.available()) return;

  Serial.println("Firebase response: " + task);
  if (task != "commands") {
  Serial.println(r.c_str());
}

  cloudBusy = false;

  if (task == "claim") {

    writeCommandStatus(
      executeDashboardCommand()
      ? "completed"
      : "failed"
    );
  }

  else if (task == "commands") {

    JsonDocument doc;

    if (deserializeJson(doc, r.c_str())) {

      Serial.println("Command JSON parse error");

      return;
    }

    JsonObject obj = doc.as<JsonObject>();

    uint64_t oldest = UINT64_MAX;

    String selected;

    for (JsonPair entry : obj) {

      JsonObject cmd =
          entry.value().as<JsonObject>();

      if (String(cmd["status"] | "") != "pending") {

        continue;
      }

      uint64_t created =
          cmd["createdAt"].as<uint64_t>();

      if (created < oldest) {

        oldest = created;
        selected = entry.key().c_str();
      }
    }

    if (!selected.length()) return;

    commandPath =
        String(COMMANDS) + "/" + selected;

    commandAction =
        doc[selected]["action"] | "";

    uint64_t now = epochMs();

    if (!oldest ||
        oldest > now + 5000 ||
        now > oldest + 30000) {

      writeCommandStatus("failed");

      return;
    }

    cloudBusy = true;

    cloudDB.set<String>(
      cloudClient,
      commandPath + "/status",
      String("processing"),
      cloudResult,
      "claim"
    );
  }
}

// =====================================
// SEND LIVE WEBSITE DATA
// =====================================

void sendCloudTelemetry() {

  JsonDocument doc;

  doc["foodDistance"] = foodDistance;
  doc["waterLevel"] = waterLevel;
  doc["ldrValue"] = ldrValue;

  doc["feederOpen"] = feederOpen;
  doc["pumpRunning"] = pumpRunning;

  doc["pumpTimeout"] = pumpTimedOut;
  doc["feederTimeout"] = feederTimedOut;

  doc["lightOn"] = lightOn;
  doc["flame"] = previousFlame;

  // RFID-based intrusion status

  doc["intrusion"] = rfidIntruderAlert;

  doc["rfidUid"] = lastRFID;
  doc["rfidAuthorized"] = lastRFIDAuthorized;

  doc["rfidLastScan"] =
      lastRFID.length()
      ? epochMs() -
        (uint64_t)(millis() - rfidScanMillis)
      : 0ULL;

  doc["updatedAt"][".sv"] = "timestamp";

  String payload;

  serializeJson(doc, payload);

  cloudBusy = true;

  cloudDB.set<object_t>(
    cloudClient,
    TELEMETRY,
    object_t(payload.c_str()),
    cloudResult,
    "telemetry"
  );
}

// =====================================
// FIREBASE DATABASE LOOP COMPATIBILITY
// =====================================

// Older FirebaseClient versions require
// a separate database loop.


// =====================================
// FIREBASE LOOP - UPDATED
// =====================================

void cloudLoop() {

  static unsigned long lastDebug = 0;

  if (millis() - lastDebug >= 5000) {

    lastDebug = millis();

    Serial.print("WiFi Connected: ");
    Serial.println(WiFi.status() == WL_CONNECTED);

    Serial.print("Firebase Started: ");
    Serial.println(cloudStarted);

    Serial.print("Firebase Ready: ");
    Serial.println(cloudApp.ready());

    Serial.print("Cloud Busy: ");
    Serial.println(cloudBusy);
    Serial.print("Free Heap: ");
Serial.println(ESP.getFreeHeap());

Serial.print("WiFi RSSI: ");
Serial.println(WiFi.RSSI());

  }

  if (!cloudStarted) {

    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    if (time(nullptr) < 1700000000) {
        static unsigned long lastTimeCheck = 0;

        if (millis() - lastTimeCheck >= 5000) {
            lastTimeCheck = millis();
            Serial.println("WAITING FOR TIME SYNC");
        }
        return;
    }

    cloudTLS.setClient(&cloudTCP);
cloudTLS.setCACert(FIREBASE_ROOT_CA);
cloudTLS.setBufferSizes(4096, 1024);

    initializeApp(
      cloudClient,
      cloudApp,
      getAuth(cloudAuth),
      cloudAuthResult,
      "auth"
    );

    cloudApp.getApp<RealtimeDatabase>(cloudDB);

    cloudDB.url(FIREBASE_DATABASE_URL);

    cloudStarted = true;

    Serial.println("Firebase initialized");
  }

  // Process Firebase authentication

  cloudApp.loop();
cloudDB.loop();
if (cloudBusy && cloudClient.taskCount() == 0) {
  cloudBusy = false;
  Serial.println("CLOUD BUSY RESET");
}

  if (!cloudApp.ready() ||
      WiFi.status() != WL_CONNECTED ||
      cloudBusy ||
      millis() - cloudLast < 1500) {

    return;
  }

  cloudLast = millis();

  // RFID scan gets priority

  if (rfidTelemetryPending ||
      (cloudPhase++ % 2) == 0) {

    rfidTelemetryPending = false;

    sendCloudTelemetry();
  }

  else {

    cloudBusy = true;

    cloudDB.get(
      cloudClient,
      COMMANDS,
      cloudResult,
      false,
      "commands"
    );
  }
}

// =====================================
// SETUP
// =====================================

void setup() {

  Serial.begin(115200);
  Serial.print("ESP32 SDK: ");
Serial.println(ESP.getSdkVersion());

#ifdef FIREBASE_CLIENT_VERSION
Serial.print("FirebaseClient Version: ");
Serial.println(FIREBASE_CLIENT_VERSION);
#endif

  #ifdef FIREBASE_CLIENT_VERSION
  Serial.printf(
    "Firebase Client v%s\n",
    FIREBASE_CLIENT_VERSION
  );
  #endif

  delay(1000);

  // Ultrasonic

  pinMode(FEEDER_TRIG, OUTPUT);
  pinMode(FEEDER_ECHO, INPUT);

  digitalWrite(FEEDER_TRIG, LOW);

  // Sensors

  pinMode(WATER_SENSOR_PIN, INPUT);
pinMode(LDR_PIN, INPUT);
pinMode(FLAME_PIN, INPUT);
pinMode(IR_PIN, INPUT_PULLUP);

  // Outputs

  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, BUZZER_OFF);

  // Relay OFF at startup

  digitalWrite(RELAY_PIN, RELAY_OFF);

  pinMode(RELAY_PIN, OUTPUT_OPEN_DRAIN);

  digitalWrite(RELAY_PIN, RELAY_OFF);

  // Servo

  feederServo.setPeriodHertz(50);

  feederServo.attach(
    SERVO_PIN, 500, 2400
  );

  feederServo.write(CLOSED_ANGLE);

  // RFID

  SPI.begin(
    RFID_SCK_PIN,
    RFID_MISO_PIN,
    RFID_MOSI_PIN,
    RFID_SS_PIN
  );

  rfid.PCD_Init();

  delay(200);

  rfid.PCD_AntennaOn();

  rfid.PCD_SetAntennaGain(
    MFRC522::RxGain_max
  );

  Serial.println("RFID INITIALIZED");

  rfid.PCD_DumpVersionToSerial();

  // WiFi

  WiFi.mode(WIFI_STA);
WiFi.setSleep(false);
WiFi.begin(ssid, pass);

Serial.println("Connecting to WiFi...");

unsigned long wifiStart = millis();

while (WiFi.status() != WL_CONNECTED &&
       millis() - wifiStart < 20000) {

  delay(500);
  Serial.print(".");
}

if (WiFi.status() == WL_CONNECTED) {
  Serial.println("\nWIFI CONNECTED");
  Serial.println(WiFi.localIP());
} else {
  Serial.println("\nWIFI CONNECTION FAILED");
}
  

  configTime(0, 0,
           "pool.ntp.org",
           "time.google.com",
           "time.nist.gov");

  // Blynk

  if (USE_BLYNK) {

    Blynk.config(BLYNK_AUTH_TOKEN);
  }

  // Timers

  timer.setInterval(1000L, checkFood);
  timer.setInterval(1500L, checkWater);
  timer.setInterval(1500L, checkLight);
  timer.setInterval(200L, checkFlame);

  timer.setInterval(1000L, sendBlynkData);
  timer.setInterval(10000L, maintainConnection);

  Serial.println(
    "SMART ANIMAL HUSBANDRY STARTED"
  );

  Serial.println(
  "IR + RFID SECURITY ACTIVE"
);
}

// =====================================
// LOOP
// =====================================

void loop() {

  if (Blynk.connected()) {
    Blynk.run();
  }
  cloudLoop();
maintainConnection();

  timer.run();

  checkRFID();
  checkIR();
}