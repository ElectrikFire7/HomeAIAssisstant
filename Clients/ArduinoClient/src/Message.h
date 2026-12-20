#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

namespace homebot {

// Wire format: {"key": "<str>", "params": {<json object>}}
// "request_id" is present when the server expects an ack and a result.
struct Message {
  JsonDocument document;  // owns everything below
  const char* key = nullptr;
  JsonVariantConst params;
  const char* requestId = nullptr;

  // False if the text doesn't match the contract.
  bool parse(const char* text, size_t length) {
    if (deserializeJson(document, text, length)) return false;
    key = document["key"].as<const char*>();
    if (!key || !*key) return false;
    params = document["params"];
    if (!params.is<JsonObjectConst>()) return false;
    JsonVariantConst id = document["request_id"];
    requestId = id.as<const char*>();
    if (!id.isNull() && !requestId) return false;
    // the server uses UUIDs
    return !requestId || strlen(requestId) < 40;
  }
};

}  // namespace homebot
