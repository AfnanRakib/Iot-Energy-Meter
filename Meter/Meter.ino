#include <WiFi.h>
#include <FirebaseESP32.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WebServer.h>
#include <time.h>
#include <math.h>

// WiFi Configuration
#define WIFI_SSID "Den Den Mushi"
#define WIFI_PASSWORD "Abcd1234"

// Firebase Configuration
#define USER_EMAIL_PRIMARY "Meter1@gmail.com"
#define USER_PASSWORD_PRIMARY "Meter1"
#define USER_EMAIL_SECONDARY "Meter2@gmail.com"
#define USER_PASSWORD_SECONDARY "Meter2"
#define API_KEY "AIzaSyAqqIyUBInXKoUjBrr_6VZMJoCFT5lKmoc"
#define DATABASE_URL "https://bd-electricity-default-rtdb.asia-southeast1.firebasedatabase.app/"

// Meter identities for dual sensor setup (single ESP32)
#define METER_1_ID "meter1"
#define METER_2_ID "meter2"

// OLED Display Configuration
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

// ACS712 Sensor Configuration (two sensors)
const int sensorPin1 = 34;
const int sensorPin2 = 35;

// Set sensitivity by sensor model:
// ACS712-05B: 0.185, ACS712-20A: 0.100, ACS712-30A: 0.066 (V/A)
const float sensitivityMeter1 = 0.185;
const float sensitivityMeter2 = 0.185;

const float vref = 3.3;
const int adcMax = 4095;

// Calibration and filtering
const int calibrationSamples = 2000;
const int measurementSamples = 1000;
const float currentFilterAlpha = 0.2;   // 0..1, higher = faster, lower = smoother
const float currentNoiseFloormA = 20.0; // readings below this are treated as zero

// Optional per-meter calibration factor (adjust after known-load testing)
const float meter1CurrentCalibrationFactor = 1.0;
const float meter2CurrentCalibrationFactor = 1.0;

// Power Calculation Constants (for kWh conversion)
const float VOLTAGE_SUPPLY = 3.0;  // Battery demo supply voltage in volts
const float RATE_PER_UNIT = 8.0;    // Cost per kWh in currency

float zeroPoint1 = 0;
float zeroPoint2 = 0;
float filteredCurrent1mA = 0;
float filteredCurrent2mA = 0;

// Firebase Objects
FirebaseData firebaseData;
FirebaseJson json;
FirebaseConfig config;
FirebaseAuth auth;
const String firebaseMeter1Path = String("/Reading/") + METER_1_ID;
const String firebaseMeter2Path = String("/Reading/") + METER_2_ID;

// Web Server
WebServer server(80);

// OLED Display Object
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// Electricity Bill Structure
struct ElectricityBill {
  float currentReading;      // Current mA
  float currentVoltage;      // Current voltage
  float totalUnits;          // Total units consumed (kWh)
  unsigned long lastPaymentTime;
  float lastPaymentAmount;
  unsigned long lastPaymentUnits;
  unsigned long currentSessionTime;
  float current24hUsage;
  float current7daysUsage;
  float current30daysUsage;
};

ElectricityBill meter1;
ElectricityBill meter2;
ElectricityBill meter;

// Time tracking
unsigned long lastReadingTime = 0;
unsigned long sessionStartTime = 0;

void showStatusWithIP(const String &line1, const String &line2 = "") {
    display.clearDisplay();
    display.setCursor(0, 0);
    display.print("IP: ");
    display.println(WiFi.localIP().toString().c_str());
    display.println("================");
    display.println(line1);
    if (line2.length() > 0) {
        display.println(line2);
    }
    display.display();
}

void setFirebaseUserAuth(const char* email, const char* password) {
    auth.user.email = email;
    auth.user.password = password;
}

bool waitForFirebaseReady(int maxAttempts, int delayMs) {
    int attempts = 0;
    while (!Firebase.ready() && attempts < maxAttempts) {
        delay(delayMs);
        attempts++;
    }
    return Firebase.ready();
}

