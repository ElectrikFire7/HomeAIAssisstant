#pragma once

// ArduinoGraphics must come before Arduino_LED_Matrix.
#include <ArduinoGraphics.h>
#include <Arduino_LED_Matrix.h>
#include <HomeBot.h>

// Scrolls a message across the onboard LED matrix.
// params: {"message": "<up to 64 characters>"}
//
// One frame is drawn per poll(), instead of using endText(SCROLL_LEFT), which
// would block the client until the whole message had gone past.
class LedMessage : public MethodTrigger {
 public:
  // Call once in setup().
  void begin() { matrix_.begin(); }

  const char* key() const override { return "led"; }

  Result methodCall(JsonVariantConst params) override {
    const char* message = params["message"];
    Serial.println("led: called");
    if (!message || !*message) return reject("'message' must be a non-empty string");
    if (strlen(message) >= sizeof(text_)) return reject("'message' is too long");

    size_t i = 0;
    for (; message[i]; i++) text_[i] = toupper(static_cast<unsigned char>(message[i]));
    text_[i] = '\0';

    Serial.print("led: scrolling \"");
    Serial.print(text_);
    Serial.println("\"");
    x_ = MATRIX_WIDTH;  // start just off the right edge
    drawFrame();
    return Result::pending();
  }

  Result poll() override {
    if (millis() - drawnAt_ < FRAME_MS) return Result::pending();
    // done once the last character has left on the left
    if (--x_ < -static_cast<int>(strlen(text_)) * CHAR_WIDTH) {
      Serial.println("led: finished scrolling");
      Result result = Result::ok();
      result.data["text"] = static_cast<const char*>(text_);
      return result;
    }
    drawFrame();
    return Result::pending();
  }

 private:
  static const int MATRIX_WIDTH = 12;
  static const int CHAR_WIDTH = 5;  // Font_5x7
  static const unsigned long FRAME_MS = 100;

  Result reject(const char* reason) {
    Serial.print("led: rejected, ");
    Serial.println(reason);
    return Result::fail(reason);
  }

  void drawFrame() {
    matrix_.beginDraw();
    matrix_.clear();
    matrix_.stroke(0xFFFFFFFF);
    matrix_.textFont(Font_5x7);
    matrix_.text(text_, x_, 1);
    matrix_.endDraw();
    drawnAt_ = millis();
  }

  ArduinoLEDMatrix matrix_;
  char text_[65] = {};
  int x_ = 0;
  unsigned long drawnAt_ = 0;
};
