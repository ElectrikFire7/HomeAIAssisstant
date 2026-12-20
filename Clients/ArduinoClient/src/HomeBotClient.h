#pragma once

#include "Dispatcher.h"
#include "Message.h"
#include "ResultChannel.h"

// Connects to a HomeBot server and runs triggers when it asks.
//
//   HomeBotClient bot("192.168.1.10", 8000);
//   bot.add(myTrigger);        // in setup(), after joining WiFi
//   bot.loop();                // in loop()
//
// One call is handled at a time; others are rejected as "busy" meanwhile. The
// strings passed to the constructor must stay valid (string literals are fine).
class HomeBotClient {
 public:
  HomeBotClient(const char* host, uint16_t port = 8000, const char* name = "uno-r4",
                const char* description = "Arduino client")
      : host_(host), port_(port), name_(name), description_(description) {}

  // Call before loop(). False if the key is empty or taken, or there is no room.
  bool add(MethodTrigger& trigger) { return dispatcher_.add(trigger); }

  // Optional, e.g. bot.setLog(Serial).
  void setLog(Print& log) {
    log_ = &log;
    results_.setLog(&log);
  }

  bool connected() const { return registered_; }

  // Keeps the connection up and moves the current call along. Call it often.
  void loop() {
    if (WiFi.status() != WL_CONNECTED) {
      dropCommands();
      results_.disconnect();
    } else {
      serviceCommands();
      if (registered_) results_.loop(host_, port_, deviceId_, token_);
    }
    if (running_) {
      Result result = running_->poll();
      if (result.status != Result::PENDING) finish(result);
    }
  }

 private:
  void serviceCommands() {
    if (!ws_.isOpen()) {
      registered_ = false;
      if (attempted_ && millis() - attemptedAt_ < 5000) return;
      attempted_ = true;
      bool sent = ws_.open(host_, port_, "/ws") && sendRegistration();
      attemptedAt_ = millis();
      if (!sent) {
        log("HomeBot: cannot reach the server");
        ws_.close();
      }
      return;
    }

    const char* text;
    size_t length;
    if (ws_.receive(text, length)) {
      if (registered_) {
        handleCommand(text, length);
      } else {
        handleRegistered(text, length);
      }
    } else if (ws_.isOpen() && ws_.idleTime() > (registered_ ? 60000UL : 10000UL)) {
      log("HomeBot: server went quiet, reconnecting");
      dropCommands();
    }
  }

  void dropCommands() {
    ws_.close();
    registered_ = false;
  }

  bool sendRegistration() {
    JsonDocument message;
    message["key"] = "register";
    JsonObject params = message["params"].to<JsonObject>();
    params["name"] = name_;
    params["description"] = description_;
    if (*deviceId_) {  // keeps the same identity on reconnect
      params["device_id"] = deviceId_;
      params["token"] = token_;
    }
    return send(message);
  }

  void handleRegistered(const char* text, size_t length) {
    JsonDocument reply;
    if (deserializeJson(reply, text, length)) return;
    const char* id = reply["device_id"];
    const char* token = reply["token"];
    if (!id || !token || strlen(id) >= sizeof(deviceId_) ||
        strlen(token) >= sizeof(token_)) {
      return;
    }
    strcpy(deviceId_, id);
    strcpy(token_, token);
    registered_ = true;
    if (log_) {
      log_->print("HomeBot: connected as device ");
      log_->println(deviceId_);
    }
  }

  void handleCommand(const char* text, size_t length) {
    homebot::Message message;
    if (!message.parse(text, length)) {
      log("HomeBot: ignoring an invalid message");
      return;
    }
    results_.settle(host_, port_, deviceId_, token_);
    MethodTrigger* trigger = dispatcher_.find(message.key);
    const char* error = nullptr;
    if (!trigger) {
      error = "unknown key";
    } else if (running_ || results_.active()) {
      error = "busy";
    }
    if (error && log_) {
      log_->print("HomeBot: rejected ");
      log_->print(message.key);
      log_->print(": ");
      log_->println(error);
    }

    if (message.requestId) {  // ack first, then start the work
      JsonDocument ack;
      ack["type"] = "ack";
      ack["request_id"] = message.requestId;
      ack["status"] = error ? "rejected" : "ok";
      if (error) ack["error"] = error;
      if (!send(ack)) return;  // the server never heard us, so don't run it
    }
    if (error) return;

    // broadcasts have no request_id and get no result
    strcpy(requestId_, message.requestId ? message.requestId : "");
    Result result = trigger->methodCall(message.params);
    if (result.status == Result::PENDING) {
      running_ = trigger;
    } else {
      finish(result);
    }
  }

  void finish(const Result& result) {
    running_ = nullptr;
    if (*requestId_) results_.start(requestId_, result);
  }

  bool send(const JsonDocument& message) {
    char text[384];
    if (measureJson(message) >= sizeof(text)) return false;
    size_t length = serializeJson(message, text, sizeof(text));
    return ws_.sendText(text, length);
  }

  void log(const char* line) {
    if (log_) log_->println(line);
  }

  const char* host_;
  uint16_t port_;
  const char* name_;
  const char* description_;

  homebot::Dispatcher dispatcher_;
  homebot::WebSocket ws_;
  homebot::ResultChannel results_;
  MethodTrigger* running_ = nullptr;  // waiting for poll() to finish

  char deviceId_[40] = {};
  char token_[64] = {};
  char requestId_[40] = {};
  bool registered_ = false;
  bool attempted_ = false;
  unsigned long attemptedAt_ = 0;
  Print* log_ = nullptr;
};
