#include <WiFi.h>
#include <WebServer.h>
#include "USB.h"
#include "USBHIDKeyboard.h"
#include "esp_sleep.h"
#include "Preferences.h"
#include "DNSServer.h"

WebServer server(80);
DNSServer dnsServer;
USBHIDKeyboard Keyboard;

// Tracking variables
bool usbConnected = false;
bool keyboardReady = false;
unsigned long startTime = 0;
unsigned long lastActivity = 0;
unsigned long wifiConnectStartTime = 0;
bool wifiConnected = false;
bool capsLockMode = false;

// WiFi mode variables
bool isAPMode = false;
bool isSTAMode = false;
String savedSSID = "";
String savedPassword = "";
const char* apSSID = "WakeAnyPCEsp32";
const char* apPassword = ""; // No password for AP
const IPAddress apIP(192, 168, 1, 1);
const IPAddress apGateway(192, 168, 1, 1);
const IPAddress apSubnet(255, 255, 255, 0);

// Macro recording variables
Preferences preferences;
bool isRecording = false;
bool isPlaying = false;
String recordedKeys = "";
int currentKeyIndex = 0;
unsigned long lastKeyTime = 0;
const int KEY_DELAY = 100; // Delay between keys when playing back
const int MAX_MACRO_LENGTH = 500; // Limit macro to 500 characters to prevent memory overflow

// WiFi reconnection tracking
unsigned long lastWiFiCheck = 0;
const unsigned long WIFI_CHECK_INTERVAL = 30000; // Check WiFi every 30 seconds
int wifiReconnectAttempts = 0;
const int MAX_WIFI_RECONNECT_ATTEMPTS = 10; // Max reconnect attempts before restart

// Helper function to create mask string
String createMask(const char* text) {
  String mask = "";
  int len = strlen(text);
  for (int i = 0; i < len; i++) {
    mask += "*";
  }
  return mask;
}

// Overload for String type
String createMask(const String& text) {
  String mask = "";
  for (int i = 0; i < text.length(); i++) {
    mask += "*";
  }
  return mask;
}

// Initialize AP mode for WiFi setup
void initAPMode() {
  Serial.println("=== INITIALIZING AP MODE ===");
  
  // Configure AP
  WiFi.mode(WIFI_AP);
  WiFi.softAPConfig(apIP, apGateway, apSubnet);
  WiFi.softAP(apSSID, apPassword);
  
  // Start DNS server for captive portal
  dnsServer.start(53, "*", apIP);
  
  isAPMode = true;
  isSTAMode = false;
  
  Serial.println("AP Mode initialized:");
  Serial.println("SSID: " + String(apSSID));
  Serial.println("IP: " + apIP.toString());
  Serial.println("Connect to WiFi: " + String(apSSID));
  Serial.println("Captive portal will automatically open setup page");
}

// Initialize STA mode with saved credentials
void initSTAMode() {
  Serial.println("=== INITIALIZING STA MODE ===");
  
  if (savedSSID.length() > 0 && savedPassword.length() > 0) {
    Serial.println("Attempting to connect with saved credentials:");
    Serial.println("SSID: " + savedSSID);
    Serial.println("Password: [HIDDEN]");
    
    WiFi.mode(WIFI_STA);
    WiFi.begin(savedSSID.c_str(), savedPassword.c_str());
    WiFi.setSleep(false);
    WiFi.setAutoReconnect(true);
    WiFi.setHostname("ESP32-WakeAnyPC");
    
    isAPMode = false;
    isSTAMode = true;
    wifiConnectStartTime = millis();
    
  } else {
    Serial.println("No saved WiFi credentials found. Starting AP mode for setup.");
    initAPMode();
  }
}

void handleWiFiSetup() {
  String html = "<html><head>"
                "<meta charset='UTF-8'>"
                "<style>"
                "body { font-family: Arial, sans-serif; margin: 20px; background: #f5f5f5; }"
                ".container { max-width: 600px; margin: 0 auto; background: white; padding: 30px; border-radius: 15px; box-shadow: 0 4px 20px rgba(0,0,0,0.1); }"
                ".header { text-align: center; margin-bottom: 30px; }"
                ".setup-form { background: #f8f9fa; padding: 25px; border-radius: 10px; margin: 20px 0; }"
                ".form-group { margin: 20px 0; }"
                ".form-group label { display: block; margin-bottom: 8px; font-weight: bold; color: #495057; }"
                ".form-group input { width: 100%; padding: 12px; border: 1px solid #ced4da; border-radius: 8px; font-size: 16px; box-sizing: border-box; }"
                ".submit-btn { background: #28a745; color: white; padding: 15px 30px; border: none; border-radius: 8px; font-size: 18px; cursor: pointer; width: 100%; }"
                ".submit-btn:hover { background: #218838; }"
                ".info-box { background: #e7f3ff; border: 1px solid #17a2b8; padding: 20px; border-radius: 10px; margin: 20px 0; }"
                ".steps { background: #fff3cd; border: 1px solid #ffc107; padding: 20px; border-radius: 10px; margin: 20px 0; }"
                "</style>"
                "</head><body>"
                "<div class='container'>"
                "<div class='header'>"
                "<h1>WiFi Setup</h1>"
                "<p>Configure ESP32 to connect to your WiFi network</p>"
                "</div>"
                ""
                "<div class='info-box'>"
                "<h3>Current Status</h3>"
                "<p><strong>ESP32 is running in Access Point mode</strong></p>"
                "<p><strong>AP Name:</strong> " + String(apSSID) + "</p>"
                "<p><strong>AP IP:</strong> " + apIP.toString() + "</p>"
                "<p><strong>Captive Portal:</strong> Enabled (auto-open setup page)</p>"
                "</div>"
                ""
                "<div class='steps'>"
                "<h3>Setup Steps:</h3>"
                "<ol>"
                "<li>Connect your device to WiFi: <strong>" + String(apSSID) + "</strong></li>"
                "<li>Your device will get IP: <strong>192.168.1.2</strong> or similar</li>"
                "<li><strong>Captive portal will automatically open this page!</strong></li>"
                "<li>Fill in your WiFi details below</li>"
                "<li>Click 'Connect to WiFi' to save and connect</li>"
                "</ol>"
                "</div>"
                ""
                "<div class='setup-form'>"
                "<form method='POST' action='/setup-wifi'>"
                "<div class='form-group'>"
                "<label for='ssid'>WiFi Network Name (SSID):</label>"
                "<input type='text' id='ssid' name='ssid' required placeholder='Enter your WiFi network name'>"
                "</div>"
                "<div class='form-group'>"
                "<label for='password'>WiFi Password:</label>"
                "<input type='password' id='password' name='password' required placeholder='Enter your WiFi password'>"
                "</div>"
                "<button type='submit' class='submit-btn'>Connect to WiFi</button>"
                "</form>"
                "</div>"
                ""
                "<div style='text-align: center; color: #6c757d; font-size: 14px; margin-top: 30px;'>"
                "<p>After setup, ESP32 will restart and connect to your WiFi network</p>"
                "</div>"
                "</div>"
                "</body></html>";
  
  server.send(200, "text/html", html);
}

