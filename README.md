# esp32-pocket-dmx

<p align="center"><img src="docs/images/screenshot-en.png" alt="Web page on a phone: spot editor with colour sequence, and scenes" width="640"></p>

ESP32-S3 firmware for a WiFi DMX512 node: control a 4-spot RGBW LED bar from your
smartphone browser. Built with ESP-IDF.

[Deutsche Version](README.de.md)

> **Status: in use, still in development.**

## Features

- Web page for smartphones, served by the node itself – no app needed; in German or English
  (follows the browser, can be changed in the settings)
- Each of the 4 spots adjustable in red, green, blue and white with its own brightness, or all spots the same
- Colour sequences per spot: several colours with their own time per colour and fade
- Master dimmer, strobe and blackout
- Save, recall, rename and reorder scenes (drag the tiles); undo for 15 seconds
- White balance per spot: red, green and blue are tuned to the tint of the spot's white LEDs (white and pale colours; pure colours stay)
- Restores the last state after power-up
- Joins your home WiFi; opens its own WiFi "Pocket-DMX" when there is none (also for use away from home)
- Continuous, standard-compliant DMX512 output (ANSI E1.11)
- Firmware update over WiFi from the page, with automatic fallback to the previous firmware

## Hardware

### DMX node

[ESP32 WLAN DMX Node by Ulrich Radig](https://www.ulrichradig.de/home/index.php/esp32/esp32-wlan-dmx-node):
a Seeed XIAO ESP32S3 on a carrier board with an RS485 transceiver and a 3-pin female
XLR socket. This project replaces the original firmware; the hardware stays unchanged.

| Signal                 | GPIO | XIAO pin |
|------------------------|------|----------|
| DMX TX                 | 4    | D3       |
| DMX RX (unused)        | 5    | D4       |
| RS485 direction (DE/RE)| 6    | D5       |
| Status LED (XIAO, active low) | 21 | –   |

XLR: pin 1 = GND, pin 2 = DMX−, pin 3 = DMX+.

### Fixture

Fun Generation LED Pot System Bar RGBW (4 spots, 48 × 1 W RGBW LEDs).
The bar has no 16-channel mode. This project uses the **18-channel mode**, the only
one with individual control of all four spots:

| Channel | Function                    |
|---------|-----------------------------|
| 1       | Master dimmer               |
| 2–5     | Spot 1: red, green, blue, white |
| 6–9     | Spot 2: red, green, blue, white |
| 10–13   | Spot 3: red, green, blue, white |
| 14–17   | Spot 4: red, green, blue, white |
| 18      | Strobe (0 = off)            |

**Fixture setup:** press *Mode* until the display shows `d.001` (DMX address 1), then
press *Setup* and choose `18ch` with *Up*/*Down*. Connect the node to the bar's *DMX In* with a standard
3-pin DMX cable. If the dot in the bar's display stops blinking, a valid DMX signal is
arriving.

## Building and flashing

Requires [ESP-IDF](https://docs.espressif.com/projects/esp-idf/en/v6.1.1/esp32s3/get-started/index.html) v6.1.1.

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyACM0 flash
```

If flashing fails, hold the BOOT button on the XIAO while plugging in the USB cable.
The first flash must be done over USB with `idf.py flash` (it also writes the bootloader).

## Update over WiFi

Settings (gear) → "Firmware update": choose `build/esp32-pocket-dmx.bin` and tap "Upload". The node
checks the file, writes it next to the running firmware and restarts. Scenes and settings stay.
If the new firmware does not start properly, the node goes back to the previous one by itself.
There is no update password: anyone who can open the page can update.

## First start

1. Connect your phone to the WiFi `Pocket-DMX`, password `12345678`.
2. On the page that opens, enter the name and password of your home WiFi.
3. Bring the phone back into your home WiFi and open `http://pocket-dmx.local`.

## Without a home network (on the road)

If the node does not find its home network at power-up, it opens its own WiFi
`Pocket-DMX` (password `12345678`) after about 15 seconds. Connect to it and
open `http://pocket-dmx.local` or `http://192.168.4.1`. On an iPhone a login
window appears: choose "Use without Internet". When the home network shows up
again, the node moves back to it by itself.

## Restoring the original firmware

Ulrich Radig's firmware can be reinstalled at any time with his
[browser-based flasher](https://www.ulrichradig.de/home/uploads/File/WLAN_ART_NET/ESP_WEB_PROG/index.html)
(Chrome or Edge).

## References

- [DMX node manual (German, PDF)](https://www.ulrichradig.de/home/uploads/File/WLAN_ART_NET/ESP_WEB_PROG/Radig_DMX_Node_2.21_Anleitung.pdf)
- [Fixture manual (English, PDF)](https://images.static-thomann.de/pics/atg/atgdata/document/manual/381853_c_381853_v3_en_online.pdf)
- [Fixture manual (German, PDF)](https://images5.static-thomann.de/pics/atg/atgdata/document/manual/381853_c_381853_r1_de_online.pdf)

## Disclaimer

This is an independent hobby project. It is not affiliated with or endorsed by
Ulrich Radig, Thomann or Fun Generation. Product names belong to their respective owners.

## License

MIT, see [LICENSE](LICENSE).
