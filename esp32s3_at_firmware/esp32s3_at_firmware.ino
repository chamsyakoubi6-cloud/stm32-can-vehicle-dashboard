#include <WiFi.h>
#include <PubSubClient.h>
#include <esp_sleep.h>
#include <vector>

// Firmware version
#define AT_VERSION "ESP32S3-AT-v2.0.0-STM32Bridge"

// Pins for STM32 communication (Serial1)
#define STM32_RX_PIN 18
#define STM32_TX_PIN 17

// Maximum command line length (commands are <= 256 bytes; small safety margin)
#define MAX_CMD_LEN 320

WiFiClient espClient;
PubSubClient mqttClient(espClient);

String inputBufferSerial = "";
String inputBufferSTM32 = "";

// Sleep state tracking
int currentSleepMode = 0; // 0 = disabled, 1 = modem sleep

// WiFi state tracking
bool wifiAttempted = false;
bool wasWiFiConnected = false;
volatile bool wifiConnecting = false;
volatile uint8_t lastDisconnectReason = 0;
volatile uint32_t disconnectCounter = 0;
String lastSsid = "";

// MQTT configuration state
struct MQTTConfig {
  bool configured = false;
  bool connAttempted = false;
  String clientId = "";
  String username = "";
  String password = "";
  String host = "";
  int port = 0;
} mqttConfig;

bool wasMQTTConnected = false;

// Forward declarations
void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info);
void handleCommand(String cmd, Stream &out);
void mqttCallback(char* topic, byte* payload, unsigned int length);
bool parseParams(const String &src, std::vector<String> &outParams);
bool parseIntStrict(const String &s, long &outVal);
void sendToBoth(const String &msg);
void checkUnsolicitedEvents();
void processSerialInput(Stream &port, String &buffer);

void onWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info) {
  switch (event) {
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
      wifiConnecting = true;
      break;
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
      wifiConnecting = false;
      break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
      lastDisconnectReason = info.wifi_sta_disconnected.reason;
      disconnectCounter++;
      wifiConnecting = false;
      break;
    default:
      break;
  }
}

void setup() {
  // Serial 0: PC USB / HTerm / CH343
  Serial.begin(115200);

  // Serial 1: Dedicated to STM32 pins
  Serial1.begin(115200, SERIAL_8N1, STM32_RX_PIN, STM32_TX_PIN);

  // Wi-Fi Station mode, no auto-reconnect (STM32 manages reconnects), no sleep by default
  WiFi.onEvent(onWiFiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(false);

  // Cap TCP connect timeout so MQTTCONN never blocks >= 15 s
  espClient.setConnectionTimeout(10000);

  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(1024);

  delay(200);
  Serial.println("\r\nready");
  Serial1.println("\r\nready");
}

void processSerialInput(Stream &port, String &buffer) {
  while (port.available()) {
    char c = (char)port.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (buffer.length() > 0) {
        handleCommand(buffer, port);
        buffer = "";
      }
    } else {
      if (buffer.length() < MAX_CMD_LEN) {
        buffer += c;
      }
    }
  }
}

void loop() {
  // Always service MQTT loop so connection stays alive between STM32 cycles
  mqttClient.loop();

  // Check for unsolicited events (Wi-Fi / MQTT loss)
  checkUnsolicitedEvents();

  // Read from PC Serial (USB) and STM32 Serial1
  processSerialInput(Serial, inputBufferSerial);
  processSerialInput(Serial1, inputBufferSTM32);
}

// Callback when MQTT message is received
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message;
  message.reserve(length);
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  // ESP-AT format: +MQTTSUBRECV:0,"<topic>",<length>,<data>
  String notification = "+MQTTSUBRECV:0,\"" + String(topic) + "\"," + String(length) + "," + message + "\r\n";
  sendToBoth(notification);
}

// Send message to both serial ports
void sendToBoth(const String &msg) {
  Serial.print(msg);
  Serial1.print(msg);
}