void handleRoot() {
  String wifiStatus = WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected";
  String usbStatus = usbConnected ? "Connected" : "Disconnected";
  String keyboardStatus = keyboardReady ? "Ready" : "Not Ready";
  
  // Calculate uptime
  unsigned long uptime = (millis() - startTime) / 1000;
  String uptimeStr = String(uptime / 3600) + "h " + String((uptime % 3600) / 60) + "m " + String(uptime % 60) + "s";
  
  String html = "<html><head>"
                "<meta charset='UTF-8'>"
                "<style>"
                "body { font-family: Arial, sans-serif; margin: 20px; background: #f5f5f5; }"
                ".container { max-width: 1000px; margin: 0 auto; background: white; padding: 20px; border-radius: 10px; box-shadow: 0 2px 10px rgba(0,0,0,0.1); }"
                ".status-grid { display: grid; grid-template-columns: 1fr 1fr; gap: 20px; margin: 20px 0; }"
                ".status-ok { background: #d4edda; border-color: #28a745; }"
                ".status-error { background: #f8d7da; border-color: #dc3545; }"
                ".status-warning { background: #fff3cd; border-color: #ffc107; }"
                ".live-indicator { background: #28a745; color: white; padding: 10px; border-radius: 5px; text-align: center; margin: 20px 0; }"
                ".button { padding: 15px 30px; font-size: 18px; background: #007bff; color: white; border: none; border-radius: 8px; cursor: pointer; margin: 10px 5px; }"
                ".button:disabled { background: #6c757d; cursor: not-allowed; }"
                ".button:hover:not(:disabled) { background: #0056b3; }"
                ".button-danger { background: #dc3545; }"
                ".button-danger:hover { background: #c82333; }"
                ".button-success { background: #28a745; }"
                ".button-success:hover { background: #218838; }"
                ".button-warning { background: #ffc107; color: #212529; }"
                ".button-warning:hover { background: #e0a800; }"
                ".uptime { background: #17a2b8; color: white; padding: 10px; border-radius: 5px; text-align: center; margin: 20px 0; }"
                ".info { background: #e7f3ff; border: 1px solid #17a2b8; padding: 15px; border-radius: 5px; margin: 20px 0; }"
                ".warning { background: #fff3cd; border: 1px solid #ffc107; padding: 15px; border-radius: 5px; margin: 20px 0; }"
                ".danger { background: #f8d7da; border: 1px solid #dc3545; padding: 15px; border-radius: 5px; margin: 20px 0; }"
                ".keyboard { background: #f8f9fa; border: 2px solid #dee2e6; border-radius: 10px; padding: 36px; margin: 20px 0; }"
                ".keyboard-row { display: flex; justify-content: center; margin: 8px 0; }"
                ".key { width: 78px; height: 78px; margin: 4px; border: 1px solid #adb5bd; border-radius: 12px; background: #ffffff; color: #495057; font-size: 22px; font-weight: bold; cursor: pointer; transition: all 0.2s; }"
                ".key:hover { background: #e9ecef; transform: translateY(-2px); box-shadow: 0 4px 8px rgba(0,0,0,0.1); }"
                ".key:active { transform: translateY(0); box-shadow: 0 2px 4px rgba(0,0,0,0.1); }"
                ".key-wide { width: 125px; }"
                ".key-extra-wide { width: 187px; }"
                ".key-space { width: 624px; }"
                ".key-special { background: #6c757d; color: white; }"
                ".key-special:hover { background: #5a6268; }"
                ".key-enter { background: #28a745; color: white; }"
                ".key-enter:hover { background: #218838; }"
                ".key-backspace { background: #dc3545; color: white; }"
                ".key-backspace:hover { background: #c82333; }"
                ".key-disabled { background: #e9ecef; color: #adb5bd; cursor: not-allowed; }"
                ".key-disabled:hover { background: #e9ecef; transform: none; box-shadow: none; }"
                ".sensitive-info { position: relative; }"
                ".sensitive-info .hidden { color: transparent; user-select: none; }"
                ".sensitive-info:hover .hidden { color: inherit; }"
                ".sensitive-info .mask { position: absolute; top: 0; left: 0; color: #495057; }"
                ".sensitive-info:hover .mask { display: none; }"
                "</style>"
                "</head><body>"
                "<div class='container'>"
                "<h1>Wake Any PC in Sleep Mode</h1>";
  
  // Live indicator
  html += "<div class='live-indicator'>LIVE - Last updated: " + String(millis() / 1000) + "s ago</div>";
  
  // Uptime
  html += "<div class='uptime'>Uptime: " + uptimeStr + "</div>";
  
  // QWERTY Keyboard
  html += "<div class='keyboard'>"
          "<h3 style='text-align: center; margin-bottom: 36px;'>Virtual QWERTY Keyboard</h3>";
  
  // Row 1: Special characters above numbers
  html += "<div class='keyboard-row'>";
  html += "<button class='key' onclick='sendKey(\"!\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">!</button>";
  html += "<button class='key' onclick='sendKey(\"@\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">@</button>";
  html += "<button class='key' onclick='sendKey(\"#\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">#</button>";
  html += "<button class='key' onclick='sendKey(\"$\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">$</button>";
  html += "<button class='key' onclick='sendKey(\"%\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">%</button>";
  html += "<button class='key' onclick='sendKey(\"^\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">^</button>";
  html += "<button class='key' onclick='sendKey(\"&\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">&</button>";
  html += "<button class='key' onclick='sendKey(\"*\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">*</button>";
  html += "<button class='key' onclick='sendKey(\"(\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">(</button>";
  html += "<button class='key' onclick='sendKey(\")\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">)</button>";
  html += "</div>";
  
  // Row 2: Numbers
  html += "<div class='keyboard-row'>";
  for (char c = '1'; c <= '9'; c++) {
    html += "<button class='key' onclick='sendKey(\"" + String(c) + "\")'";
    if (!keyboardReady) html += " disabled class='key key-disabled'";
    html += ">" + String(c) + "</button>";
  }
  html += "<button class='key' onclick='sendKey(\"0\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">0</button>";
  html += "</div>";
  
  // Row 2: QWERTY
  html += "<div class='keyboard-row'>";
  html += "<button class='key' onclick='sendKey(\"q\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">q</button>";
  html += "<button class='key' onclick='sendKey(\"w\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">w</button>";
  html += "<button class='key' onclick='sendKey(\"e\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">e</button>";
  html += "<button class='key' onclick='sendKey(\"r\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">r</button>";
  html += "<button class='key' onclick='sendKey(\"t\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">t</button>";
  html += "<button class='key' onclick='sendKey(\"y\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">y</button>";
  html += "<button class='key' onclick='sendKey(\"u\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">u</button>";
  html += "<button class='key' onclick='sendKey(\"i\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">i</button>";
  html += "<button class='key' onclick='sendKey(\"o\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">o</button>";
  html += "<button class='key' onclick='sendKey(\"p\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">p</button>";
  html += "</div>";
  
  // Row 3: ASDFG
  html += "<div class='keyboard-row'>";
  html += "<button class='key' onclick='sendKey(\"a\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">a</button>";
  html += "<button class='key' onclick='sendKey(\"s\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">s</button>";
  html += "<button class='key' onclick='sendKey(\"d\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">d</button>";
  html += "<button class='key' onclick='sendKey(\"f\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">f</button>";
  html += "<button class='key' onclick='sendKey(\"g\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">g</button>";
  html += "<button class='key' onclick='sendKey(\"h\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">h</button>";
  html += "<button class='key' onclick='sendKey(\"j\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">j</button>";
  html += "<button class='key' onclick='sendKey(\"k\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">k</button>";
  html += "<button class='key' onclick='sendKey(\"l\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">l</button>";
  html += "</div>";
  
  // Row 4: ZXCVB
  html += "<div class='keyboard-row'>";
  html += "<button class='key' onclick='sendKey(\"z\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">z</button>";
  html += "<button class='key' onclick='sendKey(\"x\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">x</button>";
  html += "<button class='key' onclick='sendKey(\"c\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">c</button>";
  html += "<button class='key' onclick='sendKey(\"v\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">v</button>";
  html += "<button class='key' onclick='sendKey(\"b\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">b</button>";
  html += "<button class='key' onclick='sendKey(\"n\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">n</button>";
  html += "<button class='key' onclick='sendKey(\"m\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">m</button>";
  html += "</div>";
  
  // Row 5: Special keys
  html += "<div class='keyboard-row'>";
  html += "<button class='key key-backspace' onclick='sendKey(\"BACKSPACE\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">⌫</button>";
  html += "<button class='key key-space' onclick='sendKey(\" \")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">SPACE</button>";
  html += "<button class='key key-enter' onclick='sendKey(\"ENTER\")'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">↵</button>";
  html += "</div>";
  
  // Row 6: Caps Lock and additional controls
  html += "<div class='keyboard-row'>";
  String capsLockClass = capsLockMode ? "key key-enter" : "key key-special";
  String capsLockText = capsLockMode ? "CAPS ON" : "CAPS";
  html += "<button class='" + capsLockClass + "' onclick='toggleCapsLock()'";
  if (!keyboardReady) html += " disabled class='key key-disabled'";
  html += ">" + capsLockText + "</button>";
  html += "</div>";
  
  html += "</div>";
  
  // Macro Recording Interface
  html += "<div class='keyboard' style='margin-top: 30px;'>"
          "<h3 style='text-align: center; margin-bottom: 30px;'>Macro Recording & Playback</h3>";
  
  // Recording status
  String recordingStatus = isRecording ? "🔴 RECORDING" : "⚪ Not Recording";
  String recordingClass = isRecording ? "status-error" : "status-ok";
  html += "<div class='" + recordingClass + "' style='text-align: center; padding: 15px; margin: 20px 0;'>"
          "<strong>Recording Status:</strong> " + recordingStatus + "<br>";
  if (recordedKeys.length() > 0) {
    html += "<strong>Recorded Keys:</strong> " + String(recordedKeys.length()) + " keys<br>";
    html += "<strong>Status:</strong> Macro recorded (hidden for security)";
  } else {
    html += "<strong>No macro recorded yet</strong>";
  }
  html += "</div>";
  
  // Macro control buttons
  html += "<div style='text-align: center; margin: 20px 0;'>";
  
  if (!isRecording && !isPlaying) {
    html += "<button onclick='startRecording()' class='button button-danger' style='margin: 10px;'>🔴 Start Recording</button>";
  } else if (isRecording) {
    html += "<button onclick='stopRecording()' class='button button-success' style='margin: 10px;'>⏹️ Stop Recording</button>";
  }
  
  if (recordedKeys.length() > 0 && !isRecording && !isPlaying) {
    html += "<button onclick='playMacro()' class='button button-success' style='margin: 10px;'>▶️ Play Macro</button>";
    html += "<button onclick='clearMacro()' class='button button-warning' style='margin: 10px;'>🗑️ Clear Macro</button>";
  }
  
  if (isPlaying) {
    html += "<button onclick='stopPlaying()' class='button button-danger' style='margin: 10px;'>⏹️ Stop Playing</button>";
    html += "<div class='status-warning' style='padding: 15px; margin: 20px 0; text-align: center;'>"
            "🎬 Playing macro... Click 'Stop Playing' to cancel</div>";
  }
  
  html += "</div>";
  
  // Instructions
  html += "<div style='background: #f8f9fa; padding: 15px; border-radius: 5px; margin: 20px 0;'>"
          "<h4>How to use Macro Recording:</h4>"
          "<ol>"
          "<li><strong>Start Recording:</strong> Click 'Start Recording' button</li>"
          "<li><strong>Type Keys:</strong> Use the virtual keyboard above to type your sequence</li>"
          "<li><strong>Stop Recording:</strong> Click 'Stop Recording' when done</li>"
          "<li><strong>Play Macro:</strong> Click 'Play Macro' to replay the sequence</li>"
          "<li><strong>Clear Macro:</strong> Click 'Clear Macro' to delete the recording</li>"
          "</ol>"
          "<p><em>Note: Macros are saved permanently and survive power cycles!</em></p>"
          "</div>";
  
  html += "</div>";
  
  // Status and System Information Section
  html += "<div class='keyboard' style='margin-top: 30px;'>"
          "<h3 style='text-align: center; margin-bottom: 30px;'>System Status & Information</h3>";
  
  // Info about how it works
  html += "<div class='info'>"
          "<strong>Hardware Reset Solution:</strong><br>"
          "1. When computer sleeps, ESP32 USB HID gets completely stuck<br>"
          "2. Software reset is not enough - need hardware reset<br>"
          "3. Use 'Hardware Reset' button to restart ESP32 completely<br>"
          "4. This is equivalent to unplugging and plugging back USB"
          "</div>";
  
  // Warning if keyboard is not working
  if (!keyboardReady) {
    html += "<div class='warning'>"
            "Keyboard not working after computer sleep/wake. Use 'Hardware Reset' button to fix!"
            "</div>";
  }
  
  // Status grid
  html += "<div class='status-grid'>";
  
  // WiFi Status
  String wifiClass = (WiFi.status() == WL_CONNECTED) ? "status-ok" : "status-error";
  html += "<div class='" + wifiClass + "'>"
          "<strong>WiFi Status:</strong> " + wifiStatus + "<br>"
          "<strong>SSID:</strong> <span class='sensitive-info'>"
          "<span class='hidden'>" + savedSSID + "</span>"
          "<span class='mask'>" + createMask(savedSSID) + "</span>"
          "</span><br>"
          "<strong>IP Address:</strong> <span class='sensitive-info'>"
          "<span class='hidden'>" + WiFi.localIP().toString() + "</span>"
          "<span class='mask'>" + createMask(WiFi.localIP().toString()) + "</span>"
          "</span><br>"
          "<strong>Signal:</strong> " + String(WiFi.RSSI()) + " dBm"
          "</div>";
  
  // USB & Keyboard Status
  String usbClass = usbConnected ? "status-ok" : "status-error";
  String keyboardClass = keyboardReady ? "status-ok" : "status-error";
  
  html += "<div class='" + keyboardClass + "'>"
          "<strong>USB Status:</strong> " + usbStatus + "<br>"
          "<strong>Keyboard Status:</strong> " + keyboardStatus + "<br>"
          "<strong>Last Activity:</strong> " + String((millis() - lastActivity) / 1000) + "s ago<br>"
          "<strong>Reset Needed:</strong> " + (keyboardReady ? "No" : "Yes") +
          "</div>";
  
  html += "</div>";
  
  // Hover hint for sensitive information
  html += "<div style='text-align: center; color: #6c757d; font-size: 12px; margin: 10px 0;'>"
          "<em>Hover over SSID and IP to reveal sensitive information</em>"
          "</div>";
  
  // Instructions
  html += "<div style='background: #f8f9fa; padding: 15px; border-radius: 5px; margin: 20px 0;'>"
          "<h3>How to Fix Sleep Issues:</h3>"
          "<ol>"
          "<li><strong>When computer wakes up</strong> and keyboard doesn't work</li>"
          "<li><strong>Click 'Hardware Reset ESP32'</strong> button (restarts ESP32 completely)</li>"
          "<li><strong>Wait 10-15 seconds</strong> for ESP32 to restart</li>"
          "<li><strong>ESP32 will reconnect</strong> to WiFi automatically</li>"
          "<li><strong>Use the virtual keyboard</strong> - should work now!</li>"
          "</ol>"
          "<p><em>Note: Hardware Reset restarts ESP32 completely, equivalent to unplugging USB</em></p>"
          "</div>";
  
  // System info
  html += "<div style='background: #f8f9fa; padding: 15px; border-radius: 5px; margin: 20px 0;'>"
          "<h3>System Information</h3>"
          "<p><strong>Free Memory:</strong> " + String(ESP.getFreeHeap()) + " bytes</p>"
          "<p><strong>CPU Frequency:</strong> " + String(ESP.getCpuFreqMHz()) + " MHz</p>"
          "<p><strong>WiFi Channel:</strong> " + String(WiFi.channel()) + "</p>"
          "<p><strong>USB Mode:</strong> HID with Hardware Reset Capability</p>"
          "</div>";
  
  html += "</div>";
  
  // Control buttons
  html += "<div style='text-align: center; margin: 20px 0;'>"
          "<a href='/hardware-reset' class='button button-danger' style='text-decoration: none; display: inline-block;'>Hardware Reset ESP32</a>"
          "<a href='/soft-reset' class='button button-warning' style='text-decoration: none; display: inline-block;'>Soft Reset USB</a>"
          "<a href='/test' class='button' style='text-decoration: none; display: inline-block;'>Test Keyboard</a>";
  
  // Add WiFi reset button only if in STA mode
  if (isSTAMode && wifiConnected) {
    html += "<button onclick='resetWiFi()' class='button button-danger' style='margin: 10px;'>Reset WiFi Settings</button>";
  }
  
  html += "</div>";
  
  // Last update info
  html += "<div style='text-align: center; color: #6c757d; font-size: 12px;'>"
          "Last update: " + String(millis() / 1000) + "s ago"
          "</div>";
  
  html += "<p><a href='/' class='button' style='text-decoration: none; display: inline-block;'>Manual Refresh</a></p>";
  
  // JavaScript for sending keys and recording
  html += "<script>"
          "function sendKey(key) {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/press';"
          "  var input = document.createElement('input');"
          "  input.type = 'hidden';"
          "  input.name = 'key';"
          "  input.value = key;"
          "  form.appendChild(input);"
          "  document.body.appendChild(form);"
          "  form.submit();"
          "}"
          ""
          "function startRecording() {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/start-record';"
          "  document.body.appendChild(form);"
          "  form.submit();"
          "}"
          ""
          "function stopRecording() {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/stop-record';"
          "  document.body.appendChild(form);"
          "  form.submit();"
          "}"
          ""
          "function playMacro() {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/play-macro';"
          "  document.body.appendChild(form);"
          "  form.submit();"
          "}"
          ""
          "function clearMacro() {"
          "  if(confirm('Are you sure you want to clear the recorded macro?')) {"
          "    var form = document.createElement('form');"
          "    form.method = 'POST';"
          "    form.action = '/clear-macro';"
          "    document.body.appendChild(form);"
          "    form.submit();"
          "  }"
          "}"
          ""
          "function stopPlaying() {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/stop-playing';"
          "  document.body.appendChild(form);"
          "    form.submit();"
          "}"
          ""
          "function toggleCapsLock() {"
          "  var form = document.createElement('form');"
          "  form.method = 'POST';"
          "  form.action = '/toggle-caps';"
          "  document.body.appendChild(form);"
          "  form.submit();"
          "}"
          ""
          "function resetWiFi() {"
          "  if(confirm('Are you sure you want to reset WiFi settings?\\n\\nThis will:'"
          "    + '\\n• Delete saved WiFi credentials'"
          "    + '\\n• Restart ESP32'"
          "    + '\\n• Return to AP mode for WiFi setup'"
          "    + '\\n\\nThis action cannot be undone!')) {"
          "    var form = document.createElement('form');"
          "    form.method = 'POST';"
          "    form.action = '/reset-wifi';"
          "    document.body.appendChild(form);"
          "    form.submit();"
          "  }"
          "}"
          "</script>";
  
  html += "</div></body></html>";
  
  server.send(200, "text/html", html);
}

