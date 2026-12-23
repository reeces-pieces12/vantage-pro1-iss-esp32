# Console test results

Fill this in as tests are done. Leave a row as "not tested" rather than guessing.

Console firmware date (hold DONE, press +):

## Done

| Test | Result |
|---|---|
| Replay of recorded packets with a Flipper Zero, 210 us per bit | Console connected |
| ESP32 + CC1101, emulator v1, recorded values | Console connected, nearly all packets good |
| Emulator v1 (CRC-8 only), changed wind values | Most packets rejected, rain tips accepted |

## Checksum and wind, emulator v3

All four settings were accepted, so the 12-bit CRC is right. Reception was 95%, with 8 missed
packets.

| Command | Accepted? | Speed shown | Direction shown |
|---|---|---|---|
| `wind 10 90` | Yes | 12 mph | 90 |
| `wind 25 256` | Yes | 29 mph | 257 |
| `wind 50 115` | Yes | 53 mph | 116 |
| `wind 80 325` | Yes | 80 mph | 326 |

## Wind speed correction, emulator v3

Wind cup size set on the console (setup screen 11): LARGE

The correction depends on speed. At 50 mph, direction made no difference.

| Command | Speed shown | Direction shown |
|---|---|---|
| `wind 50 45` | 53 mph | 45 |
| `wind 50 90` | 53 mph | 90 |
| `wind 50 163` | 53 mph | 164 |
| `wind 50 180` | 53 mph | 181 |
| `wind 50 270` | 53 mph | 271 |
| `wind 20 90` | 24 mph | 90 |
| `wind 80 90` | 80 mph | 90 |
| `wind 5 90` | 6 mph | 90 |
| `wind 15 90` | 18 mph | 90 |
| `wind 35 90` | 39 mph | 90 |
| `wind 65 90` | 67 mph | 90 |
| `wind 100 90` | 97 mph | 90 |
| `wind 150 90` | 132 mph | 90 |

## Conversions, emulator v3

| Command | Raw value sent | Console shows |
|---|---|---|
| `temp 32` | 630 | 33 F |
| `temp 68` | 393 | 68 F |
| `temp 100` | 235 | 99 F |
| `hum 20` | 822 | 10 % |
| `hum 50` | 691 | 40 % |
| `hum 90` | 517 | 93 % |
| `solar 500` | 284 | 500 W/m2 |
| `uv 5` | 250 | 4.9 |

## Humidity curve, emulator v3

Humidity is sent every 50 seconds, so wait about a minute after each command.

| Commands | Console shows |
|---|---|
| `temp 68`, `v hum 550` | 83 % |
| `v hum 600` | 68 % |
| `v hum 650` | 53 % |
| `v hum 750` | 24 % |
| `v hum 780` | 18 % |
| `temp 32`, `v hum 650` | 53 % |
| `temp 100`, `v hum 650` | 53 % |

## Check of the corrections, emulator v4

The console should now show the value typed. Humidity, solar and UV are sent every 50 seconds,
so wait about a minute.

| Command | Expected | Console shows |
|---|---|---|
| `wind 30 0` | 30 mph, north | 30 mph, 0 |
| `wind 75 200` | 75 mph, 200 | 76 mph, 200 |
| `temp 0` | 0 F | 0 F |
| `temp 85` | 85 F | 85 F |
| `hum 5` | 5 % | 6 % |
| `hum 60` | 60 % | 60 % |
| `hum 100` | 100 % | 100 % |
| `solar 1000` | 1000 W/m2 | 999 W/m2 |
| `uv 15` | 15.0 | 15.0 |
| `solar none` | dashes, or nothing | dashes |
| `uv none` | dashes, or nothing | dashes |

## Rain, emulator v4

| Test | Expected | Console shows |
|---|---|---|
| `tip` twice, roughly 72 s apart | +0.02 in, 0.50 in/hr | +0.02 in, 0.50 in/hr |
| `v raintimer 80` | 3.60 in/hr | 3.60 in/hr |
| `v raintimer 480` | 0.60 in/hr | 0.60 in/hr |
| `v raintimer 632` | 0.15 in/hr | 0.15 in/hr |

Type `rain auto` after using `v raintimer`.

## Wind gust, emulator v4

The daily high was cleared first. To see it, press WIND and then HI/LOW, and make sure the DAY
and HIGHS icons are lit.

| Step | Commands | Today's high wind speed |
|---|---|---|
| 1. Live wind only | `gust 0`, `wind 30 90`, wait 15 s, `wind 5 90` | 30 mph, East |
| 2. Gust packet only | `gust 45`, wait 2 minutes | Still 30 mph, East |
| 3. Gust with the extra value at 9 | `raw gust 37 90` (55 mph), wait 2 minutes | Still 30 mph, East |
| 4. Back to normal | `gust auto` | Still 30 mph, East |

The console takes its daily high from the live wind and not from the gust packet.

## Byte 4 bit 6, emulator v3 or later

Open the console's diagnostic screen (hold TEMP, press TIME). Press WIND to switch to the
reed switch counts. Run each command for a few minutes.

| Command | Reed switch "closed" count | Reed switch "open" count |
|---|---|---|
| `reed 1` | not tested | not tested |
| `reed 0` | not tested | not tested |

## Real sensors v3

The first real readings shown on the console, December 22, 2026. The sensor was cooling after
being handled.

| Sensor | Serial monitor shows | Console shows |
|---|---|---|
| DHT22 (AM2302), GPIO 4 | 73.6 F and falling, 53.4 % | 73 F, 53 % |

- **Problem:** the console missed most packets from this sketch, although emulator v5 worked in
  the same place. Real sensor sketch v4 was slightly better, with rarely more than 3 or 4 good
  packets in a row. The cause is not known yet.
- The sensor answered 17 times out of 17.
- All 64 packets in the log from this sketch had a valid CRC, and were sent 2.5 s apart.
- Decoding the temperature and humidity packets with the formulas in
  [protocol.md](protocol.md#readings) gives the sensor readings back within 0.15 F and 0.15 %.
