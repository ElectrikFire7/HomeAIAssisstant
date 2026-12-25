#include <HomeBot.h>

#include "CameraMethod.h"
#include "DriveMethod.h"
#include "LedMessage.h"
#include "ServoMethod.h"

// Fill these in before uploading. Don't commit your real WiFi password.
const char* WIFI_SSID = "your wifi";
const char* WIFI_PASSWORD = "your wifi password";
const char* SERVER_HOST = "192.168.1.12";  // LAN IP of the PC running the server
const uint16_t SERVER_PORT = 8000;

// Prints params["message"] to the Serial Monitor.
class PrintMessage : public MethodTrigger {
 public:
  const char* key() const override { return "print_message"; }

  Result methodCall(JsonVariantConst params) override {
    Serial.print("Message: ");
    Serial.println(params["message"] | "(none)");
    return Result::ok();
  }
};

PrintMessage printMessage;
LedMessage ledMessage;
ServoMethod servo1("servo1", 9);
DriveMethod drive(7, 8, 2, 4);  // left forward/back, right forward/back
CameraMethod camera(5);  // SPI chip select; SCK D13, MISO D12, MOSI D11
// The agent reads this to learn what the board can do. Keep it under about 550
// characters, or registration won't fit in the client's send buffer (see
// HOMEBOT_MAX_SEND in HomeBotClient.h; the Serial log says if it is too long).
const char* DESCRIPTION =
    "This is an Arduino uno r4 wifi robot car with a camera fixed right at the front. Use this camera to determine where it is."
    "method led(message) message (String) scrolls on led matrix; "
    "servo1(angle: 0-180) sets the servo1 angle (integer); "
    "drive(direction: forward|back|left|right, ms: 100-3000) drives the car front or back or rotates left and right (ms: should be int) "
    "take_picture(resolution: qvga|vga|hd|qxga) takes photo with mentioned resolution formart";
HomeBotClient bot(SERVER_HOST, SERVER_PORT, "uno-r4", DESCRIPTION);

void connectWiFi() {
  Serial.print("WiFi: connecting to ");
  Serial.print(WIFI_SSID);
  while (WiFi.begin(WIFI_SSID, WIFI_PASSWORD) != WL_CONNECTED) {
    Serial.print(".");
    delay(2000);
  }
  Serial.println(" connected");
  // the router hands out the address a moment after "connected"
  unsigned long waitStart = millis();
  while (WiFi.localIP() == IPAddress(0, 0, 0, 0) && millis() - waitStart < 10000) {
    delay(100);
  }
  Serial.print("WiFi: IP ");
  Serial.print(WiFi.localIP());
  Serial.print(", signal ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");
}

void setup() {
  drive.begin();  // first, so the motors are held stopped while WiFi connects
  Serial.begin(9600);
  while (!Serial && millis() < 3000) {
  }  // give the Serial Monitor a moment to attach
  Serial.println("Setup: starting");
  Serial.println("Setup: motors stopped");

  Serial.println("Setup: LED matrix");
  ledMessage.begin();
  Serial.println("Setup: camera");
  camera.begin();
  connectWiFi();

  bot.setLog(Serial);
  Serial.print("Setup: server ");
  Serial.print(SERVER_HOST);
  Serial.print(":");
  Serial.println(SERVER_PORT);
  bot.add(printMessage);
  bot.add(ledMessage);
  bot.add(servo1);
  bot.add(drive);
  bot.add(camera);
  Serial.println("Setup: triggers added (print_message, led, servo1, drive, take_picture)");
  Serial.println("Setup: done, entering loop");
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("WiFi: connection lost, reconnecting");
    connectWiFi();
  }
  bot.loop();
}