void handlePress() {
  if (keyboardReady) {
    String key = server.hasArg("key") ? server.arg("key") : "a";
    
    if (key == "BACKSPACE") {
      Keyboard.press(KEY_BACKSPACE);
      delay(10);
      Keyboard.release(KEY_BACKSPACE);
      Serial.println("Backspace key sent successfully");
    } else if (key == "ENTER") {
      Keyboard.press(KEY_RETURN);
      delay(10);
      Keyboard.release(KEY_RETURN);
      Serial.println("Enter key sent successfully");
    } else if (key == " ") {
      Keyboard.press(' ');
      delay(10);
      Keyboard.release(' ');
      Serial.println("Space key sent successfully");
    } else {
      // Regular character - apply Caps Lock if enabled
      char keyChar = key.charAt(0);
      if (capsLockMode && keyChar >= 'a' && keyChar <= 'z') {
        // Convert to uppercase for Caps Lock mode
        keyChar = keyChar - 32; // ASCII conversion: 'a'=97, 'A'=65
        Serial.println("Caps Lock ON - Sending uppercase: " + String(keyChar));
      }
      Keyboard.write(keyChar);
      Serial.println("Key '" + String(keyChar) + "' sent successfully");
    }
    
    // Record the key if recording is active
    if (isRecording) {
      // Check macro length limit to prevent memory overflow
      if (recordedKeys.length() >= MAX_MACRO_LENGTH) {
        Serial.println("WARNING: Macro length limit reached! Stopping recording.");
        isRecording = false;
        preferences.putString("macro", recordedKeys);
        Serial.println("Macro auto-saved due to length limit");
      } else {
        if (key == "BACKSPACE") {
          recordedKeys += "[BACKSPACE]";
        } else if (key == "ENTER") {
          recordedKeys += "[ENTER]";
        } else if (key == " ") {
          recordedKeys += "[SPACE]";
        } else {
          recordedKeys += key;
        }
        Serial.println("Key recorded: " + key + " | Total: " + recordedKeys.length() + " chars");
      }
    }
    
    // Update activity time
    lastActivity = millis();
    
    server.sendHeader("Location", "/?success=1");
    server.send(303);
  } else {
    server.send(200, "text/html", "<html><body><h1>Error</h1><p>Keyboard not ready! Use 'Hardware Reset ESP32' button first.</p><a href='/'>Back</a></body></html>");
  }
}

