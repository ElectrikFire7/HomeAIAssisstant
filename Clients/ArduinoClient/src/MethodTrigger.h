#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

// Fills `buffer` with up to `length` bytes of the file, starting at `offset`, and
// returns how many were written (0 means it failed). A retried upload starts
// again from offset 0.
typedef size_t (*FileReader)(uint32_t offset, uint8_t* buffer, size_t length,
                             void* context);

// What a trigger hands back.
//
//   Result r = Result::ok();
//   r.data["temperature"] = 21.5;
//   return r;
struct Result {
  enum Status { DONE, FAILED, PENDING };

  Status status = DONE;
  JsonDocument data;
  char error[64] = {};

  // set by file()
  uint32_t size = 0;
  const char* contentType = nullptr;  // must stay valid, e.g. a string literal
  FileReader reader = nullptr;
  void* context = nullptr;

  static Result ok() { return Result(); }

  static Result fail(const char* reason) {
    Result r;
    r.status = FAILED;
    strncpy(r.error, reason, sizeof(r.error) - 1);
    return r;
  }

  // Not finished: the client calls poll() on every loop until it is.
  static Result pending() {
    Result r;
    r.status = PENDING;
    return r;
  }

  // Sends a file back. `data` may be filled in as well.
  static Result file(uint32_t size, const char* contentType, FileReader reader,
                     void* context = nullptr) {
    Result r;
    r.size = size;
    r.contentType = contentType;
    r.reader = reader;
    r.context = context;
    return r;
  }
};

// Interface for anything that can be triggered by key.
class MethodTrigger {
 public:
  virtual ~MethodTrigger() = default;

  // Unique, non-empty key identifying this trigger.
  virtual const char* key() const = 0;

  // Runs inside HomeBotClient::loop(), so it must return quickly; return
  // Result::pending() for slow work. `params` is only valid during this call.
  virtual Result methodCall(JsonVariantConst params) = 0;

  // Called after methodCall returned Result::pending().
  virtual Result poll() { return Result::fail("poll() is not implemented"); }
};
