// VP1_ISS_SensorTest_v1.ino
//
// *** DIAGNOSTIC SKETCH. Sends MADE-UP temperature and humidity in tests 1 to 3. ***
//
// Emulator v5 worked on a real console, while the real sensor sketch v4 lost most packets.
// This is emulator v5 with the DHT sensor code added in steps. Type "test 1" to "test 5" to
// switch steps while it runs. Nothing restarts, so the console stays locked on.
//   test 1  exactly emulator v5. The sensor pin is not touched (default)
//   test 2  test 1 + the sensor pin is set up
//   test 3  test 2 + the sensor is read every 10 s, but the reading is not sent
//   test 4  test 3 + the REAL temperature and humidity are sent, solar as "no sensor"
//   test 5  test 4, but as if the sensor had failed: E0 packets replace temp and humidity
//
// Sensor: DHT22 (AM2302) or DHT21, data -> GPIO 4 (D4), power -> 3V3, ground -> GND.
// All the emulator commands below still work.
//
// ESP32 + CC1101 transmitter that imitates an original Davis Vantage Pro (VP1)
// outdoor unit (ISS), for testing the console.
//
// Protocol. The signal, framing, timing, 12-bit CRC, wind, temperature, humidity,
// solar, UV and rain have all worked on a real VP1 console (with v3 and v4).
//   - OOK at ~916.45 MHz, one packet every 2.5 s (ID 1)
//   - 6 bytes, each sent as UART 8N1 (start bit, 8 data bits LSB first, stop bit)
//   - line inverted on air: carrier ON = logical 0
//   - 4800 baud, 208.33 us per bit
//   - 36 data bits followed by a 12-bit CRC (poly 0x80B, init 0):
//       bytes 0..3 and the UPPER half of byte 4 are data,
//       the LOWER half of byte 4 is CRC bits 11..8, byte 5 is CRC bits 7..0.
//     (The often quoted CRC-8 0xE7 is only a factor of this CRC. A packet that
//     only satisfies the CRC-8 is rejected 15 times out of 16.)
//   - byte 0 = 1 tttt iii : message type, transmitter ID-1
//   - byte 1 = wind speed (mph), byte 2 = wind direction (degrees = value x 360 / 255)
//   - byte 3 + byte 4 bits 5..4 = 10-bit reading. The bit order depends on type:
//       temp, solar, uv : byte 3 = upper 8 bits, bits 5..4 = lower 2 bits
//       all others      : byte 3 = lower 8 bits, bits 5..4 = upper 2 bits
//   - byte 4 bit 7 : 0 in every capture
//   - byte 4 bit 6 : changes in rain rate and humidity packets, more often in wind.
//     Possibly the state of the anemometer's reed switch. See the "reed" command.
//
// Changes from v4: slightly better wind (65 to 80 mph) and humidity (below 26 %) curves.
// Nothing else is different.
// Changes from v3, all from console measurements: "wind", "temp", "hum", "solar" and
// "uv" now make the console show the value you type (new "windfix" command to turn the
// wind part off); direction scale is 255 instead of 256; automatic gust covers the last
// 10 minutes instead of the last 50 seconds.
// Changes from v2: the rain rate timer runs for about 17 minutes, as on a real ISS,
// instead of 15; new "reed" command to test byte 4 bit 6.
// Changes from v1: 12-bit CRC; 10-bit values in the right bits; live wind in the
// rain tips packet; commands in real units; rain counter survives a reboot.
//
// No extra library needed: the CC1101 is configured directly over SPI.
// Board: any ESP32 ("ESP32 Dev Module" in the Arduino IDE).
//
// Wiring (CC1101 -> ESP32). CC1101 is 3.3 V only!
//   VCC -> 3V3, GND -> GND, SCK -> 18, MISO -> 19, MOSI -> 23, CSN -> 5,
//   GDO0 -> 2   (GDO2 not needed)
//
// Serial monitor: 115200 baud, line ending "Newline". Type "help".

#include <SPI.h>
#include <Preferences.h>

// ---------- pins ----------
const int PIN_SCK = 18, PIN_MISO = 19, PIN_MOSI = 23, PIN_CSN = 5;
const int PIN_GDO0 = 2;
const int PIN_DHT = 4;

// ---------- settings ----------
float    freqMHz   = 916.45;
uint16_t bitUs     = 208;     // 4800 baud = 208.33 us
uint8_t  txId      = 1;       // 1..8
uint8_t  paOn      = 0x8E;    // PATABLE 'on' value: 0x8E ~ 0 dBm (0xC0 ~ +10 dBm overloads the console up close)
uint32_t intervalOverrideUs = 0;   // 0 = use ID formula
bool     txOn      = true;
bool     verbose   = true;

int testStep = 1;                    // see the top of this file
const uint32_t STALE_MS = 60000UL;   // older sensor readings are not transmitted