// Hardware Reset ESP32 - Complete restart
void handleHardwareReset() {
  Serial.println("=== HARDWARE RESET ESP32 ===");
  Serial.println("Preparing to restart ESP32 completely...");
  
  // Send notification before restart
  String html = "<html><head>"
                "<style>"
                "body { font-family: Arial, sans-serif; margin: 40px; background: #f5f5f5; text-align: center; }"
                ".container { max-width: 600px; margin: 0 auto; background: white; padding: 40px; border-radius: 15px; box-shadow: 0 4px 20px rgba(0,0,0,0.1); }"
                ".status { background: #fff3cd; border: 1px solid #ffc107; padding: 20px; border-radius: 10px; margin: 30px 0; }"
                ".button { display: inline-block; padding: 15px 30px; font-size: 18px; background: #007bff; color: white; text-decoration: none; border-radius: 8px; margin: 20px 10px; transition: background 0.3s; }"
                ".button:hover { background: #0056b3; }"
                ".button-danger { background: #dc3545; }"
                ".button-danger:hover { background: #c82333; }"
                ".info { background: #e7f3ff; border: 1px solid #17a2b8; padding: 20px; border-radius: 10px; margin: 30px 0; }"
                "</style>"
                "</head><body>"
                "<div class='container'>"
                "<h1>ESP32 Restarting...</h1>"
                "<div class='status'>"
                "<p><strong>ESP32 is restarting completely.</strong></p>"
                "<p>This will take 10-15 seconds.</p>"
                "</div>"
                "<div class='info'>"
                "<p><strong>What's happening:</strong></p>"
                "<p>ESP32 is performing a complete hardware reset</p>"
                "<p>This is equivalent to unplugging and plugging back USB</p>"
                "<p>WiFi connection will be re-established automatically</p>"
                "</div>"
                "<div style='margin: 30px 0;'>"
                "<a href='/' class='button'>Back to Home</a>"
                "<a href='javascript:location.reload()' class='button button-danger'>Refresh Page</a>"
                "</div>"
                "<p style='color: #6c757d; font-size: 14px;'>After restart, use 'Back to Home' to return to the main interface</p>"
                "</div>"
                "</body></html>";
  
  server.send(200, "text/html", html);
  
  // Wait a bit to send response
  delay(1000);
  
  Serial.println("Restarting ESP32 in 3 seconds...");
  delay(3000);
  
  // Restart ESP32 completely
  ESP.restart();
}

