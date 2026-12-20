#pragma once

#include "MethodTrigger.h"
#include "WebSocket.h"

namespace homebot {

// Uploads one result over the second websocket, a step per loop(). The result is
// kept until the server confirms or rejects it.
class ResultChannel {
 public:
  void setLog(Print* log) { log_ = log; }

  bool active() const { return state_ != IDLE; }

  void start(const char* requestId, const Result& result) {
    strncpy(requestId_, requestId, sizeof(requestId_) - 1);
    result_ = result;
    state_ = CONNECT;
    wait_ = 0;
    since_ = millis();
  }

  // The server reports a task as done just before it confirms it to us, so the
  // next command can overtake the confirmation. Waits briefly for it.
  void settle(const char* host, uint16_t port, const char* deviceId, const char* token) {
    unsigned long start = millis();
    while (state_ == WAIT_REPLY && millis() - start < 1000) {
      loop(host, port, deviceId, token);
      delay(5);
    }
  }

  // Drops the connection but keeps the result, to be sent again later.
  void disconnect() {
    ws_.close();
    if (active()) state_ = CONNECT;
  }

  void loop(const char* host, uint16_t port, const char* deviceId, const char* token) {
    if (state_ == IDLE) return;
    if (state_ == CONNECT) {
      if (millis() - since_ >= wait_) connect(host, port, deviceId, token);
      return;
    }

    const char* text;
    size_t length;
    if (ws_.receive(text, length)) {
      handleReply(text, length);
      return;
    }
    if (!ws_.isOpen()) return retry("connection lost");
    if ((state_ == WAIT_READY || state_ == WAIT_REPLY) && millis() - since_ > 10000) {
      return retry("no reply");
    }

    if (state_ == SEND_HEADER) {
      sendHeader();
    } else if (state_ == SEND_FILE) {
      sendChunk();
    } else if (state_ == SEND_END) {
      sendEnd();
    }
  }

 private:
  enum State { IDLE, CONNECT, WAIT_READY, SEND_HEADER, SEND_FILE, SEND_END, WAIT_REPLY };

  void connect(const char* host, uint16_t port, const char* deviceId,
               const char* token) {
    if (!ws_.open(host, port, "/ws/results")) return retry("cannot connect");
    JsonDocument credentials;
    credentials["device_id"] = deviceId;
    credentials["token"] = token;
    char text[160];
    size_t length = serializeJson(credentials, text, sizeof(text));
    if (!ws_.sendText(text, length)) return retry("send failed");
    state_ = WAIT_READY;
    since_ = millis();
  }

  void handleReply(const char* text, size_t length) {
    JsonDocument reply;
    if (deserializeJson(reply, text, length)) return;
    const char* type = reply["type"] | "";
    if (state_ == WAIT_READY && strcmp(type, "ready") == 0) {
      state_ = SEND_HEADER;
    } else if (strcmp(type, "stored") == 0 || strcmp(type, "rejected") == 0) {
      // "rejected" is final: resending the same result would fail again
      if (log_) {
        log_->print("HomeBot: result ");
        log_->println(type);
      }
      ws_.close();
      result_ = Result();
      state_ = IDLE;
    }
  }

  void sendHeader() {
    char text[768];
    JsonDocument header;
    header["type"] = "result";
    header["request_id"] = requestId_;
    header["status"] = result_.status == Result::FAILED ? "failed" : "done";
    header["data"] = result_.data;
    if (result_.status == Result::FAILED) header["error"] = result_.error;
    if (result_.reader) header["content_type"] = result_.contentType;
    header["size"] = result_.reader ? result_.size : 0;

    if (header.overflowed() || result_.data.overflowed() ||
        measureJson(header) >= sizeof(text)) {
      result_ = Result::fail("result data too large");
      return;  // send the failure on the next loop
    }
    size_t length = serializeJson(header, text, sizeof(text));
    if (!ws_.sendText(text, length)) return retry("send failed");
    offset_ = 0;
    state_ = result_.reader && result_.size ? SEND_FILE : SEND_END;
  }

  void sendChunk() {
    uint8_t chunk[1024];
    uint32_t wanted = min(result_.size - offset_, static_cast<uint32_t>(sizeof(chunk)));
    size_t n = result_.reader(offset_, chunk, wanted, result_.context);
    if (n == 0 || n > wanted) {
      // the announced size can't be met, so report the failure instead
      ws_.close();
      result_ = Result::fail("could not read the file");
      state_ = CONNECT;
      wait_ = 0;
      return;
    }
    if (!ws_.sendBinary(chunk, n)) return retry("send failed");
    offset_ += n;
    if (offset_ == result_.size) state_ = SEND_END;
  }

  void sendEnd() {
    char text[80];
    int length = snprintf(text, sizeof(text), "{\"type\":\"end\",\"request_id\":\"%s\"}",
                          requestId_);
    if (!ws_.sendText(text, length)) return retry("send failed");
    state_ = WAIT_REPLY;
    since_ = millis();
  }

  void retry(const char* reason) {
    if (log_) {
      log_->print("HomeBot: result upload will retry: ");
      log_->println(reason);
    }
    ws_.close();
    state_ = CONNECT;
    wait_ = 2000;
    since_ = millis();
  }

  WebSocket ws_;
  State state_ = IDLE;
  Result result_;
  char requestId_[40] = {};
  uint32_t offset_ = 0;
  unsigned long since_ = 0;
  unsigned long wait_ = 0;
  Print* log_ = nullptr;
};

}  // namespace homebot