void initializeMeter(ElectricityBill &meterRef) {
    meterRef.currentReading = 0.0;
    meterRef.currentVoltage = 0.0;
    meterRef.totalUnits = 0.0;
    meterRef.lastPaymentTime = 0;
    meterRef.lastPaymentAmount = 0.0;
    meterRef.lastPaymentUnits = 0;
    meterRef.currentSessionTime = 0;
    meterRef.current24hUsage = 0.0;
    meterRef.current7daysUsage = 0.0;
    meterRef.current30daysUsage = 0.0;
}

float calibrateSensorZeroPoint(int pin) {
    float sum = 0;

    for (int i = 0; i < calibrationSamples; i++) {
        int raw = analogRead(pin);
        float voltage = (raw / (float)adcMax) * vref;
        sum += voltage;
        delay(2);
    }

    return sum / calibrationSamples;
}

void readSensorMetrics(
    int pin,
    float zeroPoint,
    float sensitivity,
    float calibrationFactor,
    float &currentmA,
    float &avgVoltage,
    float &powerWatts
) {
    float sumVoltage = 0;
    float sumSquaredDiff = 0;

    for (int i = 0; i < measurementSamples; i++) {
        int raw = analogRead(pin);
        float voltage = (raw / (float)adcMax) * vref;
        float diff = voltage - zeroPoint;
        sumVoltage += voltage;
        sumSquaredDiff += (diff * diff);
    }

    avgVoltage = sumVoltage / measurementSamples;
    float rmsDiffVoltage = sqrt(sumSquaredDiff / measurementSamples);
    float currentA = (rmsDiffVoltage / sensitivity) * calibrationFactor;
    currentmA = currentA * 1000.0;

    if (currentmA < currentNoiseFloormA) {
        currentmA = 0.0;
        currentA = 0.0;
    }

    powerWatts = VOLTAGE_SUPPLY * currentA;
}

void setup() {
  Serial.begin(115200);
  delay(2000);

  // Initialize OLED Display
  if(!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Initializing...");
  display.display();

    // Initialize meter structures
    initializeMeter(meter1);
    initializeMeter(meter2);
    initializeMeter(meter);
  
  sessionStartTime = millis();
  lastReadingTime = millis();

  // Connect to WiFi
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to WiFi");
  display.println("WiFi connecting...");
  display.display();
  
  int wifiAttempts = 0;
  while (WiFi.status() != WL_CONNECTED && wifiAttempts < 20) {
    Serial.print(".");
    delay(300);
    wifiAttempts++;
  }
  
  Serial.println("\nWiFi connected");
  display.println("WiFi connected!");
  display.println(WiFi.localIP().toString().c_str());
  display.display();
  delay(1000);

  // Configure Firebase
  config.api_key = API_KEY;
  config.database_url = DATABASE_URL;
    setFirebaseUserAuth(USER_EMAIL_PRIMARY, USER_PASSWORD_PRIMARY);

  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);

    // Wait for Firebase authentication (try primary account first)
    showStatusWithIP("Firebase login...");

    bool firebaseAuthenticated = waitForFirebaseReady(20, 100);

    if (!firebaseAuthenticated) {
        Serial.println("Primary Firebase login failed, trying Meter 2 account...");
        showStatusWithIP("Retrying Meter2...");

        setFirebaseUserAuth(USER_EMAIL_SECONDARY, USER_PASSWORD_SECONDARY);
        Firebase.begin(&config, &auth);
        Firebase.reconnectWiFi(true);

        firebaseAuthenticated = waitForFirebaseReady(20, 100);
  }

    if (firebaseAuthenticated) {
        Serial.println("Firebase logged in successfully");
    } else {
        Serial.println("Firebase login failed for both Meter 1 and Meter 2 accounts");
    }
    Serial.print("Uploading Meter 1 to Firebase path: ");
    Serial.println(firebaseMeter1Path);
    Serial.print("Uploading Meter 2 to Firebase path: ");
    Serial.println(firebaseMeter2Path);
    showStatusWithIP("Firebase ready!");
  delay(1000);

  // Setup Web Server Routes
  server.on("/", handleRoot);
  server.on("/api/data", handleApiData);
  server.on("/api/filter", handleApiFilter);
  server.on("/api/payment", handleApiPayment);
  server.begin();
  Serial.println("Web server started on port 80");
    showStatusWithIP("Web server ready!");
  delay(1000);

    // Calibrate ACS712 Sensors
    showStatusWithIP("Calibrating M1...", "Keep LED OFF");
  
    Serial.println("Calibrating Meter 1... Keep LED OFF");
    zeroPoint1 = calibrateSensorZeroPoint(sensorPin1);

    showStatusWithIP("Calibrating M2...", "Keep LED OFF");

    Serial.println("Calibrating Meter 2... Keep LED OFF");
    zeroPoint2 = calibrateSensorZeroPoint(sensorPin2);

    Serial.print("Meter 1 Zero Voltage: ");
    Serial.println(zeroPoint1, 4);
    Serial.print("Meter 2 Zero Voltage: ");
    Serial.println(zeroPoint2, 4);
  Serial.println("Calibration Done!");
  
    display.clearDisplay();
    display.setCursor(0, 0);
    display.print("IP: ");
    display.println(WiFi.localIP().toString().c_str());
    display.println("================");
    display.print("M1 Zero: ");
    display.print(zeroPoint1, 3);
    display.println("V");
    display.print("M2 Zero: ");
    display.print(zeroPoint2, 3);
  display.println("V");
  display.println("Calibration Done!");
  display.display();
  delay(2000);
}

