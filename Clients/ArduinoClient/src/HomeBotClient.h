#pragma once

#include "Dispatcher.h"
#include "Message.h"
#include "ResultChannel.h"

// Largest message the client sends on the command connection: the registration
// (which carries the description, and on reconnect the device id and token) and
// the acks. About 185 bytes of it are overhead, so the description gets the rest.
#ifndef HOMEBOT_MAX_SEND
#define HOMEBOT_MAX_SEND 768
#endif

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
  bool add(MethodTrigger& trigger) {
    bool added = dispatcher_.add(trigger);
    if (log_) {
      log_->print(added ? "HomeBot: added trigger " : "HomeBot: COULD NOT add trigger ");
      log_->println(trigger.key());
    }
    return added;
  }

  // Optional, e.g. bot.setLog(Serial).
  void setLog(Print& log) {
    log_ = &log;
    results_.setLog(&log);
  }

  bool connected() const { return registered_; }

  // Keeps the connection up and moves the current call along. Call it often.
  void loop() {
    if (WiFi.status() != WL_CONNECTED) {
      if (wasOpen_) {
        wasOpen_ = false;
        log("HomeBot: WiFi lost, command connection dropped");
      }
      dropCommands("WiFi lost");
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
      if (wasOpen_) {
        wasOpen_ = false;
        if (log_) {
          log_->print("HomeBot: command connection closed: ");
          log_->println(ws_.closeReason());
        }
      }
      if (attempted_ && millis() - attemptedAt_ < 5000) return;
      attempted_ = true;
      log("HomeBot: connecting to the server...");
      bool opened = ws_.open(host_, port_, "/ws");
      bool sent = opened && sendRegistration();
      attemptedAt_ = millis();
      if (!sent) {
        ws_.close("registration message could not be built or sent");
        if (log_) {
          log_->print(opened ? "HomeBot: websocket opened but registration failed: "
                             : "HomeBot: cannot connect: ");
          log_->println(ws_.closeReason());
        }
        wasOpen_ = false;
      } else {
        wasOpen_ = true;
        log("HomeBot: websocket open, registration sent");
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
      log("HomeBot: server went quiet (no ping or message), reconnecting");
      dropCommands("server went quiet");
    }
  }

  void dropCommands(const char* why = "dropped") {
    ws_.close(why);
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
    logRaw("registration reply", text, length);
    JsonDocument reply;
    if (deserializeJson(reply, text, length)) {
      log("HomeBot: registration reply is not valid JSON");
      return;
    }
    const char* id = reply["device_id"];
    const char* token = reply["token"];
    if (!id || !token || strlen(id) >= sizeof(deviceId_) ||
        strlen(token) >= sizeof(token_)) {
      log("HomeBot: registration reply has no usable device_id/token");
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
    logRaw("received", text, length);
    homebot::Message message;
    if (!message.parse(text, length)) {
      log("HomeBot: ignoring an invalid message (see the raw text above)");
      return;
    }
    if (log_) {
      log_->print("HomeBot: command key=");
      log_->print(message.key);
      log_->print(" request_id=");
      log_->print(message.requestId ? message.requestId : "(none, broadcast)");
      log_->print(" params=");
      serializeJson(message.params, *log_);
      log_->println();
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
      if (!send(ack)) {  // the server never heard us, so don't run it
        log("HomeBot: could not send the ack, NOT running the command");
        return;
      }
      if (log_) {
        log_->print("HomeBot: ack sent: ");
        log_->println(error ? "rejected" : "ok");
      }
    }
    if (error) return;
    log("HomeBot: running the trigger");

    // broadcasts have no request_id and get no result
    strcpy(requestId_, message.requestId ? message.requestId : "");
    Result result = trigger->methodCall(message.params);
    if (result.status == Result::PENDING) {
      log("HomeBot: trigger is still working (pending)");
      running_ = trigger;
    } else {
      finish(result);
    }
  }

  void finish(const Result& result) {
    running_ = nullptr;
    if (log_) {
      log_->print("HomeBot: trigger finished: ");
      log_->print(result.status == Result::FAILED ? "FAILED" : "done");
      if (result.status == Result::FAILED) {
        log_->print(" (");
        log_->print(result.error);
        log_->print(")");
      }
      if (result.reader) {
        log_->print(", file ");
        log_->print(result.size);
        log_->print(" bytes ");
        log_->print(result.contentType);
      }
      if (!result.data.isNull()) {
        log_->print(", data=");
        serializeJson(result.data, *log_);
      }
      log_->println();
      log_->println(*requestId_ ? "HomeBot: uploading the result" : "HomeBot: broadcast, no result to send");
    }
    if (*requestId_) results_.start(requestId_, result);
  }

  bool send(const JsonDocument& message) {
    char text[HOMEBOT_MAX_SEND];
    if (measureJson(message) >= sizeof(text)) {
      if (log_) {
        log_->print("HomeBot: message too large to send: ");
        log_->print(measureJson(message));
        log_->print(" bytes, max ");
        log_->println(sizeof(text) - 1);
      }
      return false;
    }
    size_t length = serializeJson(message, text, sizeof(text));
    return ws_.sendText(text, length);
  }

  void log(const char* line) {
    if (log_) log_->println(line);
  }

  // The exact bytes that arrived, as text.
  void logRaw(const char* what, const char* text, size_t length) {
    if (!log_) return;
    log_->print("HomeBot: ");
    log_->print(what);
    log_->print(" (");
    log_->print(length);
    log_->print(" bytes): ");
    log_->write(reinterpret_cast<const uint8_t*>(text), length);
    log_->println();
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
  bool wasOpen_ = false;  // to log when an open connection goes away
  unsigned long attemptedAt_ = 0;
  Print* log_ = nullptr;
};