// Packet bodies (bytes 1..4) per type, from the real 60-second recording.
// Bytes 1-2 are overwritten with the live wind when sent, except for gust (0xC8),
// which carries zeros there. The lower half of byte 4 is overwritten by the CRC.
struct TypeData { uint8_t type; uint8_t b[4]; const char* name; };
TypeData types[] = {
  {0xA0, {0x00, 0xFD, 0xFF, 0x70}, "uv"},
  {0xA8, {0x00, 0xFD, 0xFE, 0x72}, "raintimer"},
  {0xB0, {0x00, 0xFD, 0x00, 0x1F}, "solar"},
  {0xC0, {0x00, 0xFD, 0x62, 0x1B}, "temp"},
  {0xC8, {0x00, 0x00, 0x00, 0x03}, "gust"},
  {0xD0, {0x00, 0xFD, 0xAF, 0x6B}, "hum"},
  {0xE0, {0x00, 0xFD, 0x08, 0x53}, "e0"},
  {0xF0, {0x00, 0xFC, 0x86, 0x42}, "raintips"},
};
const int NTYPES = sizeof(types) / sizeof(types[0]);

uint8_t windMph = 0;
uint8_t windDirByte = 0xFD;   // ~356 deg

// Ramp: move wind speed/direction bytes gradually, one step per packet
bool  rampOn = false;
float rampSpd, rampDir, rampDSpd, rampDDir;
int   rampLeft = 0;
uint8_t rampTgtSpd, rampTgtDir;

// Rotating slot (slot 1 of the 4-slot cycle). Real order: hum, solar, uv, gust, e0.
uint8_t rotList[8] = {0xD0, 0xB0, 0xA0, 0xC8, 0xE0};
int rotLen = 5;
// Fixed slots 2..4 of the cycle
const uint8_t fixedSlots[3] = {0xC0, 0xF0, 0xA8};

// Sweep state
bool     sweepOn = false;
int      sweepByte = 0;        // 0 = 10-bit value, 3 or 4 = raw byte 3 / byte 4
int      sweepType = -1;
int      sweepVal, sweepEnd, sweepStep;
uint32_t sweepPeriodMs, sweepLastMs;

// Scheduler
uint32_t nextTxUs = 0;
uint32_t slot = 0;          // counts packets
uint32_t rotIdx = 0;

// ---------- helpers ----------
// Fill in the 12-bit CRC. Bytes 0..3 and the upper half of byte 4 must be set.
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

int findType(uint8_t t) {
  for (int i = 0; i < NTYPES; i++) if (types[i].type == t) return i;
  return -1;
}

int findTypeByName(const String& s) {
  for (int i = 0; i < NTYPES; i++) if (s.equalsIgnoreCase(types[i].name)) return i;
  long v = strtol(s.c_str(), nullptr, 16);           // also accept hex like d0
  return findType((uint8_t)v);
}

uint32_t intervalUs() {             // 2.5 + (ID-1)/16 s unless overridden
  if (intervalOverrideUs) return intervalOverrideUs;
  return 2500000UL + (uint32_t)(txId - 1) * 62500UL;
}

// ---------- wind gust ----------
// Highest wind speed sent in about the last 10 minutes, unless set by hand. A real ISS is
// reported to work this way. Kept as ten one-minute boxes. A real console did not use this
// packet for its daily high wind speed. It took that from the live wind instead.
bool     gustAuto = true;
uint8_t  gustBox[10];
uint32_t gustMinute = 0;

void gustTick() {                 // empty the boxes that are older than 10 minutes
  uint32_t now = millis() / 60000UL;
  if (now - gustMinute > 10) gustMinute = now - 10;
  while (gustMinute != now) { gustMinute++; gustBox[gustMinute % 10] = 0; }
}
void gustNote(uint8_t mph) {
  gustTick();
  if (mph > gustBox[gustMinute % 10]) gustBox[gustMinute % 10] = mph;
}
uint8_t gustNow() {
  gustTick();
  uint8_t m = 0;
  for (int i = 0; i < 10; i++) if (gustBox[i] > m) m = gustBox[i];
  return m;
}

// ---------- rain ----------
Preferences prefs;
uint8_t  tipCount = 6;            // 0..127. Saved in flash: if it restarted after a
                                  // reboot the console could log rain that never fell.
bool     haveTip = false;
uint32_t lastTipMs = 0;
uint32_t tipGapMs = 0;            // time between the last two tips, 0 = unknown
uint32_t minGapMs = 0;            // shortest gap since the last rain rate packet

// A real ISS counts up to 1022 (17 min) and then sends 1023, "no rain".
const uint32_t RAIN_IDLE_MS = 1022000UL;

void rainTip() {
  uint32_t now = millis();
  tipGapMs = haveTip ? now - lastTipMs : 0;
  if (tipGapMs >= RAIN_IDLE_MS) tipGapMs = 0;
  if (tipGapMs && (!minGapMs || tipGapMs < minGapMs)) minGapMs = tipGapMs;
  haveTip = true; lastTipMs = now;
  tipCount = (tipCount + 1) & 0x7F;
  prefs.putUChar("tips", tipCount);
}

// Time between tips -> 10-bit code. 0..511 = 1/8 s steps, 512..1022 = 2 s steps.
int rainCode(uint32_t ms) {
  if (ms >= RAIN_IDLE_MS) return 1023;                    // no rain
  if (ms < 64000UL) return constrain((int)(ms / 125), 0, 511);
  return constrain((int)(512 + ms / 2000), 512, 1022);
}

// The first tip after a dry spell gives no rate, because the gap is unknown.
int currentRainCode() {
  if (!haveTip) return 1023;
  uint32_t since = millis() - lastTipMs;
  if (since >= RAIN_IDLE_MS) { haveTip = false; tipGapMs = 0; minGapMs = 0; return 1023; }
  if (!tipGapMs) return 1023;
  uint32_t gap = minGapMs ? minGapMs : max(tipGapMs, since);
  minGapMs = 0;
  return rainCode(gap);
}
bool rainTimerAuto = true;        // false after the rain timer is set by hand