void loop() {
  // Handle web server requests
  server.handleClient();

    float meter1CurrentmA = 0.0;
    float meter1Voltage = 0.0;
    float meter1PowerWatts = 0.0;
    float meter2CurrentmA = 0.0;
    float meter2Voltage = 0.0;
    float meter2PowerWatts = 0.0;

    readSensorMetrics(sensorPin1, zeroPoint1, sensitivityMeter1, meter1CurrentCalibrationFactor, meter1CurrentmA, meter1Voltage, meter1PowerWatts);
    readSensorMetrics(sensorPin2, zeroPoint2, sensitivityMeter2, meter2CurrentCalibrationFactor, meter2CurrentmA, meter2Voltage, meter2PowerWatts);

    filteredCurrent1mA = (currentFilterAlpha * meter1CurrentmA) + ((1.0 - currentFilterAlpha) * filteredCurrent1mA);
    filteredCurrent2mA = (currentFilterAlpha * meter2CurrentmA) + ((1.0 - currentFilterAlpha) * filteredCurrent2mA);

    meter1CurrentmA = filteredCurrent1mA;
    meter2CurrentmA = filteredCurrent2mA;

    meter1PowerWatts = VOLTAGE_SUPPLY * (meter1CurrentmA / 1000.0);
    meter2PowerWatts = VOLTAGE_SUPPLY * (meter2CurrentmA / 1000.0);

    meter1.currentReading = meter1CurrentmA;
    meter1.currentVoltage = meter1Voltage;
    meter2.currentReading = meter2CurrentmA;
    meter2.currentVoltage = meter2Voltage;
  
  // Calculate energy consumed since last reading (in kWh)
  unsigned long currentTime = millis();
  unsigned long timeDiff = currentTime - lastReadingTime;
  float hours = timeDiff / 3600000.0;  // Convert ms to hours
    float meter1EnergyKwh = (meter1PowerWatts / 1000.0) * hours;
    float meter2EnergyKwh = (meter2PowerWatts / 1000.0) * hours;
  
  // Add to total and time-based usage
    meter1.totalUnits += meter1EnergyKwh;
    meter1.current24hUsage += meter1EnergyKwh;
    meter1.current7daysUsage += meter1EnergyKwh;
    meter1.current30daysUsage += meter1EnergyKwh;

    meter2.totalUnits += meter2EnergyKwh;
    meter2.current24hUsage += meter2EnergyKwh;
    meter2.current7daysUsage += meter2EnergyKwh;
    meter2.current30daysUsage += meter2EnergyKwh;

    // Combined meter summary (keeps existing local web dashboard compatibility)
    meter.currentReading = meter1.currentReading + meter2.currentReading;
    meter.currentVoltage = (meter1.currentVoltage + meter2.currentVoltage) / 2.0;
    meter.totalUnits = meter1.totalUnits + meter2.totalUnits;
    meter.current24hUsage = meter1.current24hUsage + meter2.current24hUsage;
    meter.current7daysUsage = meter1.current7daysUsage + meter2.current7daysUsage;
    meter.current30daysUsage = meter1.current30daysUsage + meter2.current30daysUsage;

    float totalPowerWatts = meter1PowerWatts + meter2PowerWatts;
  
  lastReadingTime = currentTime;

  // Display on Serial Monitor
    Serial.print("M1 Current: ");
    Serial.print(meter1CurrentmA, 2);
    Serial.print(" mA | M2 Current: ");
    Serial.print(meter2CurrentmA, 2);
    Serial.print(" mA | Total Power: ");
    Serial.print(totalPowerWatts, 2);
    Serial.print(" W | Total Units: ");
  Serial.print(meter.totalUnits, 4);
  Serial.println(" kWh");

  // Display on OLED Screen
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  
  // Display IP Address at top
  display.print("IP: ");
  display.println(WiFi.localIP().toString().c_str());
  display.println("================");
  
  // Display Readings
  display.setTextSize(1);
    display.print("M1 I: ");
    display.print(meter1CurrentmA, 1);
  display.println(" mA");

    display.print("M2 I: ");
    display.print(meter2CurrentmA, 1);
    display.println(" mA");
  
    display.print("Pwr Tot: ");
    display.print(totalPowerWatts, 1);
  display.println(" W");
  
    display.print("kWh Tot: ");
  display.print(meter.totalUnits, 3);
  display.println(" kWh");
  
  display.display();

  // Send data to Firebase every 5 seconds
  static unsigned long lastFirebaseSend = 0;
  if (currentTime - lastFirebaseSend > 5000) {
    lastFirebaseSend = currentTime;
    
        // Upload Meter 1
        json.clear();
        json.set("/currentReading", meter1.currentReading);
        json.set("/currentVoltage", meter1.currentVoltage);
        json.set("/powerWatts", meter1PowerWatts);
        json.set("/totalUnits", meter1.totalUnits);
        json.set("/lastUpdateTime", currentTime);
        json.set("/current24hUsage", meter1.current24hUsage);
        json.set("/current7daysUsage", meter1.current7daysUsage);
        json.set("/current30daysUsage", meter1.current30daysUsage);
        json.set("/lastPaymentTime", meter1.lastPaymentTime);
        json.set("/lastPaymentAmount", meter1.lastPaymentAmount);
        json.set("/lastPaymentUnits", meter1.lastPaymentUnits);

        if (Firebase.updateNode(firebaseData, firebaseMeter1Path.c_str(), json)) {
            Serial.println("Meter 1 data sent to Firebase");
        } else {
            Serial.print("Meter 1 Firebase Error: ");
            Serial.println(firebaseData.errorReason());
        }

        // Upload Meter 2
        json.clear();
        json.set("/currentReading", meter2.currentReading);
        json.set("/currentVoltage", meter2.currentVoltage);
        json.set("/powerWatts", meter2PowerWatts);
        json.set("/totalUnits", meter2.totalUnits);
        json.set("/lastUpdateTime", currentTime);
        json.set("/current24hUsage", meter2.current24hUsage);
        json.set("/current7daysUsage", meter2.current7daysUsage);
        json.set("/current30daysUsage", meter2.current30daysUsage);
        json.set("/lastPaymentTime", meter2.lastPaymentTime);
        json.set("/lastPaymentAmount", meter2.lastPaymentAmount);
        json.set("/lastPaymentUnits", meter2.lastPaymentUnits);

        if (Firebase.updateNode(firebaseData, firebaseMeter2Path.c_str(), json)) {
            Serial.println("Meter 2 data sent to Firebase");
    } else {
            Serial.print("Meter 2 Firebase Error: ");
      Serial.println(firebaseData.errorReason());
    }
  }

  delay(1000);
}

