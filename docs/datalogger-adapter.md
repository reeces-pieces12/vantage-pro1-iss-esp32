# Serial data logger to PC

The serial Davis data logger ends in an RJ11 plug. To connect it to a PC you need an RJ11
jack wired to a **female** DB9 connector. This wiring comes from
[this WXforum thread](https://www.wxforum.net/index.php?topic=25351.0), where another
member confirmed it on an original Vantage Pro. Use the diagram in **reply #4**. The one
in the first post is wrong.

It has not been tested in this project yet.

## Wiring

Look into the front of the RJ11 jack with the clip notch at the bottom. Count the four
contacts from left to right.

| RJ11 contact | DB9 pin | Purpose |
|---|---|---|
| 1 (left) | 3 | PC to logger |
| 2 | 2 | Logger to PC |
| 3 | 5 | Ground |
| 4 (right) | 6 | Handshake line |

Also join DB9 pins 1, 4 and 6 together, and pins 7 and 8 together. Pin 9 is not used.

- Go by contact position, not wire color.
- Use the numbers molded into the DB9. The solder side is a mirror image of the front.
- Plug the logger straight into the jack. Many phone cords reverse the wires.
- The logger uses RS-232 levels. Use a true USB-to-RS232 adapter, not a 3.3 V or 5 V TTL
  board, and never connect the logger directly to an ESP32.

## Test

Use a terminal program at 19200 baud, 8N1, no flow control, DTR on. Press Enter to wake
the console, then type `TEST`. The console answers `TEST`.

## Useful commands

| Command | Purpose |
|---|---|
| `STRMON` | Show the raw packets the console receives |
| `STRMOFF` | Stop showing them |
| `LOOP 1` | Send the current readings once, in binary |
| `RXCHECK` | Reception counts, including CRC errors |
| `VER` | Firmware date |

These are described in the Davis *Serial Communication Reference Manual*.