// ---------- 10-bit values ----------
bool highByteFirst(uint8_t t) { return t == 0xC0 || t == 0xB0 || t == 0xA0; }   // temp, solar, uv

void setValue10(int ti, int v) {
  v = constrain(v, 0, 1023);
  uint8_t* b = types[ti].b;
  if (highByteFirst(types[ti].type)) {
    b[2] = (uint8_t)(v >> 2);
    b[3] = (uint8_t)((b[3] & 0xCF) | ((v & 3) << 4));
  } else {
    b[2] = (uint8_t)(v & 0xFF);
    b[3] = (uint8_t)((b[3] & 0xCF) | ((v >> 8) << 4));
  }
}

int getValue10(int ti) {
  const uint8_t* b = types[ti].b;
  int x = (b[3] >> 4) & 3;
  return highByteFirst(types[ti].type) ? (b[2] << 2) | x : (x << 8) | b[2];
}

// ---------- real units -> raw values ----------
// Checked on a real console, December 2026. See docs/protocol.md in the repo.
int rawFromTempF(float f) {       // same curve as the Vantage Pro2
  double r = exp((1.0 / ((f - 32.0) / 1.8 + 273.0) - 0.002783573) / 0.0002509406);
  return constrain((int)(1.0 / (0.01881099 / r + 0.0009988027) + 0.5), 1, 1000);
}
float tempFFromRaw(int v) {
  double r = 0.01881099 / (1.0 / constrain(v, 1, 1000) - 0.0009988027);
  return (1.0 / (0.002783573 + 0.0002509406 * log(r)) - 273.0) * 1.8 + 32.0;
}
int rawFromHum(float rh) {        // two straight lines that meet near 26 %
  float v = rh >= 26.5 ? (250.3 - rh) / 0.304 : (164.9 - rh) / 0.188;
  return constrain((int)(v + 0.5), 0, 1023);
}
int rawFromSolar(float w)  { return constrain((int)(w / 1.7595 + 0.5), 0, 1021); }
int rawFromUv(float index) { return constrain((int)(index * 51.0 + 0.5), 0, 1021); }

// ---------- DHT21 / DHT22 ----------
struct Reading { bool ever; uint32_t atMs; float tempC; float hum; uint32_t good, bad; };
Reading dht[1];

// Wait while the pin stays at 'level'. Returns the time in us, or -1 if it takes too long.
int waitWhile(int pin, int level, uint32_t limitUs) {
  uint32_t t0 = micros();
  while (digitalRead(pin) == level) if (micros() - t0 > limitUs) return -1;
  return (int)(micros() - t0);
}

// Both sensor types use the same signal and the same data format.
bool dhtReadRaw(int pin, uint8_t d[5]) {
  for (int i = 0; i < 5; i++) d[i] = 0;
  digitalWrite(pin, LOW);                        // open drain: LOW pulls down, HIGH lets go
  delayMicroseconds(1200);                       // start request
  bool ok = true;
  noInterrupts();                                // about 5 ms
  digitalWrite(pin, HIGH);
  if (waitWhile(pin, HIGH, 200) < 0) ok = false;               // sensor answers by pulling low
  if (ok && waitWhile(pin, LOW, 150) < 0) ok = false;          // ~80 us low
  if (ok && waitWhile(pin, HIGH, 150) < 0) ok = false;         // ~80 us high
  for (int i = 0; ok && i < 40; i++) {
    if (waitWhile(pin, LOW, 120) < 0) { ok = false; break; }   // ~50 us low
    int h = waitWhile(pin, HIGH, 120);                         // ~27 us = 0, ~70 us = 1
    if (h < 0) { ok = false; break; }
    d[i / 8] = (uint8_t)((d[i / 8] << 1) | (h > 48 ? 1 : 0));
  }
  interrupts();
  return ok && (uint8_t)(d[0] + d[1] + d[2] + d[3]) == d[4];
}

bool dhtDecode(const uint8_t d[5], float& tempC, float& hum) {
  hum = ((d[0] << 8) | d[1]) / 10.0;
  int raw = (d[2] << 8) | d[3];
  tempC = (raw & 0x7FFF) / 10.0;
  if (raw & 0x8000) tempC = -tempC;
  if (tempC < -100) tempC = (raw - 65536) / 10.0;   // some clones use two's complement
  return hum >= 0 && hum <= 100 && tempC >= -40 && tempC <= 80 && !(hum == 0 && raw == 0);
}

void readSensor(int s) {
  uint8_t d[5]; float t, h;
  if (dhtReadRaw(PIN_DHT, d) && dhtDecode(d, t, h)) {
    dht[s].ever = true; dht[s].atMs = millis(); dht[s].tempC = t; dht[s].hum = h; dht[s].good++;
  } else dht[s].bad++;
}

bool fresh(int s) { return dht[s].ever && millis() - dht[s].atMs < STALE_MS; }
float toF(float c) { return c * 9.0 / 5.0 + 32.0; }