// Check for unsolicited connection losses
void checkUnsolicitedEvents() {
  // Wi-Fi disconnect detection
  bool isWiFiUp = (WiFi.status() == WL_CONNECTED);
  if (wasWiFiConnected && !isWiFiUp) {
    sendToBoth("WIFI DISCONNECT\r\n");
    wasWiFiConnected = false;
  } else if (!wasWiFiConnected && isWiFiUp) {
    wasWiFiConnected = true;
  }

  // MQTT disconnect detection
  bool isMQTTUp = mqttClient.connected();
  if (wasMQTTConnected && !isMQTTUp) {
    sendToBoth("+MQTTDISCONNECTED:0\r\n");
    wasMQTTConnected = false;
  } else if (!wasMQTTConnected && isMQTTUp) {
    wasMQTTConnected = true;
  }
}

// Single-pass parameter parser:
// - Quoted strings: unquoted and unescaped (\, -> ,, \" -> ", \\ -> \)
// - Commas inside quotes are preserved
// - Unquoted tokens (numeric parameters) are trimmed
bool parseParams(const String &src, std::vector<String> &outParams) {
  outParams.clear();
  String current = "";
  bool inQuote = false;
  bool wasQuoted = false;
  bool escapeNext = false;

  for (int i = 0; i < src.length(); i++) {
    char c = src.charAt(i);

    if (inQuote) {
      if (escapeNext) {
        if (c == '\"' || c == '\\' || c == ',') {
          current += c;
        } else {
          current += '\\';
          current += c;
        }
        escapeNext = false;
      } else if (c == '\\') {
        escapeNext = true;
      } else if (c == '\"') {
        inQuote = false;
      } else {
        current += c;
      }
    } else {
      if (c == '\"') {
        // Ignore leading whitespace before opening quote
        if (current.length() > 0) {
          current.trim();
          if (current.length() > 0 || wasQuoted) {
            return false; // Unexpected characters before quote
          }
        }
        inQuote = true;
        wasQuoted = true;
      } else if (c == ',') {
        if (!wasQuoted) {
          current.trim();
        }
        outParams.push_back(current);
        current = "";
        wasQuoted = false;
      } else {
        if (wasQuoted) {
          // Only whitespace allowed after closing quote before comma
          if (c != ' ' && c != '\t') {
            return false;
          }
        } else {
          current += c;
        }
      }
    }
  }

  if (inQuote || escapeNext) {
    return false;
  }

  if (!wasQuoted) {
    current.trim();
  }
  outParams.push_back(current);
  return true;
}

bool parseIntStrict(const String &s, long &outVal) {
  if (s.length() == 0) return false;
  int start = 0;
  if (s.charAt(0) == '-' || s.charAt(0) == '+') {
    if (s.length() == 1) return false;
    start = 1;
  }
  for (int i = start; i < s.length(); i++) {
    if (!isDigit(s.charAt(i))) return false;
  }
  outVal = s.toInt();
  return true;
}