// ==================== WEB SERVER HANDLERS ====================

void handleRoot() {
  String html = getHtmlDashboard();
  server.send(200, "text/html", html);
}

ElectricityBill* getMeterBySelection(String meterName) {
    meterName.toLowerCase();
    if (meterName == "meter1") {
        return &meter1;
    }
    if (meterName == "meter2") {
        return &meter2;
    }
    return &meter;
}

String normalizeMeterName(String meterName) {
    meterName.toLowerCase();
    if (meterName == "meter1" || meterName == "meter2") {
        return meterName;
    }
    return "combined";
}

void handleApiData() {
    String meterName = normalizeMeterName(server.arg("meter"));
    ElectricityBill* selectedMeter = getMeterBySelection(meterName);
    float billAmount = selectedMeter->totalUnits * RATE_PER_UNIT;
    float pendingAmount = billAmount - selectedMeter->lastPaymentAmount;
  
  String json = "{";
    json += "\"meter\":\"" + meterName + "\",";
    json += "\"currentReading\":" + String(selectedMeter->currentReading, 2) + ",";
    json += "\"currentVoltage\":" + String(selectedMeter->currentVoltage, 3) + ",";
    json += "\"totalUnits\":" + String(selectedMeter->totalUnits, 4) + ",";
  json += "\"totalBillAmount\":" + String(billAmount, 2) + ",";
    json += "\"lastPaymentAmount\":" + String(selectedMeter->lastPaymentAmount, 2) + ",";
    json += "\"lastPaymentUnits\":" + String(selectedMeter->lastPaymentUnits, 4) + ",";
  json += "\"pendingAmount\":" + String(pendingAmount, 2) + ",";
  json += "\"ratePerUnit\":" + String(RATE_PER_UNIT, 2) + ",";
    json += "\"lastPaymentTime\":" + String(selectedMeter->lastPaymentTime) + ",";
    json += "\"current24hUsage\":" + String(selectedMeter->current24hUsage, 4) + ",";
    json += "\"current7daysUsage\":" + String(selectedMeter->current7daysUsage, 4) + ",";
    json += "\"current30daysUsage\":" + String(selectedMeter->current30daysUsage, 4);
  json += "}";
  
  server.send(200, "application/json", json);
}

