#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h>
#include <Fonts/FreeSans9pt7b.h>
#include <ArduinoJson.h>

extern "C" {
  #include "qrcode/qrcode.h"
  #include "qrcode/qrcode.c"
}

/*
 * ESP32 Smart Cart System with QR Payment
 * 
 * Buttons:
 * - SCROLL (Pin 19): Scroll through cart items
 * - PLUS (Pin 25): Increase quantity
 * - MINUS (Pin 26): Decrease quantity
 * - PAY (Pin 27): Lock cart and show QR code for payment
 */
 
// ===== OLED CONFIG =====
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_ADDR 0x3C
Adafruit_SH1106G display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
bool oledAvailable = false;

// ===== BUTTONS =====
#define SCROLL_BUTTON_PIN 19
#define PLUS_BUTTON_PIN   25
#define MINUS_BUTTON_PIN  26
#define PAY_BUTTON_PIN    27

// ===== Wi-Fi CONFIG =====
const char* ssid = "realme 12x 5G";
const char* password = "moyemoye";

// ===== BACKEND SERVER =====
const char* backendServer = "PUT_YOUR_RENDER_BACKEND_URL_HERE";

// ===== FRONTEND - For QR Code =====
const char* frontendUrl = "PUT_YOUR_VERCEL_FRONTEND_URL_HERE";

// ===== CART STRUCT =====
struct CartItem {
  String name;
  int quantity;
  int price;
};

CartItem cart[20];
int totalItems = 0;
CartItem currentScan = {"", 0, 0};
int scrollIndex = 0;
unsigned long lastButtonPress = 0;
const int debounceDelay = 200;

// ===== PAYMENT STATE =====
bool cartLocked = false;
String sessionId = "";
String billId = "";
enum PaymentState { NORMAL, SHOWING_QR, WAITING_PAYMENT, PAYMENT_SUCCESS };
PaymentState paymentState = NORMAL;

// ===== POLLING =====
unsigned long lastPollTime = 0;
const int pollInterval = 3000; // Check every 3 seconds

WebServer server(80);

// -------------------------------------------------------
void setup() {
  Serial.begin(115200);
  pinMode(SCROLL_BUTTON_PIN, INPUT_PULLUP);
  pinMode(PLUS_BUTTON_PIN, INPUT_PULLUP);
  pinMode(MINUS_BUTTON_PIN, INPUT_PULLUP);
  pinMode(PAY_BUTTON_PIN, INPUT_PULLUP);

  Serial.println("\n Booting Smart Cart System");

  // ---- OLED init ----
  if (display.begin(OLED_ADDR, true)) {
    oledAvailable = true;
    display.clearDisplay();
    display.setTextColor(SH110X_WHITE);
    display.setFont(&FreeSans9pt7b);
    display.setCursor(0, 20);
    display.println("Connecting WiFi...");
    display.display();
  } else {
    oledAvailable = false;
    Serial.println(" OLED not detected, continuing without display...");
  }

  // ---- Wi-Fi connect ----
  WiFi.begin(ssid, password);
  Serial.print(" Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n WiFi connected!");
  Serial.print(" IP: ");
  Serial.println(WiFi.localIP());

  if (oledAvailable) {
    display.clearDisplay();
    display.setCursor(0, 20);
    display.println("WiFi Connected!");
    display.setCursor(0, 40);
    display.print("IP: ");
    display.println(WiFi.localIP());
    display.display();
    delay(1500);
  }

  // ---- Server routes ----
  server.on("/control", handleControl);
  server.begin();

  Serial.println(" Web server started!");
  updateCartDisplay();
}

// -------------------------------------------------------
void loop() {
  server.handleClient();
  unsigned long now = millis();

  // Poll for payment status when waiting
  if (paymentState == WAITING_PAYMENT && now - lastPollTime > pollInterval) {
    checkPaymentStatus();
    lastPollTime = now;
  }

  // Don't allow cart modification when locked
  if (!cartLocked) {
    if (digitalRead(SCROLL_BUTTON_PIN) == LOW && now - lastButtonPress > debounceDelay) {
      scrollIndex = (scrollIndex + 1) % max(1, totalItems);
      lastButtonPress = now;
      updateCartDisplay();
    }

    if (digitalRead(PLUS_BUTTON_PIN) == LOW && now - lastButtonPress > debounceDelay) {
      if (currentScan.name != "") currentScan.quantity++;
      lastButtonPress = now;
      updateCartDisplay();
    }

    if (digitalRead(MINUS_BUTTON_PIN) == LOW && now - lastButtonPress > debounceDelay) {
      if (currentScan.name != "" && currentScan.quantity > 0) currentScan.quantity--;
      lastButtonPress = now;
      updateCartDisplay();
    }
  }

  // PAY BUTTON (only works in NORMAL state)
  if (digitalRead(PAY_BUTTON_PIN) == LOW && now - lastButtonPress > debounceDelay) {
    lastButtonPress = now;
    if (paymentState == NORMAL) {   //  only allow payment once
      handlePayButton();
    }
  }
}

