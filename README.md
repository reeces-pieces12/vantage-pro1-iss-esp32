# Vantage Pro 1 ISS replacement (ESP32 + CC1101)

Keep an original **Davis Vantage Pro** console working after its outdoor unit (the
Integrated Sensor Suite, or ISS) has died. An ESP32 and a CC1101 radio module send
packets in the format the console expects.

This is for the **original Vantage Pro** (about 1999-2004, 916.5 MHz). The Vantage
Pro2 and Vantage Vue use a different radio protocol and will not work with this code.

> **Status: work in progress.** The packet format is decoded, but parts of it have not
> been checked against a real console yet. See [Status](#status).

## What is here

| Path | Contents |
|---|---|
| [`docs/protocol.md`](docs/protocol.md) | The radio protocol: signal, packet format, CRC, message types |
| [`docs/test-results.md`](docs/test-results.md) | Console tests, done and still to do |
| [`docs/datalogger-adapter.md`](docs/datalogger-adapter.md) | Wiring the serial data logger to a PC |
| [`firmware/emulator`](firmware/emulator) | **Made-up data.** Type values in the serial monitor to test a console |
| [`firmware/real-sensors`](firmware/real-sensors) | **Real data.** Sends readings from actual sensors |
| [`captures`](captures) | Where to find recordings of a real ISS |

Each firmware version has its own folder. Use the highest number. Older versions are kept
for reference.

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
| 12-bit CRC | Matches all 168 different recorded packets available. Console test pending |
| Emulator v3 | Compiles, passes simulated tests, rebuilds all 168 recorded packets exactly. Console test pending |
| Wind gust | Emulator v3 sends the highest speed since its last gust packet. A real ISS is reported to use 10 minutes |
| Real sensor sketch v1 | Compiles, passes simulated tests. Hardware test pending |
| Temperature, humidity, solar and UV conversions | Estimates. Console test pending |
| Real wind, rain, solar and UV sensors | Not started |
| Leaf, soil and extra temperature/humidity stations | Not started, format unknown |

## Radio rules

You are responsible for following the radio rules where you live. The original ISS used
less than 1 mW. Keep the power low, and do not use a transmitter ID that a neighbor's
station is using.

## Credits

- **Nawor3565** recorded a working ISS, identified the message types, and worked out the
  temperature, humidity and rain rate formulas used here.
- **ProfBoc75** found the framing and bit timing.

Their work is in [rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744).

- [weewx-rtldavis](https://github.com/lheijst/weewx-rtldavis) and the
  [DavisRFM69 wiki](https://github.com/dekay/DavisRFM69/wiki/Message-Protocol) document
  the Vantage Pro2, which uses the same message type numbers.

## License

MIT, see [LICENSE](LICENSE).

This project is not affiliated with or endorsed by Davis Instruments. Vantage Pro,
Vantage Pro2 and Vantage Vue are trademarks of Davis Instruments Corp.