// Soft Reset USB - Only reset keyboard (less effective)
void handleSoftReset() {
  Serial.println("Soft reset USB...");
  
  Keyboard.end();
  delay(2000);
  Keyboard.begin();
  delay(2000);
  
  testKeyboard();
  
  server.sendHeader("Location", "/?softreset=1");
  server.send(303);
}

void handleTest() {
  Serial.println("Testing keyboard...");
  
  if (testKeyboard()) {
    server.sendHeader("Location", "/?test=passed");
    server.send(303);
  } else {
    server.sendHeader("Location", "/?test=failed");
    server.send(303);
  }
}

// Start recording macro
void handleStartRecord() {
  if (keyboardReady) {
    isRecording = true;
    recordedKeys = "";
    Serial.println("=== MACRO RECORDING STARTED ===");
    
    server.sendHeader("Location", "/?recording=started");
    server.send(303);
  } else {
    server.send(200, "text/html", "<html><body><h1>Error</h1><p>Keyboard not ready! Use 'Hardware Reset ESP32' button first.</p><a href='/'>Back</a></body></html>");
  }
}

// Stop recording macro
void handleStopRecord() {
  isRecording = false;
  Serial.println("=== MACRO RECORDING STOPPED ===");
  Serial.println("Recorded keys: " + recordedKeys);
  
  // Save to Preferences
  preferences.putString("macro", recordedKeys);
  Serial.println("Macro saved to Preferences");
  
  server.sendHeader("Location", "/?recording=stopped");
  server.send(303);
}

