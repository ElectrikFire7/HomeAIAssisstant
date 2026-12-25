#pragma once

#include <HomeBot.h>

// Drives a 4 motor car through an L298N, two motors per side. The enable pins
// aren't driven, so leave their jumpers on (full speed).
// params: {"direction": "forward|back|left|right", "ms": 100-3000}
class DriveMethod : public MethodTrigger {
 public:
  DriveMethod(int leftForward, int leftBack, int rightForward, int rightBack)
      : leftForward_(leftForward),
        leftBack_(leftBack),
        rightForward_(rightForward),
        rightBack_(rightBack) {}

  // Call once in setup().
  void begin() {
    pinMode(leftForward_, OUTPUT);
    pinMode(leftBack_, OUTPUT);
    pinMode(rightForward_, OUTPUT);
    pinMode(rightBack_, OUTPUT);
    stop();
  }

  const char* key() const override { return "drive"; }

  Result methodCall(JsonVariantConst params) override {
    const char* direction = params["direction"] | "";
    if (!params["ms"].is<float>()) return reject("'ms' must be a number");
    float ms = params["ms"];
    if (ms < MIN_MS || ms > MAX_MS) return reject("'ms' must be between 100 and 3000");

    // left and right turn on the spot: the two sides run opposite ways
    if (strcmp(direction, "forward") == 0) {
      run(1, 1);
    } else if (strcmp(direction, "back") == 0) {
      run(-1, -1);
    } else if (strcmp(direction, "right") == 0) {
      run(-1, 1);
    } else if (strcmp(direction, "left") == 0) {
      run(1, -1);
    } else {
      return reject("'direction' must be forward, back, left or right");
    }

    duration_ = static_cast<unsigned long>(ms);
    startedAt_ = millis();
    Serial.print("Drive: ");
    Serial.print(direction);
    Serial.print(" for ");
    Serial.print(duration_);
    Serial.println(" ms");
    return Result::pending();
  }

  Result poll() override {
    if (millis() - startedAt_ < duration_) return Result::pending();
    stop();
    Serial.print("Drive: stopped after ");
    Serial.print(millis() - startedAt_);
    Serial.println(" ms");
    Result result = Result::ok();
    result.data["ms"] = duration_;
    return result;
  }

 private:
  static const unsigned long MIN_MS = 100;
  static const unsigned long MAX_MS = 3000;

  Result reject(const char* reason) {
    Serial.print("Drive: rejected, ");
    Serial.println(reason);
    return Result::fail(reason);
  }

  // 1 is forward, -1 is back, 0 is stopped
  void run(int left, int right) {
    digitalWrite(leftForward_, left > 0 ? HIGH : LOW);
    digitalWrite(leftBack_, left < 0 ? HIGH : LOW);
    digitalWrite(rightForward_, right > 0 ? HIGH : LOW);
    digitalWrite(rightBack_, right < 0 ? HIGH : LOW);
  }

  void stop() { run(0, 0); }

  int leftForward_;
  int leftBack_;
  int rightForward_;
  int rightBack_;
  unsigned long duration_ = 0;
  unsigned long startedAt_ = 0;
};
