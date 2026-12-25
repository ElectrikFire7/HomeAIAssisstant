#pragma once

#include <Arduino.h>
#include <WiFiS3.h>

// Largest incoming message. Bigger ones are skipped.
#ifndef HOMEBOT_MAX_MESSAGE
#define HOMEBOT_MAX_MESSAGE 1024
#endif

namespace homebot {

// The part of the websocket protocol (RFC 6455) that HomeBot needs, client side
// only. One WiFiClient is reused for the lifetime of the object.
class WebSocket {
 public:
  static const uint8_t TEXT = 0x1;
  static const uint8_t BINARY = 0x2;

  // Connects and upgrades. Blocks for at most a few seconds.
  bool open(const char* host, uint16_t port, const char* path) {
    close();
    if (!client_.connect(host, port)) {
      client_.stop();  // frees the socket on the WiFi module
      reason_ = "TCP connect failed (wrong IP/port, server down, or firewall)";
      return false;
    }
    char request[256];
    int n = snprintf(request, sizeof(request),
                     "GET %s HTTP/1.1\r\n"
                     "Host: %s:%u\r\n"
                     "Upgrade: websocket\r\n"
                     "Connection: Upgrade\r\n"
                     "Sec-WebSocket-Key: SG9tZUJvdEFyZHVpbm8xIQ==\r\n"
                     "Sec-WebSocket-Version: 13\r\n\r\n",
                     path, host, static_cast<unsigned>(port));
    if (n <= 0 || n >= static_cast<int>(sizeof(request))) {
      client_.stop();
      reason_ = "upgrade request too long";
      return false;
    }
    if (!writeAll(reinterpret_cast<const uint8_t*>(request), n)) {
      client_.stop();
      reason_ = "could not send the upgrade request";
      return false;
    }
    if (!readUpgrade()) {  // sets reason_
      client_.stop();
      return false;
    }
    open_ = true;
    length_ = consumed_ = 0;
    skip_ = 0;
    lastReceive_ = lastCheck_ = millis();
    return true;
  }

  // Why the connection last closed, for the log.
  const char* closeReason() const { return reason_; }

  void close(const char* reason = "closed by this side") {
    if (open_) {
      client_.stop();
      reason_ = reason;
    }
    open_ = false;
    length_ = consumed_ = 0;
    skip_ = 0;
  }

  bool isOpen() const { return open_; }

  // Milliseconds since anything arrived. The server pings every 20 s.
  unsigned long idleTime() const { return millis() - lastReceive_; }

  bool sendText(const char* text, size_t length) {
    return sendFrame(TEXT, reinterpret_cast<const uint8_t*>(text), length);
  }

  bool sendBinary(const uint8_t* data, size_t length) {
    return sendFrame(BINARY, data, length);
  }

  // Doesn't wait for data. Returns true when a text message is ready; it stays
  // valid until the next call. It is not null terminated.
  bool receive(const char*& message, size_t& length) {
    if (!open_) return false;
    discardConsumed();
    if (takeMessage(message, length)) return true;
    if (!open_) return false;
    fill();
    return open_ && takeMessage(message, length);
  }

 private:
  void discardConsumed() {
    if (!consumed_) return;
    length_ -= consumed_;
    memmove(buffer_, buffer_ + consumed_, length_);
    consumed_ = 0;
  }

  void fill() {
    int available = client_.available();
    if (available <= 0) {
      if (millis() - lastCheck_ >= 1000) {
        lastCheck_ = millis();
        if (!client_.connected()) close("TCP connection lost (server gone, WiFi or router dropped it)");
      }
      return;
    }
    size_t space = sizeof(buffer_) - length_;
    size_t wanted = min(static_cast<size_t>(available), space);
    if (!wanted) return;
    int n = client_.read(buffer_ + length_, wanted);
    if (n <= 0) return;
    length_ += n;
    lastReceive_ = millis();
  }