// ---------- wind ----------
// The console corrects the speed it receives, probably to suit the Davis anemometer.
// Measured on a real console with the wind cup size set to LARGE: sent -> shown.
const int NWIND = 14;
const float windSent[NWIND]  = {0, 5, 10, 15, 20, 25, 35, 50, 65, 74, 80, 100, 150, 255};
const float windShown[NWIND] = {0, 6, 12, 18, 24, 29, 39, 53, 67, 76, 80,  97, 132, 205.5};
// The last point is a guess: a straight line on from the 100 and 150 mph results.

// true:  "wind 50 90" makes the console SHOW about 50 mph.
// false: "wind 50 90" SENDS 50, as an original Davis anemometer would.
bool windFix = true;

float windInterp(float x, const float* from, const float* to) {
  if (x <= 0) return 0;
  for (int i = 1; i < NWIND; i++)
    if (x <= from[i]) return to[i - 1] + (x - from[i - 1]) * (to[i] - to[i - 1]) / (from[i] - from[i - 1]);
  return to[NWIND - 1];
}
uint8_t windByteFor(float mph) {
  return (uint8_t)constrain((int)((windFix ? windInterp(mph, windShown, windSent) : mph) + 0.5), 0, 255);
}
int windShownFor(uint8_t sent) { return (int)(windInterp(sent, windSent, windShown) + 0.5); }

// The console uses degrees = value x 360 / 255. North is sent as 255 (360 degrees).
uint8_t dirByteFor(float deg) {
  while (deg < 0) deg += 360;
  while (deg > 360) deg -= 360;
  int v = (int)(deg * 255.0 / 360.0 + 0.5);
  return (uint8_t)(v == 0 ? 255 : v);
}

// ---------- byte 4 bit 6 ----------
// -1 = as recorded, 0 = always 0, 1 = always 1. Only for types where the bit has been
// seen set. If it is the reed switch, 1 is probably "open": it was 1 in these types
// when the ISS was recorded with no anemometer plugged in.
int reedBit = -1;
bool hasReedBit(uint8_t t) { return t == 0xA0 || t == 0xA8 || t == 0xD0 || t == 0xE0 || t == 0xF0; }

void buildPacket(uint8_t t, uint8_t out[6]) {
  if (testStep >= 4 && (t == 0xC0 || t == 0xD0)) {
    if (testStep == 5 || !fresh(0)) t = 0xE0;
    else if (t == 0xC0) setValue10(findType(t), rawFromTempF(toF(dht[0].tempC)));
    else setValue10(findType(t), rawFromHum(dht[0].hum));
  }
  int i = findType(t);
  if (t == 0xF0) types[i].b[2] = (uint8_t)(0x80 | tipCount);   // top bit is set in all known samples
  if (t == 0xA8 && rainTimerAuto) setValue10(i, currentRainCode());
  if (t == 0xC8 && gustAuto) setValue10(i, max(gustNow(), windMph));
  out[0] = (uint8_t)((t & 0xF8) | ((txId - 1) & 0x07));
  for (int k = 0; k < 4; k++) out[k + 1] = types[i].b[k];
  if (t != 0xC8) {
    out[1] = windMph; out[2] = windDirByte;
    gustNote(windMph);
  }
  if (reedBit >= 0 && hasReedBit(t)) out[4] = (uint8_t)((out[4] & 0xBF) | (reedBit << 6));
  sealPacket(out);
}

void applySweep() {
  if (sweepByte == 0) setValue10(sweepType, sweepVal);
  else types[sweepType].b[sweepByte - 1] = (uint8_t)sweepVal;
  Serial.printf(">>> SWEEP %s %s = %d (0x%02X)   b3=%02X b4=%02X\n", types[sweepType].name,
                sweepByte == 0 ? "value10" : (sweepByte == 3 ? "byte3" : "byte4"),
                sweepVal, sweepVal & 0xFF, types[sweepType].b[2], types[sweepType].b[3]);
}

// Send one packet: UART 8N1 per byte, inverted (carrier ON = 0)
void sendPacket(const uint8_t p[6]) {
  noInterrupts();
  for (int i = 0; i < 6; i++) {
    uint16_t frame = (uint16_t)(p[i] << 1) | (1u << 9);   // start=0, data LSB first, stop=1
    for (int b = 0; b < 10; b++) {
      bool bit = (frame >> b) & 1;
      digitalWrite(PIN_GDO0, bit ? LOW : HIGH);          // inverted: 0 => carrier on
      delayMicroseconds(bitUs);
    }
  }
  digitalWrite(PIN_GDO0, LOW);
  interrupts();
}

uint8_t nextType() {
  int s = slot % 4;
  if (s == 0) { uint8_t t = rotList[rotIdx % rotLen]; rotIdx++; return t; }
  return fixedSlots[s - 1];
}

void printHex(const uint8_t* p, int n) {
  for (int i = 0; i < n; i++) { if (p[i] < 16) Serial.print('0'); Serial.print(p[i], HEX); Serial.print(' '); }
}

// ---------- CC1101 low-level ----------
SPISettings ccSpi(4000000, MSBFIRST, SPI_MODE0);

void ccSelect() {
  digitalWrite(PIN_CSN, LOW);
  uint32_t t0 = millis();
  while (digitalRead(PIN_MISO) && millis() - t0 < 50) {}   // wait for chip ready
}
void ccDeselect() { digitalWrite(PIN_CSN, HIGH); }

