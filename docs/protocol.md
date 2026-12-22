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
| 1 | Wind speed, mph | |
| 2 | Wind direction, 0-255 for 0-360 degrees, 0 = north, clockwise | |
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

Certainty: **Captures**. All 168 match, including the example in the Davis serial manual,
and 70 of them carry a wind speed above zero. An emulator that used only the CRC-8 had most
packets rejected by a console once the wind values changed, which fits. A console test of
the 12-bit version is pending.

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

The bit order for temperature, humidity and rain rate is clear from the recordings. For UV
and solar it is an Estimate, based on the Vantage Pro2.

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
tested. Emulator v3 has a `reed` command for testing it.

### Readings

| Type | Conversion | Certainty |
|---|---|---|
| Temperature | F = 1.8 / (0.0017078622 - 0.0002509406 x ln(1/raw - 0.000981)) - 472.7 | Reported, a raw thermistor reading |
| Humidity | % = 71 - 0.23 x (raw - 600) | Reported, rough |
| Rain total | Counts tips, 0-127, then starts again. The top bit of byte 3 was set in every known sample. 0.01 in per tip | Reported, Davis for the tip size |
| Rain rate | Time between tips. Below 512: raw / 8 seconds. From 512: (raw - 512) x 2 seconds. 1023: no rain. Inches per hour = 36 / seconds | Captures, Reported |
| Solar | W/m2 = raw - 1, within about 15%, compared with nearby stations. Raw is 1 at night | Reported, but see [Solar scale](#solar-scale) |
| UV index | raw / 50. 1023: no sensor | Estimate, from the Vantage Pro2 |
| Wind gust | mph, highest over the last 10 minutes | Reported, see [Wind gust](#wind-gust) |

After rain stops, the rain rate timer keeps counting up, by 5 every 10 seconds, until it
reaches 1022 (17 minutes). Then it goes to 1023. This can be followed in the recordings.

### Solar scale

There are two candidates:

- **raw - 1**: from a month of recordings compared with nearby weather stations. This stops
  at 1022 W/m2, although Davis lists a range up to 1800 W/m2.
- **raw x 1.758**: the Vantage Pro2 scale (**Estimate**). 1023 x 1.758 = 1798, which matches
  the range Davis lists.

The comparison with real stations is the stronger evidence. A console test should settle it.
The emulator uses the second one up to and including v3.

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

What the console does with the gust value is not known. The Davis manuals for the original
Vantage Pro do not mention gusts, only high wind speed.

## Order of packets

Four packets repeat: one from a rotating list, then temperature, rain total, rain rate.
The rotating list is gust, `E0`, humidity, solar, UV. The whole pattern is 20 packets, or
50 seconds for ID 1. (**Captures**)

## Test packets

All of these have a valid CRC. The last one is the example in the Davis serial manual, and
the others come from the recordings in rtl_433 issue #3744. The "bitbench" links there hold
many more.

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
- What the console does with the gust packet
- What a real ISS sends for rain rate after the first tip of a new shower
- The exact conversions the console uses
- The format of the leaf, soil and extra temperature/humidity stations

## References

- [rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744): recordings and the first decoding
- [rtl_433 pull request #3857](https://github.com/merbanan/rtl_433/pull/3857): Nawor3565's decoder, with notes on gust and solar
- [DavisRFM69 wiki, Message Protocol](https://github.com/dekay/DavisRFM69/wiki/Message-Protocol): the Vantage Pro2 gust message
- Davis, *Vantage Pro and Vantage Pro2 Serial Communication Reference Manual* v2.30: packet example, interval, `STRMON`
- Davis, *Vantage Pro Console Manual*: diagnostic screen and reed switch counts
- Davis, *Vantage Pro Technical Reference* (2001): how rain rate is worked out
