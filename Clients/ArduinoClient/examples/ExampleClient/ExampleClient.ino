#include <HomeBot.h>

#include "DriveMethod.h"
#include "LedMessage.h"
#include "ServoMethod.h"

// Fill these in before uploading. Don't commit your real WiFi password.
const char* WIFI_SSID = "Ghadi detergent 5G";
const char* WIFI_PASSWORD = "gadha508";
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
// The agent reads this to learn what the board can do. Keep it under 200
// characters, or registration won't fit in the client's send buffer.
const char* DESCRIPTION =
    "Robot car. print_message(message); led(message) scrolls on matrix; "
    "servo1(angle: 0-180); "
    "drive(direction: forward|back|left|right, ms: 100-3000)";
HomeBotClient bot(SERVER_HOST, SERVER_PORT, "uno-r4", DESCRIPTION);

void connectWiFi() {
  Serial.print("Connecting to WiFi");
  while (WiFi.begin(WIFI_SSID, WIFI_PASSWORD) != WL_CONNECTED) {
    Serial.print(".");
    delay(2000);
  }
  Serial.println(" connected");
}

void setup() {
  drive.begin();  // first, so the motors are held stopped while WiFi connects
  Serial.begin(9600);
  while (!Serial && millis() < 3000) {
  }  // give the Serial Monitor a moment to attach

  ledMessage.begin();
  connectWiFi();
  bot.setLog(Serial);
  bot.add(printMessage);
  bot.add(ledMessage);
  bot.add(servo1);
  bot.add(drive);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) connectWiFi();
  bot.loop();
}