// Play recorded macro
void handlePlayMacro() {
  if (keyboardReady && recordedKeys.length() > 0) {
    isPlaying = true;
    currentKeyIndex = 0;
    lastKeyTime = millis();
    Serial.println("=== PLAYING MACRO ===");
    Serial.println("Macro: " + recordedKeys);
    
    server.sendHeader("Location", "/?playing=started");
    server.send(303);
  } else {
    server.send(200, "text/html", "<html><body><h1>Error</h1><p>No macro recorded or keyboard not ready!</p><a href='/'>Back</a></body></html>");
  }
}

// Clear recorded macro
void handleClearMacro() {
  recordedKeys = "";
  preferences.remove("macro");
  Serial.println("=== MACRO CLEARED ===");
  
  server.sendHeader("Location", "/?macro=cleared");
  server.send(303);
}

// Stop playing macro
void handleStopPlaying() {
  isPlaying = false;
  currentKeyIndex = 0;
  Serial.println("=== MACRO PLAYBACK STOPPED ===");
  
  server.sendHeader("Location", "/?playing=stopped");
  server.send(303);
}

// Toggle Caps Lock mode
void handleToggleCaps() {
  capsLockMode = !capsLockMode;
  String status = capsLockMode ? "ON" : "OFF";
  Serial.println("=== CAPS LOCK TOGGLED: " + status + " ===");
  
  server.sendHeader("Location", "/?caps=" + status);
  server.send(303);
}

// Handle captive portal - redirect all requests to WiFi setup
void handleCaptivePortal() {
  Serial.println("Captive portal triggered - redirecting to WiFi setup");
  
  // Send redirect response to WiFi setup page
  server.sendHeader("Location", "http://192.168.1.1/", true);
  server.send(302, "text/plain", "");
}

// Handle WiFi setup form
void handleSetupWiFi() {
  if (server.hasArg("ssid") && server.hasArg("password")) {
    String newSSID = server.arg("ssid");
    String newPassword = server.arg("password");
    
    if (newSSID.length() > 0) {
      // Save to Preferences
      preferences.putString("wifi_ssid", newSSID);
      preferences.putString("wifi_password", newPassword);
      
      savedSSID = newSSID;
      savedPassword = newPassword;
      
      Serial.println("=== WIFI CREDENTIALS SAVED ===");
      Serial.println("SSID: " + savedSSID);
      Serial.println("Password: [HIDDEN]");
      
      // Send success page
      String html = "<html><head>"
                    "<style>"
                    "body { font-family: Arial, sans-serif; margin: 40px; background: #f5f5f5; text-align: center; }"
                    ".container { max-width: 600px; margin: 0 auto; background: white; padding: 40px; border-radius: 15px; box-shadow: 0 4px 20px rgba(0,0,0,0.1); }"
                    ".success { background: #d4edda; border: 1px solid #28a745; padding: 20px; border-radius: 10px; margin: 30px 0; }"
                    ".button { display: inline-block; padding: 15px 30px; font-size: 18px; background: #007bff; color: white; text-decoration: none; border-radius: 8px; margin: 20px 10px; }"
                    "</style>"
                    "</head><body>"
                    "<div class='container'>"
                    "<h1>WiFi Setup Complete!</h1>"
                    "<div class='success'>"
                    "<p><strong>WiFi credentials saved successfully!</strong></p>"
                    "<p>SSID: " + savedSSID + "</p>"
                    "<p>ESP32 will now restart and connect to your WiFi network.</p>"
                    "</div>"
                    "<p>Please wait for ESP32 to restart and reconnect...</p>"
                    "</div>"
                    "</body></html>";
      
      server.send(200, "text/html", html);
      
      // Restart ESP32 after 3 seconds to apply new WiFi settings
      delay(3000);
      ESP.restart();
      
    } else {
      server.send(400, "text/html", "<html><body><h1>Error</h1><p>SSID cannot be empty!</p><a href='/'>Back</a></body></html>");
    }
  } else {
    server.send(400, "text/html", "<html><body><h1>Error</h1><p>Missing SSID or password!</p><a href='/'>Back</a></body></html>");
  }
}

