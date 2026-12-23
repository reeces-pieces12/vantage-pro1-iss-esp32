# Vantage Pro 1 ISS replacement (ESP32 + CC1101)

Keep an original **Davis Vantage Pro** console working after its outdoor unit (the
Integrated Sensor Suite, or ISS) has died. An ESP32 and a CC1101 radio module send
packets in the format the console expects.

This is for the **original Vantage Pro** (about 1999-2004, 916.5 MHz). The Vantage
Pro2 and Vantage Vue use a different radio protocol and will not work with this code.

> **Status: work in progress.** Wind, temperature, humidity, solar, UV and rain all work on
> a real console with made-up values. Real temperature and humidity have been shown
> on it too, but the real sensor sketch still loses most of its packets. The other real
> sensors are next. See [Status](#status).

## What is here

| Path | Contents |
|---|---|
| [`docs/protocol.md`](docs/protocol.md) | The radio protocol: signal, packet format, CRC, message types |
| [`docs/test-results.md`](docs/test-results.md) | Console tests, done and still to do |
| [`docs/datalogger-adapter.md`](docs/datalogger-adapter.md) | Wiring the serial data logger to a PC |
| [`firmware/emulator`](firmware/emulator) | **Made-up data.** Type values in the serial monitor to test a console |
| [`firmware/real-sensors`](firmware/real-sensors) | **Real data.** Sends readings from actual sensors |
| [`captures`](captures) | Recordings of a real ISS, made by Nawor3565 |

Each firmware version has its own folder. Use the highest number. Older versions are kept
for reference. `VP1_ISS_SensorTest_v1` is a diagnostic sketch for finding out why the real
sensor sketch loses packets.

## Hardware

- ESP32 development board
- CC1101 module and antenna for **868/915 MHz**. A 433 MHz module can be enough for
  bench tests, but expect poor range.
- For the real sensor sketch: a DHT21 (AM2301) or DHT22 (AM2302)

| CC1101 | ESP32 |
|---|---|
| VCC | 3V3 (**not** 5 V) |
| GND | GND |
| SCK | GPIO 18 |
| MISO | GPIO 19 |
| MOSI | GPIO 23 |
| CSN | GPIO 5 |
| GDO0 | GPIO 2 |

| DHT sensor (real sensor sketch only) | ESP32 |
|---|---|
| Power | 3V3 |
| Ground | GND |
| Data, sensor A | GPIO 4 |
| Data, sensor B (optional) | GPIO 27 |

A bare DHT needs a 10k resistor from data to 3V3. Most small boards already have one.

## Getting started

1. Open the `.ino` file in the Arduino IDE. No extra libraries are needed.
2. Select **ESP32 Dev Module** and upload.
3. Open the serial monitor at 115200 baud with line ending **Newline**, and type `help`.
4. Set the console to receive an ISS on transmitter ID 1.

Test values end up in the console's highs, lows and rain totals. Save any data you want
to keep first.

## Status

| Item | State |
|---|---|
| Console receives packets from the ESP32 | Works on a real console, with an earlier version of the emulator |
| 12-bit CRC | Works on a real console. Also matches all 168 different recorded packets available |
| Emulator v3 | Works on a real console for wind, temperature, humidity, solar and UV |
| Emulator v4 | Works on a real console. Shows the value typed, within 1 unit, in 9 of 9 checks |
| Emulator v5 | v4 with slightly better wind and humidity curves. Compiles, passes simulated tests |
| Wind, temperature, humidity, solar, UV and rain | Measured on a real console |
| Wind gust packet | Not used by the console for its daily high wind speed. That comes from the live wind |
| Real sensor sketch v3 | Not reliable yet. The console showed the right temperature and humidity from a DHT22 (AM2302), but missed most packets. DHT21 not tested |
| Real sensor sketch v4 | Sends a wind direction like a real ISS with no anemometer. Slightly better, but still misses most packets. Cause not found yet |
| Sensor test sketch v1 | Emulator v5 with the sensor code added in steps. Not run on hardware yet |
| Real wind, rain, solar and UV sensors | Not started |
| Leaf, soil and extra temperature/humidity stations | Not started, format unknown |

## Radio rules

You are responsible for following the radio rules where you live. The original ISS used
less than 1 mW. Keep the power low, and do not use a transmitter ID that a neighbor's
station is using.

## Credits

- **Nawor3565** recorded a working ISS, identified the message types, and worked out the
  rain rate formula used here.
- **ProfBoc75** found the framing and bit timing.

Their work is in [rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744).

- [weewx-rtldavis](https://github.com/lheijst/weewx-rtldavis) and the
  [DavisRFM69 wiki](https://github.com/dekay/DavisRFM69/wiki/Message-Protocol) document
  the Vantage Pro2, which uses the same message type numbers and the same temperature curve.

## License

MIT, see [LICENSE](LICENSE). The recordings in [`captures/nawor3565`](captures/nawor3565) are
Nawor3565's, included with permission.

This project is not affiliated with or endorsed by Davis Instruments. Vantage Pro,
Vantage Pro2 and Vantage Vue are trademarks of Davis Instruments Corp.

## AI Disclosure

AI has been used in the development and testing of this repository.