void handleApiFilter() {
  String filter = server.arg("type");  // "24h", "7d", "30d"
    String meterName = normalizeMeterName(server.arg("meter"));
    ElectricityBill* selectedMeter = getMeterBySelection(meterName);
  float usage = 0.0;
  
  if (filter == "24h") {
        usage = selectedMeter->current24hUsage;
  } else if (filter == "7d") {
        usage = selectedMeter->current7daysUsage;
  } else if (filter == "30d") {
        usage = selectedMeter->current30daysUsage;
  }
  
  float cost = usage * RATE_PER_UNIT;
  
  String json = "{";
    json += "\"meter\":\"" + meterName + "\",";
  json += "\"type\":\"" + filter + "\",";
  json += "\"usage\":" + String(usage, 4) + ",";
  json += "\"cost\":" + String(cost, 2);
  json += "}";
  
  server.send(200, "application/json", json);
}

void handleApiPayment() {
  if (server.method() == HTTP_POST) {
    float paymentAmount = server.arg("amount").toFloat();
        String meterName = normalizeMeterName(server.arg("meter"));
        ElectricityBill* selectedMeter = getMeterBySelection(meterName);
    
        selectedMeter->lastPaymentAmount = paymentAmount;
        selectedMeter->lastPaymentTime = millis();
        selectedMeter->lastPaymentUnits = selectedMeter->totalUnits;
    
        String json = "{\"status\":\"success\",\"message\":\"Payment recorded\",\"meter\":\"" + meterName + "\",\"amount\":" + String(paymentAmount, 2) + "}";
    server.send(200, "application/json", json);
  } else {
    server.send(405, "application/json", "{\"status\":\"error\",\"message\":\"Method not allowed\"}");
  }
}