void ccStrobe(uint8_t s) {
  SPI.beginTransaction(ccSpi); ccSelect();
  SPI.transfer(s);
  ccDeselect(); SPI.endTransaction();
}
void ccWrite(uint8_t addr, uint8_t val) {
  SPI.beginTransaction(ccSpi); ccSelect();
  SPI.transfer(addr); SPI.transfer(val);
  ccDeselect(); SPI.endTransaction();
}
uint8_t ccReadStatus(uint8_t addr) {           // status registers need the burst bit
  SPI.beginTransaction(ccSpi); ccSelect();
  SPI.transfer(addr | 0xC0); uint8_t v = SPI.transfer(0);
  ccDeselect(); SPI.endTransaction();
  return v;
}

void ccSetFreq(float mhz) {
  uint32_t f = (uint32_t)(mhz * 1e6 * 65536.0 / 26e6 + 0.5);   // 26 MHz crystal
  ccStrobe(0x36);                               // SIDLE
  ccWrite(0x0D, (f >> 16) & 0xFF);              // FREQ2
  ccWrite(0x0E, (f >> 8) & 0xFF);               // FREQ1
  ccWrite(0x0F, f & 0xFF);                      // FREQ0
  ccStrobe(0x33);                               // SCAL
  delay(2);
  ccStrobe(0x35);                               // STX
}

bool radioOk = false;

void radioInit() {
  pinMode(PIN_CSN, OUTPUT); digitalWrite(PIN_CSN, HIGH);
  pinMode(PIN_GDO0, OUTPUT); digitalWrite(PIN_GDO0, LOW);
  SPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CSN);

  // reset
  digitalWrite(PIN_CSN, LOW); delayMicroseconds(10);
  digitalWrite(PIN_CSN, HIGH); delayMicroseconds(40);
  ccStrobe(0x30);                               // SRES
  delay(5);

  uint8_t part = ccReadStatus(0x30), ver = ccReadStatus(0x31);
  radioOk = (ver == 0x14 || ver == 0x04 || ver == 0x17);
  Serial.printf("CC1101 PARTNUM=0x%02X VERSION=0x%02X -> %s\n", part, ver,
                radioOk ? "found" : "NOT found (check wiring and 3.3 V)");

  ccWrite(0x00, 0x2E);   // IOCFG2: high impedance (unused)
  ccWrite(0x02, 0x2E);   // IOCFG0: high impedance; GDO0 is the TX data input in async mode
  ccWrite(0x08, 0x32);   // PKTCTRL0: asynchronous serial mode, infinite length, no CRC
  ccWrite(0x0B, 0x06);   // FSCTRL1
  // Data rate ~115 kbps. In async mode the modulator samples GDO0 at 8x this
  // rate, so edges are placed within ~1 us (a low rate here adds edge jitter).
  ccWrite(0x10, 0x8C);   // MDMCFG4: DRATE_E = 12
  ccWrite(0x11, 0x22);   // MDMCFG3: DRATE_M = 34  -> (256+34)*2^12/2^28*26 MHz = 115 kbps
  ccWrite(0x12, 0x30);   // MDMCFG2: ASK/OOK, no sync word
  ccWrite(0x13, 0x00);   // MDMCFG1
  ccWrite(0x14, 0xF8);   // MDMCFG0
  ccWrite(0x18, 0x18);   // MCSM0: calibrate when going from IDLE to TX
  ccWrite(0x22, 0x11);   // FREND0: OOK uses PATABLE[0] for "off", PATABLE[1] for "on"
  ccWrite(0x23, 0xE9);   // FSCAL3
  ccWrite(0x24, 0x2A);   // FSCAL2
  ccWrite(0x25, 0x00);   // FSCAL1
  ccWrite(0x26, 0x1F);   // FSCAL0
  ccWrite(0x2C, 0x81);   // TEST2
  ccWrite(0x2D, 0x35);   // TEST1
  ccWrite(0x2E, 0x09);   // TEST0

  // PATABLE: off = 0x00, on = paOn
  SPI.beginTransaction(ccSpi); ccSelect();
  SPI.transfer(0x7E); SPI.transfer(0x00); SPI.transfer(paOn);
  ccDeselect(); SPI.endTransaction();

  ccSetFreq(freqMHz);    // also calibrates and enters TX
}

void ccSetPower(uint8_t v) {
  paOn = v;
  ccStrobe(0x36);                               // SIDLE
  SPI.beginTransaction(ccSpi); ccSelect();
  SPI.transfer(0x7E); SPI.transfer(0x00); SPI.transfer(paOn);
  ccDeselect(); SPI.endTransaction();
  ccStrobe(0x35);                               // STX
}

void printStatus() {
  Serial.printf("freq %.3f MHz  bit %u us  id %u  interval %lu us  power 0x%02X  tx %s\n",
                freqMHz, bitUs, txId, (unsigned long)intervalUs(), paOn, txOn ? "ON" : "OFF");
  Serial.printf("wind: sending %u, console should show %d mph from %.0f deg  (windfix %s)\n", windMph,
                windShownFor(windMph), windDirByte * 360.0 / 255, windFix ? "on" : "off");
  Serial.printf("temp %.1f F (raw %d)  rain counter %u  gust %s  rain rate %s\n",
                tempFFromRaw(max(getValue10(findType(0xC0)), 1)), getValue10(findType(0xC0)),
                tipCount, gustAuto ? "auto" : "manual", rainTimerAuto ? "auto" : "manual");
  Serial.printf("byte 4 bit 6: %s\n", reedBit < 0 ? "as recorded" : reedBit ? "1" : "0");
  Serial.print("rotation: ");
  for (int i = 0; i < rotLen; i++) { Serial.print(types[findType(rotList[i])].name); Serial.print(' '); }
  Serial.println();
  for (int i = 0; i < NTYPES; i++) {
    Serial.printf("  %-9s %02X  b3 b4: ", types[i].name, types[i].type);
    printHex(types[i].b + 2, 2);
    Serial.printf(" value10=%d\n", getValue10(i));
  }
  if (sweepOn) Serial.printf("sweep %s at %d (to %d step %d every %lu s)\n",
                             types[sweepType].name, sweepVal, sweepEnd, sweepStep,
                             (unsigned long)(sweepPeriodMs / 1000));
}