  bool takeMessage(const char*& message, size_t& length) {
    while (true) {
      if (skip_) {  // rest of an oversized frame
        size_t n = length_ < skip_ ? length_ : skip_;
        skip_ -= n;
        consumed_ = n;
        discardConsumed();
        if (skip_) return false;
      }
      if (length_ < 2) return false;

      uint8_t opcode = buffer_[0] & 0x0F;
      bool final = buffer_[0] & 0x80;
      bool masked = buffer_[1] & 0x80;
      uint32_t size = buffer_[1] & 0x7F;
      size_t header = 2;
      if (size == 126) {
        if (length_ < 4) return false;
        size = (static_cast<uint32_t>(buffer_[2]) << 8) | buffer_[3];
        header = 4;
      } else if (size == 127) {
        if (length_ < 10) return false;
        if (buffer_[2] || buffer_[3] || buffer_[4] || buffer_[5]) {
          close("frame larger than 4 GB");
          return false;
        }
        size = (static_cast<uint32_t>(buffer_[6]) << 24) |
               (static_cast<uint32_t>(buffer_[7]) << 16) |
               (static_cast<uint32_t>(buffer_[8]) << 8) | buffer_[9];
        header = 10;
      }
      // a server never masks, and never needs to fragment what it sends us
      if (masked || !final || opcode == 0) {
        close("unsupported frame (masked or fragmented)");
        return false;
      }
      if (size > HOMEBOT_MAX_MESSAGE) {
        skip_ = header + size;
        continue;
      }
      if (length_ < header + size) return false;

      uint8_t* payload = buffer_ + header;
      consumed_ = header + size;
      if (opcode == TEXT) {
        message = reinterpret_cast<const char*>(payload);
        length = size;
        return true;
      }
      if (opcode == 0x8) {  // close
        sendFrame(0x8, payload, size >= 2 ? 2 : 0);
        snprintf(closeText_, sizeof(closeText_), "server sent a close frame, code %u",
                 size >= 2 ? static_cast<unsigned>((payload[0] << 8) | payload[1]) : 0u);
        close(closeText_);
        return false;
      }
      if (opcode == 0x9) sendFrame(0xA, payload, size);  // ping -> pong
      discardConsumed();
    }
  }

  // Client frames must be masked. The data is copied, so the caller's is untouched.
  bool sendFrame(uint8_t opcode, const uint8_t* data, size_t length) {
    if (!open_ || length > 0xFFFF) return false;
    uint8_t mask[4];
    for (uint8_t& byte : mask) byte = random(256);

    size_t used = 0;
    frame_[used++] = 0x80 | opcode;
    if (length < 126) {
      frame_[used++] = 0x80 | length;
    } else {
      frame_[used++] = 0x80 | 126;
      frame_[used++] = length >> 8;
      frame_[used++] = length & 0xFF;
    }
    memcpy(frame_ + used, mask, 4);
    used += 4;

    size_t sent = 0;
    do {
      while (sent < length && used < sizeof(frame_)) {
        frame_[used++] = data[sent] ^ mask[sent % 4];
        sent++;
      }
      if (!writeAll(frame_, used)) {
        close("write to the server failed");
        return false;
      }
      used = 0;
    } while (sent < length);
    return true;
  }

  bool writeAll(const uint8_t* data, size_t length) {
    return client_.write(data, length) == length;
  }

  // Reads the HTTP response headers and checks for "101 Switching Protocols".
  bool readUpgrade() {
    char status[16] = {};
    size_t statusLength = 0;
    size_t received = 0;
    uint8_t ending = 0;  // how much of "\r\n\r\n" has been seen
    unsigned long start = millis();
    while (millis() - start < 5000) {
      if (client_.available() <= 0) {
        delay(5);
        continue;
      }
      int c = client_.read();
      if (c < 0) continue;
      received++;
      if (statusLength < sizeof(status) - 1) status[statusLength++] = c;
      if (c == (ending % 2 ? '\n' : '\r')) {
        ending++;
      } else {
        ending = c == '\r' ? 1 : 0;
      }
      if (ending == 4) {
        if (strstr(status, " 101")) return true;
        for (char& ch : status) {
          if (ch == '\r' || ch == '\n') ch = '\0';
        }
        snprintf(closeText_, sizeof(closeText_), "upgrade refused, server said \"%s\"", status);
        reason_ = closeText_;
        return false;
      }
    }
    snprintf(closeText_, sizeof(closeText_), "no upgrade reply in 5 s (%u bytes received)",
             static_cast<unsigned>(received));
    reason_ = closeText_;
    return false;
  }

  WiFiClient client_;
  bool open_ = false;
  const char* reason_ = "never opened";
  char closeText_[48] = {};
  uint8_t buffer_[HOMEBOT_MAX_MESSAGE + 10];
  size_t length_ = 0;    // bytes held in buffer_
  size_t consumed_ = 0;  // bytes of the message last handed out
  uint32_t skip_ = 0;
  uint8_t frame_[1032];
  unsigned long lastReceive_ = 0;
  unsigned long lastCheck_ = 0;
};

}  // namespace homebot
