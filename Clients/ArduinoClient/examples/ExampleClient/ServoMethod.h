#pragma once

#include <HomeBot.h>
#include <Servo.h>

// Turns a servo to an angle. params: {"angle": 0-180}
class ServoMethod : public MethodTrigger {
 public:
  ServoMethod(const char* key, int pin) : key_(key), pin_(pin) {}

  const char* key() const override { return key_; }

  Result methodCall(JsonVariantConst params) override {
    if (!params["angle"].is<float>()) return Result::fail("'angle' must be a number");
    float angle = params["angle"];
    if (angle < 0 || angle > 180) return Result::fail("'angle' must be between 0 and 180");

    // attached on first use, so the servo doesn't move when the board starts
    if (!servo_.attached()) servo_.attach(pin_);
    int degrees = static_cast<int>(angle + 0.5f);
    servo_.write(degrees);

    Result result = Result::ok();
    result.data["angle"] = degrees;
    return result;
  }

 private:
  const char* key_;
  int pin_;
  Servo servo_;
};
