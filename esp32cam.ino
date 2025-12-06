#include "esp_camera.h"
#include <WiFi.h>
#include <WebServer.h>

// ====== WIFI CONFIG ======
const char* ssid = "WIFI_NAME";
const char* password = "WIFI_PASSWORD";

// ====== CAMERA PINS (AI THINKER) ======
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22
#define LED_GPIO_NUM       4  // Flash LED

WebServer server(80);
sensor_t* s;
bool flashState = false;

// ====== MJPEG STREAM (FIXED) ======
void handleStream() {
  WiFiClient client = server.client();
  String response = "HTTP/1.1 200 OK\r\n";
  response += "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n\r\n";
  server.sendContent(response);

  unsigned long lastFrameTime = 0;
  const unsigned long frameDelay = 100; // Limit to ~10 FPS max
  
  while (client.connected()) {
    // Yield to watchdog to prevent reset
    yield();
    
    // Frame rate limiting to reduce heat
    unsigned long now = millis();
    if (now - lastFrameTime < frameDelay) {
      delay(10); // Small delay instead of tight loop
      continue;
    }
    lastFrameTime = now;

    camera_fb_t * fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Camera capture failed");
      delay(100);
      continue;
    }

    // Check if client is still connected before writing
    if (client.connected()) {
      client.printf("--frame\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", fb->len);
      client.write(fb->buf, fb->len);
      client.print("\r\n");
    }

    esp_camera_fb_return(fb);
    
    // Let other tasks run
    vTaskDelay(1);
  }
  
  Serial.println("Client disconnected from stream");
}

// ====== SINGLE CAPTURE FOR PYTHON SCRIPT ======
void handleCapture() {
  camera_fb_t * fb = esp_camera_fb_get();
  if (!fb) {
    server.send(500, "text/plain", "Camera capture failed");
    return;
  }

  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.setContentLength(fb->len);
  server.send(200, "image/jpeg", "");
  WiFiClient client = server.client();
  client.write(fb->buf, fb->len);

  esp_camera_fb_return(fb);
}

// ====== FLASH LED ======
void handleFlash() {
  flashState = !flashState;
  digitalWrite(LED_GPIO_NUM, flashState ? HIGH : LOW);
  server.send(200, "text/plain", flashState ? "Flash ON" : "Flash OFF");
}

// ====== SETTINGS HANDLER ======
void handleSet() {
  if (!s) { server.send(500, "text/plain", "Sensor not ready"); return; }

  if (server.hasArg("res")) {
    int res = server.arg("res").toInt();
    s->set_framesize(s, (framesize_t)res);
  }
  if (server.hasArg("q")) {
    int q = server.arg("q").toInt();
    s->set_quality(s, q);
  }
  if (server.hasArg("b")) {
    int b = server.arg("b").toInt();
    s->set_brightness(s, b);
  }
  if (server.hasArg("c")) {
    int c = server.arg("c").toInt();
    s->set_contrast(s, c);
  }
  server.send(200, "text/plain", "Settings updated");
}

// ====== MAIN PAGE (LIVE VIEW + CONTROLS) ======
void handleRoot() {
  String html = R"rawliteral(
  <html>
  <head>
  <title>ESP32-CAM Live</title>
  <style>
    body{background:#111;color:#eee;text-align:center;font-family:sans-serif;}
    img{width:95%;border-radius:10px;margin-top:10px;}
    select,input,button{font-size:16px;padding:5px;margin:5px;}
  </style>
  </head>
  <body>
    <h2>ESP32-CAM Live Stream</h2>
    <img src="/stream" id="stream">
    <div>
      <button onclick="toggleFlash()">Toggle Flash</button><hr>
      <label>Resolution:</label>
      <select id="res">
        <option value="5">VGA (640x480)</option>
        <option value="8" selected>SVGA (800x600)</option>
        <option value="9">XGA (1024x768)</option>
        <option value="10">SXGA (1280x1024)</option>
      </select><br>
      <label>Quality:</label><input id="q" type="number" min="5" max="63" value="10"><br>
      <label>Brightness:</label><input id="b" type="number" min="-2" max="2" value="1"><br>
      <label>Contrast:</label><input id="c" type="number" min="-2" max="2" value="1"><br>
      <button onclick="applySettings()">Apply</button>
    </div>
    <hr>
    <p>For Python barcode script, use: <b>/capture</b></p>
    <script>
      function toggleFlash(){fetch('/flash');}
      function applySettings(){
        fetch(`/set?res=${res.value}&q=${q.value}&b=${b.value}&c=${c.value}`);
        alert('Settings updated. Refresh page if stream freezes.');
      }
      
      // Auto-reload stream if it hangs
      var streamImg = document.getElementById('stream');
      var streamTimeout;
      
      streamImg.addEventListener('load', function() {
        clearTimeout(streamTimeout);
        streamTimeout = setTimeout(function() {
          console.log('Stream timeout - reloading');
          streamImg.src = '/stream?t=' + Date.now();
        }, 5000); // Reload if no frame for 5 seconds
      });
    </script>
  </body>
  </html>
  )rawliteral";

  server.send(200, "text/html", html);
}

// ====== CAMERA INIT (OPTIMIZED) ======
void startCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.grab_mode = CAMERA_GRAB_LATEST; // IMPORTANT: Drop old frames

  if (psramFound()) {
    config.frame_size = FRAMESIZE_XGA;  // 800x600 - good balance
    config.jpeg_quality = 12; // Slightly lower quality = less heat
    config.fb_count = 2;
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    config.frame_size = FRAMESIZE_VGA;
    config.jpeg_quality = 15;
    config.fb_count = 1;
  }

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed 0x%x\n", err);
    ESP.restart();
  }

  s = esp_camera_sensor_get();
  s->set_brightness(s, 1);
  s->set_contrast(s, 1);
  s->set_saturation(s, 0);
  s->set_whitebal(s, 1);
  s->set_gainceiling(s, GAINCEILING_8X); // Reduced from 16X to lower heat
  s->set_hmirror(s, 0);
  s->set_vflip(s, 0);
}

// ====== SETUP ======
void setup() {
  Serial.begin(115200);
  pinMode(LED_GPIO_NUM, OUTPUT);
  digitalWrite(LED_GPIO_NUM, LOW);

  Serial.println("\nStarting ESP32-CAM (AI Thinker)");

  // Reduce CPU frequency to lower heat (optional but helps)
  setCpuFrequencyMhz(160); // Down from 240MHz

  WiFi.begin(ssid, password);
  Serial.print("Connecting ");
  while (WiFi.status() != WL_CONNECTED) {
    delay(400);
    Serial.print(".");
  }
  Serial.println("\nConnected!");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  startCamera();

  server.on("/", handleRoot);
  server.on("/stream", handleStream);
  server.on("/capture", handleCapture);
  server.on("/set", handleSet);
  server.on("/flash", handleFlash);
  server.begin();

  Serial.println("Web server started!");
  Serial.printf("Open: http://%s/\n", WiFi.localIP().toString().c_str());
}

// ====== LOOP ======
void loop() {
  server.handleClient();
  delay(1); // Small delay to prevent watchdog issues
}