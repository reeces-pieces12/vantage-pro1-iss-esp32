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

| Command | Accepted? | Speed shown | Direction shown |
|---|---|---|---|
| `wind 10 90` | not tested | | |
| `wind 5 180` | not tested | | |
| `wind 25 270` | not tested | | |
| `wind 40 0` | not tested | | |

## Conversions, emulator v3

| Command | Raw value sent | Console shows |
|---|---|---|
| `temp 0` | | not tested |
| `temp 32` | | not tested |
| `temp 68` | | not tested |
| `temp 100` | | not tested |
| `hum 20` | | not tested |
| `hum 50` | | not tested |
| `hum 90` | | not tested |
| `solar 500` | | not tested |
| `solar none` | | not tested |
| `uv 5` | | not tested |
| `uv none` | | not tested |

## Rain, emulator v3

| Test | Expected | Console shows |
|---|---|---|
| `tip` twice, 60 s apart | +0.02 in, about 0.6 in/hr | not tested |

## Wind gust, emulator v3

Shows whether the console takes its high wind speed from the live wind, the gust packet, or
both. If today's high is already above these speeds, use higher ones. Do the steps in order.
Go back to `gust auto` afterwards.

| Step | Commands | Today's high wind speed |
|---|---|---|
| 1. Live wind only | `gust 0`, `wind 30 90`, wait 15 s, `wind 5 90` | not tested |
| 2. Gust packet only | `gust 45`, wait 2 minutes | not tested |
| 3. Gust with the extra value at 9 | `raw gust 37 90` (55 mph), wait 2 minutes | not tested |

## Byte 4 bit 6, emulator v3

Open the console's diagnostic screen (hold TEMP, press TIME). Press WIND to switch to the
reed switch counts. Run each command for a few minutes.

| Command | Reed switch "closed" count | Reed switch "open" count |
|---|---|---|
| `reed 1` | not tested | not tested |
| `reed 0` | not tested | not tested |

## Real sensors v1

| Sensor | Serial monitor shows | Console shows |
|---|---|---|
| DHT21 | | not tested |
| DHT22 | | not tested |