// -------------------------------------------------------
void handleControl() {
  if (cartLocked) {
    server.send(423, "text/plain", "Cart locked for payment");
    return;
  }

  if (server.hasArg("name") && server.hasArg("price")) {
    String name = server.arg("name");
    int price = server.arg("price").toInt();

    if (currentScan.name == name) {
      currentScan.price = price;
      Serial.printf(" Updated current item: %s (%d)\n", name.c_str(), price);
    } else {
      if (currentScan.name != "") {
        bool found = false;
        for (int i = 0; i < totalItems; i++) {
          if (cart[i].name == currentScan.name) {
            cart[i] = currentScan;
            found = true;
            break;
          }
        }
        if (!found && totalItems < 20) {
          cart[totalItems++] = currentScan;
        }
      }

      currentScan.name = name;
      currentScan.price = price;
      currentScan.quantity = 0;
      Serial.printf("New scan: %s (%d)\n", name.c_str(), price);
    }

    updateCartDisplay();
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Missing name or price");
  }
}

// -------------------------------------------------------
void handlePayButton() {
  // Prevent multiple triggers
  if (cartLocked || paymentState != NORMAL) {
    Serial.println("Payment already in process or cart locked");
    return;
  }

  if (totalItems == 0 && currentScan.quantity == 0) {
    Serial.println("Cart is empty!");
    if (oledAvailable) {
      display.clearDisplay();
      display.setFont(&FreeSans9pt7b);
      display.setCursor(10, 30);
      display.println("Cart Empty!");
      display.display();
      delay(2000);
      updateCartDisplay();
    }
    return;
  }

  // Finalize current scan
  if (currentScan.name != "" && currentScan.quantity > 0) {
    bool found = false;
    for (int i = 0; i < totalItems; i++) {
      if (cart[i].name == currentScan.name) {
        cart[i] = currentScan;
        found = true;
        break;
      }
    }
    if (!found && totalItems < 20) {
      cart[totalItems++] = currentScan;
    }
    currentScan = {"", 0, 0};
  }

  cartLocked = true;
  paymentState = SHOWING_QR;
  Serial.println("Cart locked for payment");

  // Send cart to backend server
  if (sendCartToServer()) {
    showQRCode();                   // Show only QR
    paymentState = WAITING_PAYMENT;
    lastPollTime = millis();
  } else {
    Serial.println("Failed to send cart to server");
    cartLocked = false;
    paymentState = NORMAL;
  }
}

// -------------------------------------------------------
bool sendCartToServer() {
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(15000); // 15 second timeout
  
  if (!http.begin(client, String(backendServer) + "/api/create-order")) {
    Serial.println("HTTP begin failed");
    return false;
  }

  http.addHeader("Content-Type", "application/json");

  // Build JSON payload
  StaticJsonDocument<2048> doc;
  JsonArray items = doc.createNestedArray("items");
  
  int total = 0;
  for (int i = 0; i < totalItems; i++) {
    if (cart[i].quantity > 0) {
      JsonObject item = items.createNestedObject();
      item["name"] = cart[i].name;
      item["quantity"] = cart[i].quantity;
      item["price"] = cart[i].price;
      total += cart[i].quantity * cart[i].price;
    }
  }
  
  doc["total"] = total;
  doc["esp32_ip"] = WiFi.localIP().toString(); // Send ESP32 IP

  String payload;
  serializeJson(doc, payload);
  Serial.println("Sending: " + payload);

  int httpCode = http.POST(payload);
  
  if (httpCode == 200) {
    String response = http.getString();
    Serial.println("Response: " + response);
    
    StaticJsonDocument<512> responseDoc;
    deserializeJson(responseDoc, response);
    sessionId = responseDoc["sessionId"].as<String>();
    
    http.end();
    return true;
  } else {
    Serial.printf("HTTP Error: %d\n", httpCode);
    if (httpCode > 0) {
      Serial.println("Response: " + http.getString());
    }
    http.end();
    return false;
  }
}

