# HomeBot client for Arduino Uno R4 WiFi

Header-only. Needs the **ArduinoJson** library (version 7); WiFi comes with the
board package.

## Install

Copy this folder into your sketchbook's `libraries` folder as `HomeBot`, and
install ArduinoJson from the Library Manager.

## Example

Open **File > Examples > HomeBot > ExampleClient**, fill in the WiFi details and
server address at the top of the sketch, then upload.

## Use

```cpp
#include <HomeBot.h>

class PrintMessage : public MethodTrigger {
 public:
  const char* key() const override { return "print_message"; }

  Result methodCall(JsonVariantConst params) override {
    Serial.println(params["message"] | "");
    return Result::ok();
  }
};

PrintMessage printMessage;
HomeBotClient bot("192.168.1.10", 8000);  // your server's LAN address

void setup() {
  Serial.begin(115200);
  while (WiFi.begin("ssid", "password") != WL_CONNECTED) delay(1000);
  bot.setLog(Serial);
  bot.add(printMessage);
}

void loop() { bot.loop(); }
```

Use the server machine's LAN address, not `127.0.0.1`, and let port 8000 through
its firewall.

## Triggers

`methodCall` runs inside `bot.loop()`, so it must return quickly. Return one of:

| Return | Meaning |
| --- | --- |
| `Result::ok()` | Done. Put JSON into `.data` to send values back |
| `Result::fail("reason")` | Failed |
| `Result::pending()` | Still working: `poll()` is called on every loop until it returns something else |
| `Result::file(size, type, reader, context)` | Done, with a file |

`reader(offset, buffer, length, context)` fills `buffer` with the bytes starting
at `offset` and returns how many it wrote. The size must be exact, and a retried
upload reads from offset 0 again.

## Limits

- One call at a time. Others are rejected with `busy` until the result is sent.
- Incoming messages over 1024 bytes are skipped.
- Result `data` must keep the whole result header under 768 bytes.
- Up to 8 triggers.
- A pending result is lost if the board resets.
- Plain `ws://` only.

The description passed to `HomeBotClient` should stay under about 550 characters,
so the registration fits in the 768-byte send buffer.

To change the message, send-buffer or trigger limit, define `HOMEBOT_MAX_MESSAGE`,
`HOMEBOT_MAX_SEND` or `HOMEBOT_MAX_TRIGGERS` before `#include <HomeBot.h>`.
