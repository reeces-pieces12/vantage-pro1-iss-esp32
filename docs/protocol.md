# Original Vantage Pro radio protocol

How sure each item is:

| Mark | Meaning |
|---|---|
| **Console** | Seen working on a real console |
| **Captures** | Matches the recorded packets available: 168 different ones, all sent on ID 1 except the Davis example |
| **Davis** | Stated in a Davis document |
| **Reported** | Measured by someone else, not repeated here |
| **Estimate** | Inferred, may be wrong |

## Signal

| Property | Value | Certainty |
|---|---|---|
| Frequency | 916.5 MHz nominal, one channel, no hopping | Davis |
| Measured frequency | About 916.61 MHz in the recordings (receiver not calibrated). 916.45 MHz is also received | Captures, Console |
| Modulation | On/off keying (OOK) | Console |
| Bit rate | 4800 baud, 208.33 us per bit | Captures |
| Framing | 6 bytes, each 8N1, least significant bit first, no gaps | Console |
| Polarity | Inverted: carrier on = 0 (start bit), carrier off = 1 (stop bit, idle) | Console |
| Preamble or sync word | None | Captures |
| Interval | 2.5 s + (ID - 1) / 16 s | Davis, Console for ID 1 |

Davis also sold an 868.35 MHz version overseas. It has not been looked at here.

## Packet

48 bits: 36 data bits followed by a 12-bit CRC.