// -------------------------------------------------------
void showQRCode() {
  if (!oledAvailable) {
    Serial.println("QR URL: " + String(frontendUrl) + "/pay/" + sessionId);
    return;
  }

  // QR code points to VERCEL frontend
  String qrUrl = String(frontendUrl) + "/pay/" + sessionId;
  
  QRCode qrcode;
  uint8_t qrcodeData[qrcode_getBufferSize(4)];
  qrcode_initText(&qrcode, qrcodeData, 4, 0, qrUrl.c_str());

  display.clearDisplay();
  
  int pixelSize = 2;
  int qrSize = qrcode.size * pixelSize;
  int xOffset = (SCREEN_WIDTH - qrSize) / 2;
  int yOffset = (SCREEN_HEIGHT - qrSize) / 2;

  for (uint8_t y = 0; y < qrcode.size; y++) {
    for (uint8_t x = 0; x < qrcode.size; x++) {
      if (qrcode_getModule(&qrcode, x, y)) {
        display.fillRect(xOffset + x * pixelSize, yOffset + y * pixelSize,
                         pixelSize, pixelSize, SH110X_WHITE);
      }
    }
  }

  display.display();
  Serial.println("QR Code displayed (Vercel URL)");
}

// -------------------------------------------------------
void checkPaymentStatus() {
  if (sessionId == "") return;

  Serial.println("Checking payment status...");

  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(10000);
  
  if (!http.begin(client, String(backendServer) + "/api/session/" + sessionId)) {
    Serial.println("HTTP begin failed");
    return;
  }

  int httpCode = http.GET();
  
  if (httpCode == 200) {
    String response = http.getString();
    
    StaticJsonDocument<512> doc;
    deserializeJson(doc, response);
    
    String status = doc["status"].as<String>();
    
    if (status == "paid") {
      billId = doc["billId"].as<String>();
      Serial.println("Payment confirmed! Bill ID: " + billId);
      
      paymentState = PAYMENT_SUCCESS;
      showPaymentSuccess();
      
      delay(5000);
      resetCart();
    } else {
      Serial.println("Payment still pending...");
    }
  } else {
    Serial.printf("Status check failed: %d\n", httpCode);
  }
  
  http.end();
}

// -------------------------------------------------------
void showPaymentSuccess() {
  if (!oledAvailable) {
    Serial.println("Payment Success! Bill: " + billId);
    return;
  }

  display.clearDisplay();
  display.setFont(&FreeSans9pt7b);
  display.setTextColor(SH110X_WHITE);
  
  display.setCursor(10, 20);
  display.println("Payment");
  display.setCursor(10, 40);
  display.println("Success!");
  display.setCursor(5, 60);
  display.print("Bill:");
  display.println(billId);
  
  display.display();
}

// -------------------------------------------------------
void resetCart() {
  totalItems = 0;
  currentScan = {"", 0, 0};
  scrollIndex = 0;
  cartLocked = false;
  sessionId = "";
  billId = "";
  paymentState = NORMAL;
  Serial.println("Cart reset");
  updateCartDisplay();
}

// -------------------------------------------------------
void updateCartDisplay() {
  if (paymentState != NORMAL) return;
  
  if (!oledAvailable) {
    Serial.println("Cart Update:");
    for (int i = 0; i < totalItems; i++) {
      Serial.printf("  %s x%d @ %d\n", cart[i].name.c_str(), cart[i].quantity, cart[i].price);
    }
    Serial.printf("  > %s x%d @ %d\n", currentScan.name.c_str(), currentScan.quantity, currentScan.price);
    int total = 0;
    for (int i = 0; i < totalItems; i++) total += cart[i].quantity * cart[i].price;
    total += currentScan.quantity * currentScan.price;
    Serial.printf("  Total: %d\n", total);
    return;
  }

  display.clearDisplay();
  display.setFont(&FreeSans9pt7b);
  display.setTextColor(SH110X_WHITE);

  int y = 14;

  int showCount = min(1, totalItems);
  for (int i = 0; i < showCount; i++) {
    int idx = (scrollIndex + i) % totalItems;
    CartItem item = cart[idx];
    display.setCursor(0, y);
    display.printf("%s %dx%d", item.name.c_str(), item.quantity, item.price);
    y += 18;
  }

  display.setCursor(0, y);
  display.printf(">%s %dx%d", currentScan.name.c_str(), currentScan.quantity, currentScan.price);
  y += 18;

  int total = 0;
  for (int i = 0; i < totalItems; i++) total += cart[i].quantity * cart[i].price;
  total += currentScan.quantity * currentScan.price;
  display.setCursor(0, y);
  display.printf("Total:%d", total);
  display.display();
}