void help() {
  Serial.println(F(
    "Commands:\n"
    "  test <1-5>                  1 = same as the emulator, 2 = sensor pin on, 3 = read sensor,\n"
    "                              4 = send REAL temp and humidity, 5 = act as if the sensor failed\n"
    "  status                      show settings\n"
    "  on | off                    start/stop transmitting\n"
    "  wind <mph> <deg>            set the wind the console should show\n"
    "  windfix on | off            on (default): allow for the console's speed correction\n"
    "                              off: send the speed exactly as typed\n"
    "  gust <mph> | gust auto      set gust (sent exactly as typed), or send the highest\n"
    "                              wind of the last 10 minutes (default)\n"
    "  temp <F>  hum <%>  solar <W/m2>  uv <index>     set readings in real units\n"
    "  uv none | solar none        report the sensor as not installed\n"
    "  tip [n]                     tip the rain bucket n times (default 1)\n"
    "  tipcount <0-127>            set the rain counter without tipping\n"
    "  rain auto                   rain rate follows the tips again (after v/raw/sweep)\n"
    "  reed 0 | 1 | rec            force byte 4 bit 6, or send it as recorded (default).\n"
    "                              Watch the reed switch counts on the diagnostic screen\n"
    "  v <type> <0-1023>           set raw 10-bit reading (e.g. v hum 687, v temp 393)\n"
    "  raw <type> <b3> <b4>        set bytes 3,4 in hex (low half of b4 is replaced by the CRC)\n"
    "  ramp <mph> <deg> <seconds>  move wind gradually (direction byte moves linearly, no wrap)\n"
    "  send <b0> <b1> <b2> <b3> <b4>  send this packet next, in hex, exactly as given\n"
    "                              except the CRC, which is added\n"
    "  rot <t1,t2,...>             rotating slot list (e.g. rot hum  or  rot hum,solar,uv,gust,e0)\n"
    "  sweep <type> <start> <end> <step> <seconds>   step a value automatically\n"
    "  sweepraw <type> <3|4> <start> <end> <step> <seconds>  step a raw byte (hex or dec)\n"
    "  sweep off                   stop sweep\n"
    "  bw <us>                     bit width (default 208)\n"
    "  freq <MHz>                  frequency (default 916.45)\n"
    "  id <1-8>                    transmitter ID (sets interval and byte0 low bits)\n"
    "  int <ms>                    packet interval in ms, e.g. int 2562.5 (int 0 = from ID)\n"
    "  pwr <level>                 TX power: 10, 5, 0, -6, -10, -15, -20, -30 dBm\n"
    "  quiet | verbose             packet printing off/on\n"
    "Types: uv raintimer solar temp gust hum e0 raintips (or hex a0..f0)"));
}

uint8_t onePacket[6];             // set by the "send" command
bool    onePending = false;

void setTipCount(long v) {
  tipCount = (uint8_t)(v & 0x7F); prefs.putUChar("tips", tipCount);
  Serial.printf("rain counter %u\n", tipCount);
}

void manualFor(int ti) {          // a value was set by hand: stop updating it automatically
  if (types[ti].type == 0xA8) rainTimerAuto = false;
  if (types[ti].type == 0xC8) gustAuto = false;
}

void setTest(int k) {
  testStep = k;
  if (k >= 2) { pinMode(PIN_DHT, INPUT_PULLUP | OUTPUT_OPEN_DRAIN); digitalWrite(PIN_DHT, HIGH); }
  else pinMode(PIN_DHT, INPUT);
  setValue10(findType(0xB0), k >= 4 ? 1023 : 1);       // solar: none, or as in the emulator
  if (k < 4) { setValue10(findType(0xC0), 393); setValue10(findType(0xD0), 687); }
  Serial.printf(">>> TEST %d: %s\n", k,
                k == 1 ? "same as emulator v5, sensor pin not used" :
                k == 2 ? "sensor pin set up, sensor not read" :
                k == 3 ? "sensor read every 10 s, made-up values sent" :
                k == 4 ? "REAL temperature and humidity sent" : "as if the sensor had failed");
}