// Handle WiFi reset request
void handleResetWiFi() {
  Serial.println("=== WIFI RESET REQUESTED ===");
  Serial.println("Deleting saved WiFi credentials...");
  
  // Remove WiFi credentials from Preferences
  preferences.remove("wifi_ssid");
  preferences.remove("wifi_password");
  
  // Clear variables
  savedSSID = "";
  savedPassword = "";
  
  Serial.println("WiFi credentials deleted. ESP32 will restart and return to AP mode.");
  
  // Send confirmation page
  String html = "<html><head>"
                "<style>"
                "body { font-family: Arial, sans-serif; margin: 40px; background: #f5f5f5; text-align: center; }"
                ".container { max-width: 600px; margin: 0 auto; background: white; padding: 40px; border-radius: 15px; box-shadow: 0 4px 20px rgba(0,0,0,0.1); }"
                ".warning { background: #fff3cd; border: 1px solid #ffc107; padding: 20px; border-radius: 10px; margin: 30px 0; }"
                ".info { background: #e7f3ff; border: 1px solid #17a2b8; padding: 20px; border-radius: 10px; margin: 30px 0; }"
                "</style>"
                "</head><body>"
                "<div class='container'>"
                "<h1>WiFi Settings Reset</h1>"
                "<div class='warning'>"
                "<p><strong>WiFi credentials have been deleted!</strong></p>"
                "</div>"
                "<div class='info'>"
                "<p>ESP32 will now restart and return to Access Point mode.</p>"
                "<p><strong>AP Name:</strong> " + String(apSSID) + "</p>"
                "<p><strong>AP IP:</strong> " + apIP.toString() + "</p>"
                "<p>Please wait for ESP32 to restart...</p>"
                "</div>"
                "</div>"
                "</body></html>";
  
  server.send(200, "text/html", html);
  
  // Restart ESP32 after 3 seconds to return to AP mode
  delay(3000);
  ESP.restart();
}

// Test keyboard
bool testKeyboard() {
  Serial.println("Testing keyboard functionality...");
  
  bool testPassed = false;
  
  // Try to send a test key
  try {
    // Send Scroll Lock key (minimal impact)
    Keyboard.press(KEY_SCROLL_LOCK);
    delay(10);
    Keyboard.release(KEY_SCROLL_LOCK);
    testPassed = true;
    Serial.println("Keyboard test: PASSED");
  } catch (...) {
    Serial.println("Keyboard test: FAILED");
    testPassed = false;
  }
  
  if (testPassed) {
    keyboardReady = true;
    usbConnected = true;
    lastActivity = millis();
  } else {
    keyboardReady = false;
    usbConnected = false;
  }
  
  return keyboardReady;
}

void setup() {
  Serial.begin(115200);
  Serial.println("=== ESP32-S2 Hardware Reset Keyboard Starting ===");
  Serial.println("Free heap at startup: " + String(ESP.getFreeHeap()) + " bytes");
  
  startTime = millis();
  lastActivity = millis();
  lastWiFiCheck = millis(); // Initialize WiFi check timer
  
  // Initialize Preferences
  preferences.begin("esp32_wake_pc", false);
  
  // Load saved WiFi credentials
  savedSSID = preferences.getString("wifi_ssid", "");
  savedPassword = preferences.getString("wifi_password", "");
  
  // Load saved macro
  recordedKeys = preferences.getString("macro", "");
  if (recordedKeys.length() > 0) {
    // Limit loaded macro to prevent memory issues
    if (recordedKeys.length() > MAX_MACRO_LENGTH) {
      Serial.println("WARNING: Saved macro too long (" + String(recordedKeys.length()) + " chars). Truncating to " + String(MAX_MACRO_LENGTH) + " chars.");
      recordedKeys = recordedKeys.substring(0, MAX_MACRO_LENGTH);
      preferences.putString("macro", recordedKeys); // Save truncated version
    }
    Serial.println("Loaded saved macro: " + String(recordedKeys.length()) + " chars");
  }
  
  // Initialize USB HID
  USB.begin();
  delay(2000);
  Keyboard.begin();
  delay(2000);
  
  Serial.println("USB HID initialized");
  
  // Initialize WiFi based on saved credentials
  if (savedSSID.length() > 0 && savedPassword.length() > 0) {
    Serial.println("Found saved WiFi credentials. Starting STA mode...");
    initSTAMode();
    
    // Wait for WiFi connection
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 30) {
      delay(1000);
      attempts++;
      Serial.print("WiFi attempt " + String(attempts) + ": ");
      Serial.println(WiFi.status());
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("WiFi connected! IP: " + WiFi.localIP().toString());
      wifiConnected = true;
      isSTAMode = true;
      
      // Setup web server routes for STA mode
      server.on("/", handleRoot);
      server.on("/press", HTTP_POST, handlePress);
      server.on("/start-record", HTTP_POST, handleStartRecord);
      server.on("/stop-record", HTTP_POST, handleStopRecord);
      server.on("/play-macro", HTTP_POST, handlePlayMacro);
      server.on("/stop-playing", HTTP_POST, handleStopPlaying);
          server.on("/toggle-caps", HTTP_POST, handleToggleCaps);
    server.on("/clear-macro", HTTP_POST, handleClearMacro);
    server.on("/setup-wifi", HTTP_POST, handleSetupWiFi);
    server.on("/reset-wifi", HTTP_POST, handleResetWiFi);
    server.on("/hardware-reset", handleHardwareReset);
    server.on("/soft-reset", handleSoftReset);
    server.on("/test", handleTest);
    server.begin();
      
    } else {
      Serial.println("WiFi connection failed! Starting AP mode for setup.");
      wifiConnected = false;
      initAPMode();
      
      // Setup web server routes for AP mode (WiFi setup)
      server.on("/", handleWiFiSetup);
      server.on("/setup-wifi", HTTP_POST, handleSetupWiFi);
      server.onNotFound(handleCaptivePortal);
      server.begin();
    }
    
  } else {
    Serial.println("No saved WiFi credentials found. Starting AP mode for setup.");
    initAPMode();
    
    // Setup web server routes for AP mode (WiFi setup)
    server.on("/", handleWiFiSetup);
    server.on("/setup-wifi", HTTP_POST, handleSetupWiFi);
    server.onNotFound(handleCaptivePortal);
    server.begin();
  }
  
  // Initial keyboard test
  testKeyboard();
  
  Serial.println("=== Setup Complete ===");
  Serial.println("Hardware Reset capability enabled!");
  Serial.println("Use 'Hardware Reset ESP32' button when keyboard gets stuck!");
  Serial.println("Free heap after setup: " + String(ESP.getFreeHeap()) + " bytes");
  Serial.println("WiFi check interval: " + String(WIFI_CHECK_INTERVAL / 1000) + " seconds");
  Serial.println("Max macro length: " + String(MAX_MACRO_LENGTH) + " characters");
}