String getHtmlDashboard() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Electricity Meter Dashboard</title>
    <style>
        * {
            margin: 0;
            padding: 0;
            box-sizing: border-box;
        }
        
        body {
            font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif;
            background: linear-gradient(135deg, #667eea 0%, #764ba2 100%);
            min-height: 100vh;
            padding: 20px;
        }
        
        .container {
            max-width: 1200px;
            margin: 0 auto;
        }
        
        header {
            text-align: center;
            color: white;
            margin-bottom: 30px;
        }
        
        h1 {
            font-size: 2.5em;
            margin-bottom: 10px;
            text-shadow: 2px 2px 4px rgba(0,0,0,0.3);
        }
        
        .grid {
            display: grid;
            grid-template-columns: repeat(auto-fit, minmax(300px, 1fr));
            gap: 20px;
            margin-bottom: 30px;
        }
        
        .card {
            background: white;
            border-radius: 15px;
            padding: 20px;
            box-shadow: 0 10px 30px rgba(0,0,0,0.2);
            transition: transform 0.3s ease;
        }
        
        .card:hover {
            transform: translateY(-5px);
        }
        
        .card h2 {
            color: #667eea;
            font-size: 1.2em;
            margin-bottom: 15px;
            border-bottom: 2px solid #667eea;
            padding-bottom: 10px;
        }
        
        .card-content {
            font-size: 1.8em;
            font-weight: bold;
            color: #333;
            margin-bottom: 10px;
        }
        
        .card-unit {
            font-size: 0.9em;
            color: #999;
            margin-bottom: 15px;
        }
        
        .card-detail {
            font-size: 0.9em;
            color: #666;
            line-height: 1.6;
        }
        
        .filter-section {
            background: white;
            border-radius: 15px;
            padding: 20px;
            margin-bottom: 30px;
            box-shadow: 0 10px 30px rgba(0,0,0,0.2);
        }
        
        .filter-section h2 {
            color: #667eea;
            margin-bottom: 15px;
        }
        
        .filter-buttons {
            display: flex;
            gap: 10px;
            flex-wrap: wrap;
        }
        
        button {
            background: #667eea;
            color: white;
            border: none;
            padding: 10px 20px;
            border-radius: 8px;
            cursor: pointer;
            font-size: 1em;
            transition: background 0.3s ease;
        }
        
        button:hover {
            background: #764ba2;
        }
        
        button.active {
            background: #764ba2;
        }
        
        .chart-container {
            background: white;
            border-radius: 15px;
            padding: 20px;
            box-shadow: 0 10px 30px rgba(0,0,0,0.2);
            margin-bottom: 30px;
        }
        
        .payment-section {
            background: white;
            border-radius: 15px;
            padding: 20px;
            box-shadow: 0 10px 30px rgba(0,0,0,0.2);
            margin-bottom: 30px;
        }
        
        .payment-section h2 {
            color: #667eea;
            margin-bottom: 15px;
        }
        
        .payment-form {
            display: flex;
            gap: 10px;
            margin-bottom: 15px;
        }
        
        input {
            flex: 1;
            padding: 10px;
            border: 1px solid #ddd;
            border-radius: 8px;
            font-size: 1em;
        }
        
        .status-badge {
            display: inline-block;
            padding: 5px 15px;
            border-radius: 20px;
            font-size: 0.9em;
            font-weight: bold;
        }
        
        .status-active {
            background: #d4edda;
            color: #155724;
        }
        
        .status-warning {
            background: #fff3cd;
            color: #856404;
        }
        
        .status-danger {
            background: #f8d7da;
            color: #721c24;
        }
    </style>
</head>
<body>
    <div class="container">
        <header>
            <h1>⚡ Electricity Meter Dashboard</h1>
            <p>Real-time Energy Consumption & Billing</p>
        </header>
        
        <div class="grid">
            <div class="card">
                <h2>📊 Current Reading</h2>
                <div class="card-content" id="currentReading">0.00</div>
                <div class="card-unit">mA</div>
                <div class="card-detail">Instantaneous current</div>
            </div>
            
            <div class="card">
                <h2>⚙️ Current Voltage</h2>
                <div class="card-content" id="currentVoltage">0.00</div>
                <div class="card-unit">V</div>
                <div class="card-detail">Supply voltage</div>
            </div>
            
            <div class="card">
                <h2>🔋 Total Units</h2>
                <div class="card-content" id="totalUnits">0.0000</div>
                <div class="card-unit">kWh</div>
                <div class="card-detail">Cumulative consumption</div>
            </div>
            
            <div class="card">
                <h2>💰 Total Bill</h2>
                <div class="card-content" id="totalBill">₹0.00</div>
                <div class="card-unit">INR</div>
                <div class="card-detail" id="billStatus"></div>
            </div>
            
            <div class="card">
                <h2>✅ Last Payment</h2>
                <div class="card-content" id="lastPayment">₹0.00</div>
                <div class="card-unit">INR</div>
                <div class="card-detail" id="paymentDate"></div>
            </div>
            
            <div class="card">
                <h2>⏳ Pending Amount</h2>
                <div class="card-content" id="pendingAmount">₹0.00</div>
                <div class="card-unit">INR</div>
                <div class="card-detail">Amount due</div>
            </div>
        </div>
        
        <div class="filter-section">
            <h2>📈 Usage by Time Period</h2>
            <div style="margin-bottom: 15px;">
                <label for="meterSelector" style="font-weight: 600; color: #333;">Meter View: </label>
                <select id="meterSelector" onchange="changeMeter(this.value)" style="padding: 8px 12px; border: 1px solid #ddd; border-radius: 8px; margin-left: 8px;">
                    <option value="combined" selected>Combined (Meter 1 + Meter 2)</option>
                    <option value="meter1">Meter 1</option>
                    <option value="meter2">Meter 2</option>
                </select>
            </div>
            <div class="filter-buttons">
                <button class="active" data-type="24h" onclick="filterUsage('24h', this)">Last 24 Hours</button>
                <button data-type="7d" onclick="filterUsage('7d', this)">Last 7 Days</button>
                <button data-type="30d" onclick="filterUsage('30d', this)">Last 30 Days</button>
            </div>
            <div style="margin-top: 20px;">
                <div style="font-size: 0.95em; color: #444; margin-bottom: 10px;">
                    Viewing: <strong id="meterViewLabel">Combined (Meter 1 + Meter 2)</strong>
                </div>
                <div style="font-size: 1.5em; color: #667eea; font-weight: bold;">
                    Usage: <span id="filteredUsage">0.0000</span> kWh
                </div>
                <div style="font-size: 1.2em; color: #764ba2; margin-top: 10px;">
                    Estimated Cost: ₹<span id="filteredCost">0.00</span>
                </div>
            </div>
        </div>
        
        <div class="payment-section">
            <h2>💳 Record Payment</h2>
            <div class="payment-form">
                <input type="number" id="paymentAmount" placeholder="Enter payment amount in INR" step="0.01" min="0">
                <button onclick="recordPayment()">Record Payment</button>
            </div>
            <div id="paymentStatus" style="margin-top: 10px;"></div>
        </div>
    </div>
    
    <script>
        let currentFilter = '24h';
        let currentMeter = 'combined';

        function meterLabel(meter) {
            if (meter === 'meter1') return 'Meter 1';
            if (meter === 'meter2') return 'Meter 2';
            return 'Combined (Meter 1 + Meter 2)';
        }

        function changeMeter(meter) {
            currentMeter = meter;
            document.getElementById('meterViewLabel').textContent = meterLabel(currentMeter);
            updateDashboard();
        }
        
        function updateDashboard() {
            fetch('/api/data?meter=' + encodeURIComponent(currentMeter))
                .then(response => response.json())
                .then(data => {
                    document.getElementById('currentReading').textContent = data.currentReading.toFixed(2);
                    document.getElementById('currentVoltage').textContent = data.currentVoltage.toFixed(2);
                    document.getElementById('totalUnits').textContent = data.totalUnits.toFixed(4);
                    document.getElementById('totalBill').textContent = '₹' + data.totalBillAmount.toFixed(2);
                    document.getElementById('lastPayment').textContent = '₹' + data.lastPaymentAmount.toFixed(2);
                    document.getElementById('pendingAmount').textContent = '₹' + data.pendingAmount.toFixed(2);
                    
                    let statusClass = data.pendingAmount > 0 ? 'status-warning' : 'status-active';
                    document.getElementById('billStatus').innerHTML = 
                        '<span class="' + statusClass + '">' + 
                        (data.pendingAmount > 0 ? 'Amount Due' : 'All Paid') + 
                        '</span>';
                    
                    if (data.lastPaymentTime > 0) {
                        let paymentDate = new Date(parseInt(data.lastPaymentTime)).toLocaleDateString();
                        document.getElementById('paymentDate').textContent = 'Last: ' + paymentDate;
                    }
                    
                    filterUsage(currentFilter);
                })
                .catch(error => console.error('Error:', error));
        }
        
        function filterUsage(type) {
            currentFilter = type;
            
            document.querySelectorAll('.filter-buttons button').forEach(btn => {
                btn.classList.toggle('active', btn.dataset.type === type);
            });
            
            fetch('/api/filter?type=' + type + '&meter=' + encodeURIComponent(currentMeter))
                .then(response => response.json())
                .then(data => {
                    document.getElementById('filteredUsage').textContent = data.usage.toFixed(4);
                    document.getElementById('filteredCost').textContent = data.cost.toFixed(2);
                })
                .catch(error => console.error('Error:', error));
        }
        
        function recordPayment() {
            const amount = document.getElementById('paymentAmount').value;
            
            if (!amount || amount <= 0) {
                alert('Please enter a valid amount');
                return;
            }
            
            fetch('/api/payment', {
                method: 'POST',
                headers: {
                    'Content-Type': 'application/x-www-form-urlencoded',
                },
                body: 'amount=' + amount + '&meter=' + encodeURIComponent(currentMeter)
            })
            .then(response => response.json())
            .then(data => {
                document.getElementById('paymentAmount').value = '';
                document.getElementById('paymentStatus').innerHTML = 
                    '<span class="status-badge status-active">✓ Payment recorded successfully!</span>';
                setTimeout(() => {
                    document.getElementById('paymentStatus').innerHTML = '';
                    updateDashboard();
                }, 2000);
            })
            .catch(error => console.error('Error:', error));
        }
        
        // Update dashboard every 2 seconds
        updateDashboard();
        setInterval(updateDashboard, 2000);
    </script>
</body>
</html>
)rawliteral";
  
  return html;
}
