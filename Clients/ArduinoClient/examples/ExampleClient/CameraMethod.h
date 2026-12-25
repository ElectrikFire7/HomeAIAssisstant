#pragma once

#include <Arducam_Mega.h>
#include <HomeBot.h>
#include <SPI.h>

// Takes a JPEG with an Arducam Mega (SPI) and sends it back as a file.
// params: {"resolution": "qvga|vga|hd|qxga"}  (optional, default "vga")
//
// The photo stays in the camera's own buffer, because the board's RAM is far too
// small to hold it. It is read out in chunks while it uploads.
class CameraMethod : public MethodTrigger {
 public:
  explicit CameraMethod(int csPin) : camera_(csPin), csPin_(csPin) {}

  // Call once in setup(). Returns false if the camera did not answer.
  bool begin() {
    Serial.print("Camera: initialising, CS on pin ");
    Serial.println(csPin_);
    // Camera.begin() waits forever for the camera to answer, so check first.
    if (!probe()) {
      ready_ = false;
      return false;
    }
    unsigned long start = millis();
    CamStatus status = camera_.begin();
    ready_ = status == CAM_ERR_SUCCESS;
    Serial.print("Camera: begin() returned ");
    Serial.print(status);
    Serial.print(" after ");
    Serial.print(millis() - start);
    Serial.println(ready_ ? " ms, ready" : " ms, NOT FOUND - check wiring/CS pin/power");
    return ready_;
  }

  const char* key() const override { return "take_picture"; }

  Result methodCall(JsonVariantConst params) override {
    const char* name = params["resolution"] | "vga";
    Serial.print("Camera: take_picture called, resolution=");
    Serial.println(name);

    if (!ready_) return reject("camera not available (begin() failed)");
    if (!lookup(name, mode_)) return reject("'resolution' must be qvga, vga, hd or qxga");

    uint32_t size = capture();
    if (size == 0) return reject("could not take the picture");

    Serial.print("Camera: handing ");
    Serial.print(size);
    Serial.println(" byte JPEG to the uploader");
    return Result::file(size, "image/jpeg", &CameraMethod::read, this);
  }

 private:
  // SPI read of one camera register, same framing as the library uses.
  uint8_t readReg(uint8_t address) {
    digitalWrite(csPin_, LOW);
    SPI.transfer(address & 0x7F);
    SPI.transfer(0x00);
    uint8_t value = SPI.transfer(0x00);
    digitalWrite(csPin_, HIGH);
    return value;
  }

  // Resets the camera and waits (max 2 s) for it to report idle, which is what
  // the library's begin() does without a timeout. Prints the raw bytes read.
  bool probe() {
    SPI.begin();
    pinMode(csPin_, OUTPUT);
    digitalWrite(csPin_, HIGH);
    delay(100);

    digitalWrite(csPin_, LOW);
    SPI.transfer(0x07 | 0x80);  // sensor reset register
    SPI.transfer(1 << 6);       // reset
    digitalWrite(csPin_, HIGH);

    unsigned long start = millis();
    uint8_t state = 0;
    uint8_t last = 0xA5;
    while (millis() - start < 2000) {
      state = readReg(0x44);  // sensor state
      if (state != last) {
        Serial.print("Camera: probe, state register = 0x");
        Serial.println(state, HEX);
        last = state;
      }
      if ((state & 0x03) == 0x02) break;  // idle
      delay(10);
    }

    if ((state & 0x03) != 0x02) {
      Serial.print("Camera: NO RESPONSE (last state 0x");
      Serial.print(state, HEX);
      Serial.println("). 0xFF = MISO floating/not connected, 0x00 = no power or CS wrong.");
      Serial.println("Camera: check power, GND, SCK=D13, MISO=D12, MOSI=D11, CS=D9. Skipping camera.");
      return false;
    }
    Serial.print("Camera: probe ok, sensor id 0x");
    Serial.println(readReg(0x40), HEX);
    return true;
  }

  Result reject(const char* reason) {
    Serial.print("Camera: rejected, ");
    Serial.println(reason);
    return Result::fail(reason);
  }

  static bool lookup(const char* name, CAM_IMAGE_MODE& mode) {
    if (strcmp(name, "qvga") == 0) mode = CAM_IMAGE_MODE_QVGA;
    else if (strcmp(name, "vga") == 0) mode = CAM_IMAGE_MODE_VGA;
    else if (strcmp(name, "hd") == 0) mode = CAM_IMAGE_MODE_HD;
    else if (strcmp(name, "qxga") == 0) mode = CAM_IMAGE_MODE_QXGA;  // 3MP
    else return false;
    return true;
  }

  // Takes a picture and returns its size in bytes, or 0 on failure.
  uint32_t capture() {
    Serial.println("Camera: capturing...");
    unsigned long start = millis();
    CamStatus status = camera_.takePicture(mode_, CAM_IMAGE_PIX_FMT_JPG);
    Serial.print("Camera: takePicture() returned ");
    Serial.print(status);
    Serial.print(" after ");
    Serial.print(millis() - start);
    Serial.println(" ms");
    if (status != CAM_ERR_SUCCESS) return 0;

    size_ = camera_.getReceivedLength();
    sent_ = 0;
    Serial.print("Camera: camera buffer holds ");
    Serial.print(size_);
    Serial.println(" bytes");
    return size_;
  }

  // The camera can only be read front to back, so a retried upload (offset 0
  // again) takes a new picture. If its size differs from what was announced, the
  // upload fails instead of sending a corrupt file.
  static size_t read(uint32_t offset, uint8_t* buffer, size_t length, void* context) {
    CameraMethod* self = static_cast<CameraMethod*>(context);
    if (offset == 0) Serial.println("Camera: upload started");
    if (offset == 0 && self->sent_ > 0) {
      Serial.println("Camera: upload is being retried, taking a new picture");
      uint32_t announced = self->size_;
      uint32_t now = self->capture();
      if (now != announced) {
        Serial.print("Camera: new picture is ");
        Serial.print(now);
        Serial.print(" bytes but ");
        Serial.print(announced);
        Serial.println(" were announced, giving up");
        return 0;
      }
    }
    if (offset != self->sent_) {
      Serial.print("Camera: asked for offset ");
      Serial.print(offset);
      Serial.print(" but the camera is at ");
      Serial.println(self->sent_);
      return 0;
    }

    size_t done = 0;
    while (done < length) {
      // readBuff takes at most 255 bytes at a time
      uint8_t step = static_cast<uint8_t>(min(length - done, static_cast<size_t>(255)));
      uint8_t n = self->camera_.readBuff(buffer + done, step);
      if (n == 0) {
        Serial.print("Camera: readBuff returned 0 at byte ");
        Serial.println(offset + done);
        break;
      }
      done += n;
    }
    self->sent_ += done;

    // one line per ~10 KB, plus the last chunk
    if (done > 0 && (self->sent_ / 10240 != offset / 10240 || self->sent_ == self->size_)) {
      Serial.print("Camera: sent ");
      Serial.print(self->sent_);
      Serial.print(" / ");
      Serial.print(self->size_);
      Serial.println(" bytes");
    }
    return done;
  }

  Arducam_Mega camera_;
  int csPin_;
  bool ready_ = false;
  CAM_IMAGE_MODE mode_ = CAM_IMAGE_MODE_VGA;
  uint32_t size_ = 0;
  uint32_t sent_ = 0;
};
