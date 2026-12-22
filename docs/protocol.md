# Original Vantage Pro radio protocol

How sure each item is:

| Mark | Meaning |
|---|---|
| **Console** | Seen working on a real console |
| **Captures** | Matches every recorded packet available |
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

A CRC-8 with polynomial 0xE7 over bytes 0-4 also matches real packets, because it is a
factor of this CRC: x^12 + x^11 + x^3 + x + 1 = (x^8 + 0xE7)(x^4 + x^2 + 1). It is not
enough for sending. Of 16 possible values for the lower half of byte 4, all 16 can be
given a valid CRC-8, but only one is correct.

Certainty: **Captures**, including the example in the Davis serial manual. An emulator
that used only the CRC-8 had most packets rejected by a console once the wind values
changed, which fits. A console test of the 12-bit version is pending.

## Message types

Byte 0 is shown for transmitter ID 1. "X" is bits 5-4 of byte 4. Bits 7-6 of byte 4 have
one fixed value per type in the ID 1 recordings, and their meaning is unknown.

| Byte 0 | Type | Contents | Bits 7-6 | 10-bit reading |
|---|---|---|---|---|
| `A0` | 4 | UV index | 01 | byte 3 x 4 + X |
| `A8` | 5 | Rain rate | 01 | X x 256 + byte 3 |
| `B0` | 6 | Solar radiation | 00 | byte 3 x 4 + X |
| `C0` | 8 | Outside temperature | 00 | byte 3 x 4 + X |
| `C8` | 9 | Wind gust | 00 | byte 3 |
| `D0` | A | Outside humidity | 01 | X x 256 + byte 3 |
| `E0` | C | Unknown | 01 | always `08`, X = 1 |
| `F0` | E | Rain total | 01 | byte 3 |

The bit order for temperature and humidity is clear from the recordings. For rain rate it
is Reported. For UV and solar it is an Estimate, based on the Vantage Pro2.

### Readings

| Type | Conversion | Certainty |
|---|---|---|
| Temperature | F = 1.8 / (0.0017078622 - 0.0002509406 x ln(1/raw - 0.000981)) - 472.7 | Reported, a raw thermistor reading |
| Humidity | % = 71 - 0.23 x (raw - 600) | Reported, rough |
| Rain total | Counts tips, 0-127, then starts again. The top bit of byte 3 was set in every known sample. 0.01 in per tip | Reported, Davis for the tip size |
| Rain rate | Time between tips. Below 512: raw / 8 seconds. From 512: (raw - 512) x 2 seconds. 1023: no rain. Inches per hour = 36 / seconds | Reported |
| Solar | W/m2 = raw x 1.758. 1023: no sensor | Estimate, from the Vantage Pro2 |
| UV index | raw / 50. 1023: no sensor | Estimate, from the Vantage Pro2 |
| Wind gust | mph. Bytes 1 and 2 are zero in this packet instead of the current wind | Reported, Captures for the zeros |

rtl_433 issue #3744 reports solar as plain W/m2. That would stop at 1023, but Davis lists
a range up to 1800 W/m2, and 1023 x 1.758 = 1798.

## Order of packets

Four packets repeat: one from a rotating list, then temperature, rain total, rain rate.
The rotating list is gust, `E0`, humidity, solar, UV. The whole pattern is 20 packets, or
50 seconds for ID 1. (**Captures**)

## Test packets

All of these have a valid CRC. The last one is the example in the Davis serial manual, and
the others come from the recordings in rtl_433 issue #3744.

```
a0 00 fd ff 70 1e
a8 00 fd ff 7a f7
a8 00 fd fe 72 2e
a8 02 b6 ff 71 f3
b0 00 fd 00 1f 3a
c0 00 fd 62 1b 8c
c0 00 fd 5f 30 c3
c8 00 00 00 03 7f
d0 00 fd af 6b 11
d0 00 fd b0 6a 08
d0 00 fd 8c 61 83
e0 00 fd 08 53 59
f0 00 fc 86 42 cd
f0 00 fb 88 48 bf
f7 07 e0 82 08 c4
```

## Still unknown

- Which bit reports a low transmitter battery
- What bits 7-6 of byte 4 and the `E0` packet mean
- The exact conversions the console uses
- The format of the leaf, soil and extra temperature/humidity stations

## References

- [rtl_433 issue #3744](https://github.com/merbanan/rtl_433/issues/3744): recordings and the first decoding
- Davis, *Vantage Pro and Vantage Pro2 Serial Communication Reference Manual* v2.30: packet example, interval, `STRMON`
- Davis, *Vantage Pro Technical Reference* (2001): how rain rate is worked out