void loop() {
  server.handleClient();
  
  // Handle DNS server if in AP mode
  if (isAPMode) {
    dnsServer.processNextRequest();
  }
  
  // Check WiFi connection and auto-reconnect with proper timer (only in STA mode)
  if (isSTAMode) {
    unsigned long currentTime = millis();
    
    // Check WiFi status every WIFI_CHECK_INTERVAL
    if (currentTime - lastWiFiCheck >= WIFI_CHECK_INTERVAL) {
      lastWiFiCheck = currentTime;
      
      if (WiFi.status() != WL_CONNECTED) {
        wifiConnected = false;
        wifiReconnectAttempts++;
        
        Serial.println("=== WiFi Disconnected ===");
        Serial.println("Reconnect attempt: " + String(wifiReconnectAttempts) + "/" + String(MAX_WIFI_RECONNECT_ATTEMPTS));
        Serial.println("Free heap: " + String(ESP.getFreeHeap()) + " bytes");
        
        // Try to reconnect
        WiFi.disconnect();
        delay(100);
        WiFi.begin(savedSSID.c_str(), savedPassword.c_str());
        
        // Wait up to 10 seconds for connection
        int waitCount = 0;
        while (WiFi.status() != WL_CONNECTED && waitCount < 20) {
          delay(500);
          waitCount++;
        }
        
        if (WiFi.status() == WL_CONNECTED) {
          Serial.println("WiFi reconnected! IP: " + WiFi.localIP().toString());
          wifiConnected = true;
          wifiReconnectAttempts = 0; // Reset counter on success
        } else {
          Serial.println("WiFi reconnection failed.");
          
          // If too many failed attempts, restart ESP32
          if (wifiReconnectAttempts >= MAX_WIFI_RECONNECT_ATTEMPTS) {
            Serial.println("=== TOO MANY FAILED RECONNECT ATTEMPTS ===");
            Serial.println("Restarting ESP32 to recover...");
            delay(2000);
            ESP.restart();
          }
        }
      } else {
        // WiFi is connected
        if (!wifiConnected) {
          wifiConnected = true;
          wifiReconnectAttempts = 0;
          Serial.println("WiFi status: Connected - IP: " + WiFi.localIP().toString());
        }
        
        // Periodic memory check - log if memory is getting low
        if (ESP.getFreeHeap() < 50000) { // Less than 50KB free
          Serial.println("WARNING: Low memory! Free heap: " + String(ESP.getFreeHeap()) + " bytes");
        }
      }
    }
  }
  
  // Handle macro playback
  if (isPlaying && recordedKeys.length() > 0 && currentKeyIndex < recordedKeys.length()) {
    unsigned long currentTime = millis();
    
    if (currentTime - lastKeyTime >= KEY_DELAY) {
      // Parse and send the next key
      String currentKey = "";
      int keyStart = currentKeyIndex;
      
      // Check for special keys
      if (recordedKeys.substring(currentKeyIndex).startsWith("[BACKSPACE]")) {
        currentKey = "BACKSPACE";
        currentKeyIndex += 12; // Length of "[BACKSPACE]"
      } else if (recordedKeys.substring(currentKeyIndex).startsWith("[ENTER]")) {
        currentKey = "ENTER";
        currentKeyIndex += 7; // Length of "[ENTER]"
      } else if (recordedKeys.substring(currentKeyIndex).startsWith("[SPACE]")) {
        currentKey = " ";
        currentKeyIndex += 7; // Length of "[SPACE]"
      } else {
        currentKey = String(recordedKeys.charAt(currentKeyIndex));
        currentKeyIndex++;
      }
      
      // Send the key
      if (currentKey == "BACKSPACE") {
        Keyboard.press(KEY_BACKSPACE);
        delay(10);
        Keyboard.release(KEY_BACKSPACE);
        Serial.println("Playing: BACKSPACE");
      } else if (currentKey == "ENTER") {
        Keyboard.press(KEY_RETURN);
        delay(10);
        Keyboard.release(KEY_RETURN);
        Serial.println("Playing: ENTER");
      } else if (currentKey == " ") {
        Keyboard.press(' ');
        delay(10);
        Keyboard.release(' ');
        Serial.println("Playing: SPACE");
      } else {
        Keyboard.write(currentKey.charAt(0));
        Serial.println("Playing: " + currentKey);
      }
      
      lastKeyTime = currentTime;
      
      // Check if playback is complete
      if (currentKeyIndex >= recordedKeys.length()) {
        isPlaying = false;
        Serial.println("=== MACRO PLAYBACK COMPLETE ===");
      }
    }
  }
}