void handleCommand(String line) {
  line.trim();
  if (!line.length()) return;
  String a[7]; int n = 0;
  int start = 0;
  while (n < 7 && start < (int)line.length()) {
    int sp = line.indexOf(' ', start);
    if (sp < 0) sp = line.length();
    if (sp > start) a[n++] = line.substring(start, sp);
    start = sp + 1;
  }
  String c = a[0]; c.toLowerCase();

  if (c == "test" && n >= 2 && a[1].toInt() >= 1 && a[1].toInt() <= 5) setTest(a[1].toInt());
  else if (c == "help") help();
  else if (c == "status") printStatus();
  else if (c == "on")  { txOn = true;  Serial.println("TX on"); }
  else if (c == "off") { txOn = false; Serial.println("TX off"); }
  else if (c == "quiet") verbose = false;
  else if (c == "verbose") verbose = true;
  else if (c == "v" && n >= 3) {
    int ti = findTypeByName(a[1]);
    if (ti < 0) { Serial.println("unknown type"); return; }
    manualFor(ti);
    if (types[ti].type == 0xF0) { setTipCount(a[2].toInt()); return; }
    setValue10(ti, a[2].toInt());
    Serial.printf("%s value10=%d (b3=%02X b4=%02X)\n", types[ti].name, getValue10(ti), types[ti].b[2], types[ti].b[3]);
  }
  else if (c == "raw" && n >= 4) {
    int ti = findTypeByName(a[1]);
    if (ti < 0) { Serial.println("unknown type"); return; }
    manualFor(ti);
    types[ti].b[2] = strtol(a[2].c_str(), nullptr, 16);
    types[ti].b[3] = strtol(a[3].c_str(), nullptr, 16);
    Serial.printf("%s b3=%02X b4=%02X\n", types[ti].name, types[ti].b[2], types[ti].b[3]);
  }
  else if (c == "send" && n >= 6) {
    for (int k = 0; k < 5; k++) onePacket[k] = strtol(a[1 + k].c_str(), nullptr, 16);
    sealPacket(onePacket); onePending = true;
    Serial.println("queued for the next slot");
  }
  else if (c == "gust" && n >= 2) {
    gustAuto = a[1] == "auto";
    if (!gustAuto) setValue10(findType(0xC8), constrain(a[1].toInt(), 0, 255));
    Serial.printf("gust %s\n", gustAuto ? "auto" : a[1].c_str());
  }
  else if ((c == "uv" || c == "solar") && n >= 2 && a[1] == "none") {
    setValue10(findType(c == "uv" ? 0xA0 : 0xB0), 1023);
    Serial.printf("%s: no sensor\n", c.c_str());
  }
  else if ((c == "temp" || c == "hum" || c == "solar" || c == "uv") && n >= 2) {
    float x = a[1].toFloat();
    int v = c == "temp" ? rawFromTempF(x) : c == "hum" ? rawFromHum(x) :
            c == "solar" ? rawFromSolar(x) : rawFromUv(x);
    int ti = findTypeByName(c);
    setValue10(ti, v);
    Serial.printf("%s %.1f -> raw %d (b3=%02X b4=%02X)\n", c.c_str(), x, v, types[ti].b[2], types[ti].b[3]);
  }
  else if (c == "tip") {
    int k = n >= 2 ? constrain(a[1].toInt(), 1, 100) : 1;
    for (int q = 0; q < k; q++) rainTip();
    Serial.printf("rain counter %u\n", tipCount);
  }
  else if (c == "tipcount" && n >= 2) setTipCount(a[1].toInt());
  else if (c == "reed" && n >= 2 && (a[1] == "0" || a[1] == "1" || a[1] == "rec")) {
    reedBit = a[1] == "rec" ? -1 : (int)a[1].toInt();
    Serial.printf("byte 4 bit 6: %s\n", reedBit < 0 ? "as recorded" : reedBit ? "1" : "0");
  }
  else if (c == "rain" && n >= 2 && a[1] == "auto") { rainTimerAuto = true; Serial.println("rain rate auto"); }
  else if (c == "ramp" && n >= 4) {
    rampTgtSpd = windByteFor(a[1].toFloat());
    rampTgtDir = dirByteFor(a[2].toFloat());
    rampLeft = (int)(a[3].toFloat() * 1e6 / intervalUs());
    if (rampLeft < 1) rampLeft = 1;
    rampSpd = windMph; rampDir = windDirByte;
    rampDSpd = ((float)rampTgtSpd - rampSpd) / rampLeft;
    rampDDir = ((float)rampTgtDir - rampDir) / rampLeft;
    rampOn = true;
    Serial.printf("ramp to speed byte %u, dir byte %u over %d packets\n", rampTgtSpd, rampTgtDir, rampLeft);
  }
  else if (c == "wind" && n >= 3) {
    rampOn = false;
    windMph = windByteFor(a[1].toFloat());
    windDirByte = dirByteFor(a[2].toFloat());
    Serial.printf("sending speed %u, dir byte %u. Console should show %d mph from %.0f deg\n",
                  windMph, windDirByte, windShownFor(windMph), windDirByte * 360.0 / 255);
  }
  else if (c == "windfix" && n >= 2 && (a[1] == "on" || a[1] == "off")) {
    windFix = a[1] == "on";
    Serial.printf("windfix %s. Applies from the next \"wind\" command\n", windFix ? "on" : "off");
  }
  else if (c == "rot" && n >= 2) {
    String list = a[1]; int cnt = 0; int s = 0;
    while (s <= (int)list.length() && cnt < 8) {
      int cm = list.indexOf(',', s); if (cm < 0) cm = list.length();
      int ti = findTypeByName(list.substring(s, cm));
      if (ti >= 0) rotList[cnt++] = types[ti].type;
      s = cm + 1;
    }
    if (cnt) { rotLen = cnt; rotIdx = 0; }
    printStatus();
  }
  else if (c == "sweep" && n >= 2 && a[1] == "off") { sweepOn = false; Serial.println("sweep off"); }
  else if (c == "sweep" && n >= 6) {
    sweepType = findTypeByName(a[1]);
    if (sweepType < 0) { Serial.println("unknown type"); return; }
    manualFor(sweepType);
    sweepByte = 0;
    sweepVal = a[2].toInt(); sweepEnd = a[3].toInt(); sweepStep = a[4].toInt();
    sweepPeriodMs = (uint32_t)a[5].toInt() * 1000UL;
    if (sweepStep == 0) sweepStep = 1;
    sweepLastMs = millis(); sweepOn = true;
    applySweep();
  }
  else if (c == "sweepraw" && n >= 7) {
    sweepType = findTypeByName(a[1]);
    if (sweepType < 0) { Serial.println("unknown type"); return; }
    manualFor(sweepType);
    sweepByte = a[2].toInt();
    if (sweepByte != 3 && sweepByte != 4) { Serial.println("byte must be 3 or 4"); return; }
    sweepVal  = (int)strtol(a[3].c_str(), nullptr, 0);
    sweepEnd  = (int)strtol(a[4].c_str(), nullptr, 0);
    sweepStep = (int)strtol(a[5].c_str(), nullptr, 0);
    sweepPeriodMs = (uint32_t)a[6].toInt() * 1000UL;
    if (sweepStep == 0) sweepStep = 1;
    sweepLastMs = millis(); sweepOn = true;
    applySweep();
  }
  else if (c == "bw" && n >= 2) { bitUs = constrain(a[1].toInt(), 50, 5000); Serial.printf("bit %u us\n", bitUs); }
  else if (c == "freq" && n >= 2) {
    freqMHz = a[1].toFloat();
    ccSetFreq(freqMHz);
    Serial.printf("freq %.3f MHz\n", freqMHz);
  }
  else if (c == "int" && n >= 2) {
    float ms = a[1].toFloat();
    intervalOverrideUs = ms <= 0 ? 0 : (uint32_t)(ms * 1000.0 + 0.5);
    Serial.printf("interval %lu us%s\n", (unsigned long)intervalUs(), intervalOverrideUs ? "" : " (from ID)");
  }
  else if (c == "pwr" && n >= 2) {
    int d = a[1].toInt();
    // CC1101 PATABLE values for ~915 MHz (TI DN013, approximate)
    uint8_t v = d >= 10 ? 0xC0 : d >= 5 ? 0x84 : d >= 0 ? 0x8E : d >= -6 ? 0x2D :
                d >= -10 ? 0x27 : d >= -15 ? 0x1E : d >= -20 ? 0x0E : 0x03;
    ccSetPower(v);
    Serial.printf("power ~%d dBm (PATABLE 0x%02X)\n", d, v);
  }
  else if (c == "id" && n >= 2) { txId = constrain(a[1].toInt(), 1, 8); Serial.printf("id %u, interval %lu us\n", txId, (unsigned long)intervalUs()); }
  else Serial.println("? type help");
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\nVP1 ISS SENSOR TEST version 1 (made-up data until test 4). Running test 1");
  prefs.begin("vp1iss", false);
  tipCount = prefs.getUChar("tips", 6) & 0x7F;
  radioInit();
  help();
  printStatus();
  nextTxUs = micros() + 500000;
}