| Byte | Bits 7-4 | Bits 3-0 |
|---|---|---|
| 0 | `1 t t t` | `t i i i` : message type `tttt`, transmitter ID - 1 `iii` |
| 1 | Wind speed, mph, before the console's correction. See [Wind](#wind) | |
| 2 | Wind direction, clockwise from north. Degrees = value x 360 / 255. See [Wind](#wind) | |
| 3 | Reading | |
| 4 | Reading | CRC bits 11-8 |
| 5 | CRC bits 7-4 | CRC bits 3-0 |

Bit 7 of byte 0 is 1 in every known packet. Its meaning is unknown.

### CRC

Polynomial 0x80B (x^12 + x^11 + x^3 + x + 1), start value 0, most significant bit first,
no final XOR. It covers bytes 0-3 and the upper half of byte 4.

```c
// Fill bytes 0-3 and the upper half of byte 4 first.
void sealPacket(uint8_t p[6]) {
  uint16_t crc = 0;
  for (int i = 0; i < 36; i++) {
    int bit = (p[i >> 3] >> (7 - (i & 7))) & 1;
    int fb  = ((crc >> 11) & 1) ^ bit;
    crc = (crc << 1) & 0xFFF;
    if (fb) crc ^= 0x80B;
  }
  p[4] = (uint8_t)((p[4] & 0xF0) | (crc >> 8));
  p[5] = (uint8_t)(crc & 0xFF);
}
```

To check a received packet with an ordinary byte-wise CRC-16 function, use polynomial 0x80B0
and start value 0 over all 6 bytes. The result is 0 for a valid packet.

A CRC-8 with polynomial 0xE7 over bytes 0-4 also matches real packets, because it is a
factor of this CRC: x^12 + x^11 + x^3 + x + 1 = (x^8 + 0xE7)(x^4 + x^2 + 1). It is not
enough for sending. Of 16 possible values for the lower half of byte 4, all 16 can be
given a valid CRC-8, but only one is correct.

Certainty: **Console** and **Captures**. All 168 match, including the example in the Davis serial manual,
and 70 of them carry a wind speed above zero. An emulator that used only the CRC-8 had most
packets rejected by a console once the wind values changed. With the 12-bit CRC, all nineteen
new wind settings tried were accepted.

## Message types

Byte 0 is shown for transmitter ID 1. "X" is bits 5-4 of byte 4. Bit 7 of byte 4 is 0 in
every packet examined here, but see [Wind gust](#wind-gust). For bit 6, see
[below](#byte-4-bit-6).

| Byte 0 | Type | Contents | Bit 6 seen as | 10-bit reading |
|---|---|---|---|---|
| `A0` | 4 | UV index | 1 | byte 3 x 4 + X |
| `A8` | 5 | Rain rate | 0 and 1 | X x 256 + byte 3 |
| `B0` | 6 | Solar radiation | 0 | byte 3 x 4 + X |
| `C0` | 8 | Outside temperature | 0 | byte 3 x 4 + X |
| `C8` | 9 | Wind gust | 0 | byte 3 |
| `D0` | A | Outside humidity | 0 and 1 | X x 256 + byte 3 |
| `E0` | C | Unknown | 1 | always `08`, X = 1 |
| `F0` | E | Rain total | 1, but 0 in the Davis example | byte 3 |

The bit order for temperature, humidity and rain rate is clear from the recordings, and for
all five readings it gave the right values on a console (**Console**).

Only rain rate and humidity have been recorded many times with live wind. The other types
come from a handful of packets, so "seen as" may be incomplete for them.

### Byte 4, bit 6

This bit changes in rain rate and humidity packets. Between one packet and the next
one posted of the same type, it changed in 3 of 65 cases with no wind and a steady vane, and in 25 of 103
cases otherwise.

One possible explanation (**Estimate**) is that it shows whether the anemometer's reed
switch was open or closed. The console's diagnostic screen counts how often the switch was
"seen closed" and "seen open" when sampled. If so, 1 is probably open, because the bit was 1
in the rain rate and humidity packets when no anemometer was plugged in. This has not been
tested. The emulator (v3 and later) has a `reed` command for testing it.

### Readings

| Type | Conversion | Certainty |
|---|---|---|
| Temperature | r = 0.01881099 / (1/raw - 0.0009988027), C = 1 / (0.002783573 + 0.0002509406 x ln(r)) - 273 | Console, see [Temperature](#temperature) |
| Humidity | Up to raw 736: % = 250.3 - 0.304 x raw. Above: % = 164.9 - 0.188 x raw | Console, see [Humidity](#humidity) |
| Rain total | Counts tips, 0-127, then starts again. The top bit of byte 3 was set in every known sample. 0.01 in per tip | Console for two tips (0.02 in), Reported for the rest |
| Rain rate | Time between tips. Below 512: raw / 8 seconds. From 512: (raw - 512) x 2 seconds. 1023: no rain. Inches per hour = 36 / seconds | Console, see [Rain rate](#rain-rate) |
| Solar | W/m2 = raw x 1800 / 1023. 1023: no sensor | Console, see [Solar scale](#solar-scale) |
| UV index | About raw / 51. 1023: no sensor | Console: 250 was shown as 4.9 and 765 as 15.0, so the divisor is between 50.83 and 51.17. 1023 was shown as dashes |
| Wind gust | mph, highest over the last 10 minutes | Reported, see [Wind gust](#wind-gust) |

After rain stops, the rain rate timer keeps counting up, by 5 every 10 seconds, until it
reaches 1022 (17 minutes). Then it goes to 1023. This can be followed in the recordings.

### Temperature

Five raw values were sent to a console (**Console**):

| Raw | Shown | Vantage Pro2 curve | Curve from issue #3744 |
|---|---|---|---|
| 831 | 0 F | 0.0 | -1.3 |
| 630 | 33 F | 33.4 | 32.0 |
| 393 | 68 F | 68.4 | 68.0 |
| 299 | 85 F | 85.1 | 85.4 |
| 235 | 99 F | 99.0 | 99.9 |

All five match the Vantage Pro2 curve for its analog sensor. The curve from issue #3744 was
fitted to other thermometers and is about 1 degree off at the ends.

### Humidity

Eleven raw values were sent to a console (**Console**). The two lines below reproduce all
eleven:

| Raw | Shown | Line used |
|---|---|---|
| 494 | 100 % | 250.3 - 0.304 x raw |
| 517 | 93 % | same |
| 550 | 83 % | same |
| 600 | 68 % | same |
| 626 | 60 % | same |
| 650 | 53 % | same |
| 691 | 40 % | same |
| 750 | 24 % | 164.9 - 0.188 x raw |
| 780 | 18 % | same |
| 822 | 10 % | same |
| 847 | 6 % | same |

The lines meet at raw 736, near 26 %. That point is worked out from the two lines, not
measured. Nothing below 6 % has been tested.

The two lines are only one way to describe the readings. A single cubic curve also fits all
eleven, and the console may really use a lookup table. More readings are needed to tell.

**Temperature:** raw 650 was shown as 53 % with the temperature set to 32, 68 and 100 F, so
the console does not correct humidity for temperature, at least at that humidity.

The formula from issue #3744, % = 71 - 0.23 x (raw - 600), is up to 10 % off.

### Wind

Nineteen settings were sent to a console with the wind cup size set to LARGE (**Console**):

| Speed sent | Speed shown | Direction bytes tested |
|---|---|---|
| 5 | 6 mph | 64 |
| 10 | 12 mph | 64 |
| 15 | 18 mph | 64 |
| 20 | 24 mph | 64 |
| 25 | 29 mph | 182 |
| 26 | 30 mph | 255 |
| 35 | 39 mph | 64 |
| 50 | 53 mph | 32, 64, 82, 116, 128, 192 |
| 65 | 67 mph | 64 |
| 74 | 76 mph | 142 |
| 80 | 80 mph | 64, 231 |
| 100 | 97 mph | 64 |
| 150 | 132 mph | 64 |

**Direction:** degrees = value x 360 / 255. This matches all nineteen when rounded. A
value of 255 (360 degrees) is shown as 0. Emulators v1 to v3 use 256, so they are up to about
1 degree off.

**Speed:** the console corrects the speed. It shows more than it was sent below 80 mph and
less above it. At 50 mph the direction made no difference, unlike on the Vantage Pro2, where
the correction depends on both. The effect of direction at other speeds, and of setting the
cup size to SMALL, is not known.

No polynomial up to the 5th degree fits all of these speeds, so the console may use a lookup
table (**Estimate**).

An original Davis anemometer needs no change, because the correction is probably there to
suit it (**Estimate**). For any other source of wind speed, use the table in reverse to find
the value to send.

### Solar scale

Raw 284 was shown as 500 W/m2 and raw 568 as 999 (**Console**), so the scale is between 1.7588
and 1.7597 per count. 1800 / 1023 = 1.7595 fits, and matches the range up to 1800 W/m2 that Davis
lists.

rtl_433 pull request #3857 uses raw - 1 instead, from a comparison with nearby stations. That
does not match the console.

### Rain rate

Three raw values were sent to a console (**Console**):

| Raw | Time between tips | Shown |
|---|---|---|
| 80 | 10 s | 3.60 in/hr |
| 480 | 60 s | 0.60 in/hr |
| 632 | 240 s | 0.15 in/hr |

This confirms both parts of the scale, below and above raw 512.

### Wind gust

The ISS works out the gust itself and sends it about every 50 seconds. It is reported to be
the highest speed over the last 10 minutes.

The upper half of byte 4 is reported to hold a value from 0 to 9 in this packet, so bit 7 can
be set here. The Vantage Pro2 has the same thing in its gust message, where the number tells
which of the last ten gust intervals the gust came from. This is probably the same
(**Estimate**).

Bytes 1 and 2 do not seem to carry the current wind in this packet. In the recordings they
are zero while all other packets show a direction near 355 degrees. The Davis formula for
the number of wind packets also leaves out one packet every 50 seconds.

The console did not use this packet for its daily high wind speed (**Console**). With the
live wind at 5 mph and a high of 30 mph already set by live wind, gust packets of 45 mph, and
then 55 mph with the extra value at 9, were each sent for about 2 minutes. The high stayed at
30 mph. The direction shown with the high also came from the live wind.

So a replacement ISS has to report gusts in byte 1 of its normal packets. A gust that is only
in the gust packet does not reach the daily high. Whether the console or its data logger uses
the packet for something else is not known. The Davis manuals for the original Vantage Pro do
not mention gusts, only high wind speed.

## Order of packets

Four packets repeat: one from a rotating list, then temperature, rain total, rain rate.
The rotating list is gust, `E0`, humidity, solar, UV. The whole pattern is 20 packets, or
50 seconds for ID 1. (**Captures**)

## Test packets

All of these have a valid CRC. The last one is the example in the Davis serial manual, and
the others come from the recordings in rtl_433 issue #3744. Many more are in
[`captures`](../captures).

```
a0 00 fd ff 70 1e
a8 00 fd ff 7a f7
a8 00 fd fe 72 2e
a8 02 b6 ff 71 f3
a8 07 63 0d 0d 9b
a8 05 4b b3 7d d8
a8 03 4e e7 5a db
a8 00 5e ef 35 57
b0 00 fd 00 1f 3a
c0 00 fd 62 1b 8c
c0 00 fd 5f 30 c3
c8 00 00 00 03 7f
d0 00 fd af 6b 11
d0 00 fd b0 6a 08
d0 00 fd 8c 61 83
d0 01 54 3b 74 9b
d0 00 4b 30 34 75
e0 00 fd 08 53 59
f0 00 fc 86 42 cd
f0 00 fb 88 48 bf
f7 07 e0 82 08 c4
```

## Still unknown

- Which bit reports a low transmitter battery
- What the `E0` packet means
- Whether byte 4 bit 6 is the reed switch
- What the gust packet is used for
- The wind speed correction with small wind cups
- What a real ISS sends for rain rate after the first tip of a new shower
- The format of the leaf, soil and extra temperature/humidity stations

## References

- [rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744): recordings and the first decoding
- [rtl_433 pull request #3857](https://github.com/merbanan/rtl_433/pull/3857): Nawor3565's decoder, with notes on gust and solar
- [DavisRFM69 wiki, Message Protocol](https://github.com/dekay/DavisRFM69/wiki/Message-Protocol): the Vantage Pro2 gust message
- [weewx-rtldavis](https://github.com/lheijst/weewx-rtldavis): the Vantage Pro2 temperature curve and other conversions
- Davis, *Vantage Pro and Vantage Pro2 Serial Communication Reference Manual* v2.30: packet example, interval, `STRMON`
- Davis, *Vantage Pro Console Manual*: diagnostic screen and reed switch counts
- Davis, *Vantage Pro Technical Reference* (2001): how rain rate is worked out