// AT command processor
void handleCommand(String cmd, Stream &out) {
  cmd.trim();
  if (cmd.length() == 0) return;

  // 1. Basic AT & Echo
  if (cmd == "AT" || cmd == "ATE0" || cmd == "ATE1") {
    out.println("OK");
  }
  // 2. UART config (already 115200 8N1, no flow control)
  else if (cmd == "AT+UART_CUR=115200,8,1,0,0") {
    out.println("OK");
  }
  // 3. Preserved general & Wi-Fi commands
  else if (cmd == "AT+GMR") {
    out.println(AT_VERSION);
    out.println("OK");
  }
  else if (cmd == "AT+RST") {
    out.println("OK");
    out.flush();
    delay(100);
    ESP.restart();
  }
  else if (cmd == "AT+CWMODE=1") {
    WiFi.mode(WIFI_STA);
    out.println("OK");
  }
  else if (cmd == "AT+CWMODE?") {
    out.println("+CWMODE:1");
    out.println("OK");
  }
  else if (cmd == "AT+CWLAP") {
    int n = WiFi.scanNetworks();
    if (n == 0) {
      out.println("+CWLAP: No networks found");
    } else if (n > 0) {
      for (int i = 0; i < n; ++i) {
        out.print("+CWLAP:(");
        out.print(WiFi.encryptionType(i));
        out.print(",\"");
        out.print(WiFi.SSID(i));
        out.print("\",");
        out.print(WiFi.RSSI(i));
        out.print(",\"");
        out.print(WiFi.BSSIDstr(i));
        out.print("\",");
        out.print(WiFi.channel(i));
        out.println(")");
      }
    }
    WiFi.scanDelete();
    out.println("OK");
  }
  else if (cmd == "AT+CWQAP") {
    wasWiFiConnected = false;
    wifiConnecting = false;
    WiFi.disconnect(false);
    out.println("OK");
  }
  else if (cmd == "AT+CIPSTA?") {
    if (WiFi.status() == WL_CONNECTED) {
      out.print("+CIPSTA:ip:\"");
      out.print(WiFi.localIP());
      out.println("\"");
      out.print("+CIPSTA:gateway:\"");
      out.print(WiFi.gatewayIP());
      out.println("\"");
      out.print("+CIPSTA:netmask:\"");
      out.print(WiFi.subnetMask());
      out.println("\"");
      out.println("OK");
    } else {
      out.println("ERROR");
    }
  }
  // 4. AT+CWSTATE?
  else if (cmd == "AT+CWSTATE?") {
    int state = 0;
    String ssid = "";
    wl_status_t status = WiFi.status();

    if (status == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0) {
      state = 2; // Connected with IP
      ssid = WiFi.SSID();
    } else if (wifiConnecting || (wifiAttempted && status == WL_IDLE_STATUS)) {
      state = 3; // Connecting
      ssid = lastSsid;
    } else if (wifiAttempted) {
      state = 4; // Disconnected
      ssid = "";
    } else {
      state = 0; // Never connected
      ssid = "";
    }

    out.print("+CWSTATE:");
    out.print(state);
    out.print(",\"");
    out.print(ssid);
    out.println("\"");
    out.println("OK");
  }
  // 5. AT+CWJAP?
  else if (cmd == "AT+CWJAP?") {
    if (WiFi.status() == WL_CONNECTED) {
      out.print("+CWJAP:\"");
      out.print(WiFi.SSID());
      out.println("\"");
      out.println("OK");
    } else {
      out.println("ERROR");
    }
  }
  // 6. AT+CWJAP="<ssid>","<password>"
  else if (cmd.startsWith("AT+CWJAP=")) {
    std::vector<String> p;
    if (!parseParams(cmd.substring(9), p) || p.size() != 2 || p[0].length() == 0) {
      out.println("ERROR");
      return;
    }

    String ssid = p[0];
    String pass = p[1];

    wifiAttempted = true;
    lastSsid = ssid;
    wasWiFiConnected = false;

    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false);
    delay(50);

    lastDisconnectReason = 0;
    uint32_t startDisconnects = disconnectCounter;
    wifiConnecting = true;

    if (pass.length() > 0) {
      WiFi.begin(ssid.c_str(), pass.c_str());
    } else {
      WiFi.begin(ssid.c_str());
    }

    // Max wait: 15 seconds (STM32 waits up to 20 s)
    unsigned long startMs = millis();
    bool timedOut = false;
    while (true) {
      if (WiFi.status() == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0) {
        break;
      }
      if (WiFi.status() == WL_NO_SSID_AVAIL || WiFi.status() == WL_CONNECT_FAILED) {
        break;
      }
      if ((disconnectCounter - startDisconnects) >= 2) {
        break;
      }
      if (millis() - startMs >= 15000UL) {
        timedOut = true;
        break;
      }
      delay(100);
    }

    wifiConnecting = false;

    if (WiFi.status() == WL_CONNECTED && (uint32_t)WiFi.localIP() != 0) {
      wasWiFiConnected = true;
      out.println("WIFI CONNECTED");
      out.println("WIFI GOT IP");
      out.println("OK");
    } else {
      wl_status_t failStatus = WiFi.status();
      uint8_t failReason = lastDisconnectReason;

      // Stop any ongoing connection attempts (no auto-reconnect)
      WiFi.disconnect(false);

      int errCode = 4; // 4 = other failure
      if (failReason == WIFI_REASON_NO_AP_FOUND || failStatus == WL_NO_SSID_AVAIL) {
        errCode = 3; // 3 = AP not found
      } else if (failReason == WIFI_REASON_AUTH_FAIL ||
                 failReason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT ||
                 failReason == WIFI_REASON_HANDSHAKE_TIMEOUT ||
                 failReason == WIFI_REASON_MIC_FAILURE ||
                 failReason == WIFI_REASON_AUTH_EXPIRE ||
                 failStatus == WL_CONNECT_FAILED) {
        errCode = 2; // 2 = wrong password
      } else if (timedOut) {
        errCode = 1; // 1 = timeout
      }

      out.print("+CWJAP:");
      out.println(errCode);
      out.println("ERROR");
    }
  }
  // 7. AT+MQTTUSERCFG=<LinkID>,<scheme>,"<client_id>","<username>","<password>",<cert_key_ID>,<CA_ID>,"<path>"
  else if (cmd.startsWith("AT+MQTTUSERCFG=")) {
    std::vector<String> p;
    if (!parseParams(cmd.substring(15), p) || p.size() != 8) {
      out.println("ERROR");
      return;
    }

    long linkId = -1;
    long scheme = -1;
    if (!parseIntStrict(p[0], linkId) || !parseIntStrict(p[1], scheme)) {
      out.println("ERROR");
      return;
    }

    if (linkId != 0 || scheme != 1) {
      out.println("ERROR");
      return;
    }

    mqttConfig.configured = true;
    if (!mqttClient.connected()) {
      mqttConfig.connAttempted = false;
    }
    mqttConfig.clientId = p[2];
    mqttConfig.username = p[3];
    mqttConfig.password = p[4];
    out.println("OK");
  }
  // 8. AT+MQTTCONN=<LinkID>,"<host>",<port>,<reconnect>
  else if (cmd.startsWith("AT+MQTTCONN=")) {
    std::vector<String> p;
    if (!parseParams(cmd.substring(12), p) || p.size() != 4) {
      out.println("ERROR");
      return;
    }

    long linkId = -1;
    long port = -1;
    long reconnect = -1;
    if (!parseIntStrict(p[0], linkId) || !parseIntStrict(p[2], port) || !parseIntStrict(p[3], reconnect)) {
      out.println("ERROR");
      return;
    }

    String host = p[1];
    if (linkId != 0 || host.length() == 0 || port <= 0 || port > 65535 || !mqttConfig.configured) {
      out.println("ERROR");
      return;
    }

    mqttConfig.connAttempted = true;
    mqttConfig.host = host;
    mqttConfig.port = (int)port;
    mqttClient.setServer(host.c_str(), (uint16_t)port);

    bool connected = false;
    if (mqttConfig.username.length() > 0 || mqttConfig.password.length() > 0) {
      connected = mqttClient.connect(mqttConfig.clientId.c_str(), mqttConfig.username.c_str(), mqttConfig.password.c_str());
    } else {
      connected = mqttClient.connect(mqttConfig.clientId.c_str());
    }

    if (connected) {
      wasMQTTConnected = true;
      out.print("+MQTTCONNECTED:0,1,\"");
      out.print(host);
      out.print("\",\"");
      out.print(port);
      out.println("\",\"\",0");
      out.println("OK");
    } else {
      wasMQTTConnected = false;
      out.println("ERROR");
    }
  }
  // 9. AT+MQTTCONN?
  else if (cmd == "AT+MQTTCONN?") {
    int state = 0;
    if (!mqttConfig.configured) {
      state = 0;
    } else if (mqttClient.connected()) {
      state = 4;
    } else if (mqttConfig.connAttempted) {
      state = 3;
    } else {
      state = 1;
    }

    out.print("+MQTTCONN:0,");
    out.print(state);
    out.print(",1,\"");
    out.print(mqttConfig.host);
    out.print("\",");
    out.print(mqttConfig.port);
    out.println(",\"\",0");
    out.println("OK");
  }
  // 10. AT+MQTTCLEAN=0
  else if (cmd == "AT+MQTTCLEAN=0") {
    if (!mqttConfig.configured && !mqttClient.connected()) {
      out.println("ERROR");
      return;
    }
    wasMQTTConnected = false;
    mqttClient.disconnect();
    mqttConfig = MQTTConfig();
    out.println("OK");
  }
  // 11. AT+MQTTPUB=<LinkID>,"<topic>","<data>",<qos>,<retain>
  else if (cmd.startsWith("AT+MQTTPUB=")) {
    std::vector<String> p;
    if (!parseParams(cmd.substring(11), p) || p.size() != 5 || !mqttClient.connected()) {
      out.println("ERROR");
      return;
    }

    long linkId = -1;
    long qos = -1;
    long retainVal = -1;
    if (!parseIntStrict(p[0], linkId) || !parseIntStrict(p[3], qos) || !parseIntStrict(p[4], retainVal)) {
      out.println("ERROR");
      return;
    }

    String topic = p[1];
    String data = p[2];
    if (linkId != 0 || topic.length() == 0) {
      out.println("ERROR");
      return;
    }

    // QoS 0 only
    bool retain = (retainVal != 0);
    if (mqttClient.publish(topic.c_str(), data.c_str(), retain)) {
      out.println("OK");
    } else {
      out.println("ERROR");
    }
  }
  // 12. AT+MQTTSUB=<LinkID>,"<topic>",<qos>
  else if (cmd.startsWith("AT+MQTTSUB=")) {
    std::vector<String> p;
    if (!parseParams(cmd.substring(11), p) || p.size() != 3 || !mqttClient.connected()) {
      out.println("ERROR");
      return;
    }

    long linkId = -1;
    long qos = -1;
    if (!parseIntStrict(p[0], linkId) || !parseIntStrict(p[2], qos)) {
      out.println("ERROR");
      return;
    }

    String topic = p[1];
    if (linkId != 0 || topic.length() == 0) {
      out.println("ERROR");
      return;
    }

    if (mqttClient.subscribe(topic.c_str())) {
      out.println("OK");
    } else {
      out.println("ERROR");
    }
  }
  // 13. AT+SLEEP=<n> and AT+SLEEP?
  else if (cmd.startsWith("AT+SLEEP=")) {
    long mode = -1;
    String paramStr = cmd.substring(9);
    paramStr.trim();
    if (!parseIntStrict(paramStr, mode)) {
      out.println("ERROR");
      return;
    }

    if (mode == 0) {
      WiFi.setSleep(false);
      currentSleepMode = 0;
      out.println("OK");
    } else if (mode == 1) {
      WiFi.setSleep(true);
      currentSleepMode = 1;
      out.println("OK");
    } else {
      out.println("ERROR");
    }
  }
  else if (cmd == "AT+SLEEP?") {
    out.print("+SLEEP:");
    out.println(currentSleepMode);
    out.println("OK");
  }
  // 14. AT+GSLP=<ms>
  else if (cmd.startsWith("AT+GSLP=")) {
    long ms = -1;
    String paramStr = cmd.substring(8);
    paramStr.trim();
    if (!parseIntStrict(paramStr, ms) || ms <= 0) {
      out.println("ERROR");
      return;
    }

    out.println(ms);
    out.println("OK");

    Serial.flush();
    Serial1.flush();
    delay(10);

    esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000ULL);
    esp_deep_sleep_start();
  }
  else {
    out.println("ERROR");
  }
}
