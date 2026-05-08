#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ThingSpeak.h>

// ===== WIFI =====
const char* ssid = "Your_WIFI";
const char* password = "Password";

// ===== THINGSPEAK =====
unsigned long channelID = 3285993;
const char* writeAPIKey = "API_KEY";

WiFiClient client;
ESP8266WebServer server(80);

// ===== PINS =====
#define IN1 D1
#define IN2 D5
#define FLOW_FILL D2
#define FLOW_USE D6

// ===== VARIABLES =====
volatile int pulseFill = 0;
volatile int pulseUse = 0;

float filledLitres = 0;
float usedLitres = 0;
float targetLitres = 0;

unsigned long lastCalc = 0;
unsigned long lastTS = 0;

//CALIBRATION
float calibrationFactor = 1.26;

// ===== STATE =====
bool filling = false;
bool lastFillingState = false;

// ===== INTERRUPTS =====
void IRAM_ATTR countFill() {
  pulseFill++;
}

void IRAM_ATTR countUse() {
  pulseUse++;
}

// ===== WEB =====
void handleRoot() {
  String html = "<html><body>";
  html += "<h2>Water Control</h2>";
  html += "<form action='/set'>";
  html += "Enter Litres: <input name='litres' type='number' step='0.1'>";
  html += "<input type='submit' value='Start'>";
  html += "</form>";

  html += "<br><b>Target:</b> " + String(targetLitres);
  html += "<br><b>Filled:</b> " + String(filledLitres);
  html += "<br><b>Used:</b> " + String(usedLitres);

  html += "</body></html>";

  server.send(200, "text/html", html);
}

void handleSet() {
  if (server.hasArg("litres")) {
    targetLitres = server.arg("litres").toFloat();

    filledLitres = 0;
    usedLitres = 0;
    pulseFill = 0;
    pulseUse = 0;

    filling = true;

    Serial.println("\n=== NEW TARGET ===");
    Serial.println(targetLitres);
  }
  server.sendHeader("Location", "/");
  server.send(303);
}

// ===== SETUP =====
void setup() {
  Serial.begin(115200);

  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);

  digitalWrite(IN1, LOW);
  digitalWrite(IN2, LOW);

  pinMode(FLOW_FILL, INPUT_PULLUP);
  pinMode(FLOW_USE, INPUT_PULLUP);

  attachInterrupt(digitalPinToInterrupt(FLOW_FILL), countFill, FALLING);
  attachInterrupt(digitalPinToInterrupt(FLOW_USE), countUse, FALLING);

  // WIFI
  WiFi.begin(ssid, password);
  Serial.print("Connecting");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nConnected!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  ThingSpeak.begin(client);

  server.on("/", handleRoot);
  server.on("/set", handleSet);
  server.begin();
}

// ===== LOOP =====
void loop() {

  server.handleClient();

  unsigned long now = millis();

  // ===== FLOW CALCULATION =====
  if (now - lastCalc > 1000) {
    lastCalc = now;

    noInterrupts();
    int pulsesFill = pulseFill;
    int pulsesUse  = pulseUse;
    pulseFill = 0;
    pulseUse = 0;
    interrupts();

    bool updated = false;

    // 🔥 NOISE FILTER
    if (pulsesFill > 5) {
      float flowFill = pulsesFill / calibrationFactor;
      filledLitres += (flowFill / 60.0);
      updated = true;
    }

    if (pulsesUse > 5) {
      float flowUse = pulsesUse / calibrationFactor;
      usedLitres += (flowUse / 60.0);
      updated = true;
    }

    // 🔥 PRINT ONLY WHEN NEEDED
    if (updated || filling) {
      Serial.print("Filled: ");
      Serial.print(filledLitres);
      Serial.print(" | Used: ");
      Serial.println(usedLitres);
    }
  }

  // ===== PUMP CONTROL =====
  if (filling && filledLitres < (targetLitres + 0.05)) {
    digitalWrite(IN1, HIGH);
    digitalWrite(IN2, LOW);
  } else {
    digitalWrite(IN1, LOW);
    digitalWrite(IN2, LOW);
    filling = false;
  }

  // ===== STATE CHANGE PRINT =====
  if (filling != lastFillingState) {
    Serial.println(filling ? "Pump STARTED" : "Pump STOPPED");
    lastFillingState = filling;
  }

  // ===== THINGSPEAK =====
  if (now - lastTS > 15000) {
    lastTS = now;

    ThingSpeak.setField(1, filledLitres);
    ThingSpeak.setField(2, usedLitres);

    int status = ThingSpeak.writeFields(channelID, writeAPIKey);

    if (status == 200) {
      Serial.println("ThingSpeak Updated");
    } else {
      Serial.println("ThingSpeak Error");
    }
  }
}