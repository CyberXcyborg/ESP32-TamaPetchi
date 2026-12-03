# ESP32 TamaPetchi

![TamaPetchi](banner.svg)

A virtual pet for the **ESP32 Cheap Yellow Display** (CYD, ESP32-2432S028R).
The pet is the Berry from [berry-bot-avatars](https://github.com/CyberXcyborg/berry-bot-avatars). It lives on the touchscreen and on a web page served by the ESP32.

- **On the CYD (vertical, 240×320):** the animated Berry with five stat bars and touch buttons for Feed, Play, Clean, Sleep and Heal.
- **In the browser:** the same pet and buttons at the ESP32's IP address.
- **Moods:** the Berry's eyes and movement follow its state (happy, sleepy, hungry, sick, dead), and Feed, Play, Clean and Heal each have their own animation.
- **Saving:** the pet is saved to flash (SPIFFS), so it survives a restart.

## Install from the browser

Plug in the CYD and open **https://cyberxcyborg.github.io/ESP32-TamaPetchi/** in Chrome or Edge. Press **Install TamaPetchi** and that's it.

## Build it yourself

### What you need

- ESP32 Cheap Yellow Display (ESP32-2432S028R)
- Arduino IDE or `arduino-cli` with the **esp32** board package (tested with 3.3.x)
- Libraries: **TFT_eSPI**, **XPT2046_Touchscreen**, **ArduinoJson**, **WiFiManager** (tzapu)

TFT_eSPI must be set up for the CYD. Use the `User_Setup.h` from
[witnessmenow/ESP32-Cheap-Yellow-Display](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/tree/main/DisplayConfig).

### Setup

1. Open `ESP32-TamaPetchi/ESP32-TamaPetchi.ino`, select the board **ESP32 Dev Module** and upload.
   If the upload fails at a high speed, set the upload speed to 115200:

```bash
arduino-cli compile --fqbn esp32:esp32:esp32:UploadSpeed=115200 -u -p <your-port> ESP32-TamaPetchi
```

2. On first start the CYD shows **WiFi setup**. On your phone, join `TamaPetchi-Setup` and pick your WiFi (or open `192.168.4.1`). It's saved for next time.
3. The CYD shows its IP address in the top bar. Open that address in a browser on the same WiFi.

### Updating the web installer firmware

The installer flashes `firmware/tamapetchi-cyd.bin`, which is the `*.merged.bin` from
`arduino-cli compile --output-dir build ...` with the trailing empty flash trimmed off.

## Files

| File | What it does |
| --- | --- |
| `ESP32-TamaPetchi.ino` | Pet logic, WiFi, web server and the web page |
| `Display.ino` | CYD screen, touch, Berry animations |
| `berry_body.h` | The Berry picture for the screen (160×160 RGB565) |

## Notes

- Touch uses its own SPI bus (HSPI). On esp32 core 3.x, TFT_eSPI uses VSPI, and sharing that bus breaks touch.
- If taps land on the wrong button, change the touch range in `displayLoop()` in `Display.ino`.

## Support

If you like TamaPetchi, you can [buy me a coffee](https://buymeacoffee.com/cyberxcyborg) ☕

## License

MIT, see [LICENSE](LICENSE).