String inLine;

void loop() {
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { if (inLine.length()) handleCommand(inLine); inLine = ""; }
    else inLine += ch;
  }

  if (sweepOn && millis() - sweepLastMs >= sweepPeriodMs) {
    sweepLastMs += sweepPeriodMs;
    sweepVal += sweepStep;
    if ((sweepStep > 0 && sweepVal > sweepEnd) || (sweepStep < 0 && sweepVal < sweepEnd)) {
      sweepOn = false; Serial.println(">>> SWEEP done");
    } else {
      applySweep();
    }
  }

  if ((int32_t)(micros() - nextTxUs) >= 0) {
    nextTxUs += intervalUs();
    uint8_t t = nextType();
    slot++;
    if (rampOn) {
      rampSpd += rampDSpd; rampDir += rampDDir;
      if (--rampLeft <= 0) { windMph = rampTgtSpd; windDirByte = rampTgtDir; rampOn = false; Serial.println("ramp done"); }
      else { windMph = (uint8_t)(rampSpd + 0.5); windDirByte = (uint8_t)(rampDir + 0.5); }
    }
    if (txOn) {
      uint8_t p[6];
      if (onePending) { memcpy(p, onePacket, 6); onePending = false; }
      else buildPacket(t, p);
      sendPacket(p);
      if (verbose) {
        Serial.printf("%8lu ms  %-9s ", (unsigned long)millis(), findType(p[0] & 0xF8) >= 0 ? types[findType(p[0] & 0xF8)].name : "?");
        printHex(p, 6);
        Serial.println();
      }
    }
    // Same moment as in the real sensor sketch: right after the last packet of each four.
    if (testStep >= 3 && slot % 4 == 0) {
      readSensor(0);
      if (dht[0].ever) Serial.printf("  test %d, sensor: %.1f F  %.1f %%  %lu s ago  good %lu bad %lu\n", testStep, toF(dht[0].tempC), dht[0].hum,
                                     (unsigned long)((millis() - dht[0].atMs) / 1000), (unsigned long)dht[0].good, (unsigned long)dht[0].bad);
      else Serial.printf("  test %d, sensor: not answering\n", testStep);
    }
  }
}
