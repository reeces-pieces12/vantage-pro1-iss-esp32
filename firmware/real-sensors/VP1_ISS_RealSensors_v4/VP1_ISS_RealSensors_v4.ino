// VP1_ISS_RealSensors_v4.ino
//
// *** REAL SENSOR DATA. This is not the emulator. ***
// Reads a DHT21 (AM2301) or DHT22 (AM2302) and sends its temperature and humidity
// to an original Davis Vantage Pro console, as the outdoor unit (ISS) would.
//
//   Real, from the sensor : temperature, humidity
//   Not fitted yet        : wind (sent as 0 mph, direction 253 of 255, as a
//                           real ISS did with no anemometer), rain (no new tips),
//                           solar and UV (sent as "no sensor")
//
// If the sensor stops answering, no temperature or humidity packet is sent at all.
// An old or made-up reading is never transmitted.
//
// Wiring, CC1101 (3.3 V only), same as the emulator:
//   VCC -> 3V3, GND -> GND, SCK -> 18, MISO -> 19, MOSI -> 23, CSN -> 5, GDO0 -> 2
// Wiring, DHT sensors. Power them from 3V3 so the data line stays at 3.3 V:
//   sensor A data -> GPIO 4
//   sensor B data -> GPIO 27   (optional, for comparing two sensors)
//   A bare sensor needs a 10k resistor from data to 3V3. Most small boards have one.
//
// Changes from v3: the wind direction byte is 253 instead of 0. In v3 both wind bytes were
// zero, which keeps the carrier on for 18 of 20 bits. No recorded real packet does that,
// except the gust message, and it may upset the console's receiver. New "dir" command to
// test this.
// Changes from v2: slightly better humidity curve below 26 %. Nothing else is different.
// Changes from v1: temperature and humidity curves measured on a real console.
//
// No extra library needed. Board: "ESP32 Dev Module".
// Serial monitor: 115200 baud, line ending "Newline". Type "help".
//
// The packet format is described at the top of VP1_ISS_Emulator_v5.ino.

#include <SPI.h>
#include <Preferences.h>

// ---------- pins ----------
const int PIN_SCK = 18, PIN_MISO = 19, PIN_MOSI = 23, PIN_CSN = 5;
const int PIN_GDO0 = 2;
const int PIN_DHT[2] = {4, 27};          // sensor A, sensor B

// ---------- settings ----------
float    freqMHz   = 916.45;
uint16_t bitUs     = 208;                // 4800 baud = 208.33 us
uint8_t  txId      = 1;                  // 1..8
uint8_t  paOn      = 0x8E;               // ~0 dBm
bool     txOn      = true;
bool     verbose   = true;
uint8_t  noVaneDir = 253;                // direction byte while there is no wind vane
int      useSensor = 0;                  // which sensor is transmitted: 0 = A, 1 = B
const uint32_t STALE_MS = 60000UL;       // older readings are not transmitted

// ---------- DHT21 / DHT22 ----------
struct Reading { bool ever; uint32_t atMs; float tempC; float hum; uint32_t good, bad; };
Reading dht[2];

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
  if (dhtReadRaw(PIN_DHT[s], d) && dhtDecode(d, t, h)) {
    dht[s].ever = true; dht[s].atMs = millis(); dht[s].tempC = t; dht[s].hum = h; dht[s].good++;
  } else dht[s].bad++;
}

bool fresh(int s) { return dht[s].ever && millis() - dht[s].atMs < STALE_MS; }
float toF(float c) { return c * 9.0 / 5.0 + 32.0; }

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

// ---------- packets ----------
Preferences prefs;
uint8_t tipCount = 6;       // last value the emulator sent, so the console sees no new rain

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

// hiFirst: byte 3 holds the upper 8 bits (temp, solar, UV). Otherwise the lower 8 bits.
// top: bits 7..6 of byte 4. On a real ISS bit 6 changes, possibly with the anemometer's
// reed switch. There is no anemometer yet, so the values recorded without one are sent.
void setBody(uint8_t p[6], uint8_t type, uint8_t top, int v, bool hiFirst) {
  p[0] = (uint8_t)(type | ((txId - 1) & 0x07));
  p[1] = 0;                                      // wind speed: no sensor yet
  p[2] = type == 0xC8 ? 0 : noVaneDir;           // wind direction: no sensor yet. 0 in gust packets
  p[3] = (uint8_t)(hiFirst ? v >> 2 : v & 0xFF);
  p[4] = (uint8_t)((top << 6) | ((hiFirst ? v & 3 : v >> 8) << 4));
  sealPacket(p);
}

const char* buildPacket(uint8_t t, uint8_t p[6]) {
  // No good reading: send the fixed E0 packet instead, which keeps the console in sync.
  if ((t == 0xC0 || t == 0xD0) && !fresh(useSensor)) t = 0xE0;
  const Reading& r = dht[useSensor];
  switch (t) {
    case 0xC0: setBody(p, t, 0, rawFromTempF(toF(r.tempC)), true);  return "temp   REAL";
    case 0xD0: setBody(p, t, 1, rawFromHum(r.hum), false);          return "hum    REAL";
    case 0xF0: setBody(p, t, 1, 0x80 | tipCount, false);            return "rain   not fitted";
    case 0xA8: setBody(p, t, 1, 1023, false);                       return "rate   not fitted";
    case 0xB0: setBody(p, t, 0, 1023, true);                        return "solar  not fitted";
    case 0xA0: setBody(p, t, 1, 1023, true);                        return "uv     not fitted";
    case 0xC8: setBody(p, t, 0, 0, false);                          return "gust   not fitted";
    default:   setBody(p, 0xE0, 1, 0x108, false);                   return "e0     fixed";
  }
}

// ---------- scheduler ----------
// One rotating packet, then temp, rain, rain rate. 20 packets make a full cycle.
const uint8_t rotList[5] = {0xD0, 0xB0, 0xA0, 0xC8, 0xE0};
const uint8_t fixedSlots[3] = {0xC0, 0xF0, 0xA8};
uint32_t nextTxUs = 0, slot = 0, rotIdx = 0;

uint32_t intervalUs() { return 2500000UL + (uint32_t)(txId - 1) * 62500UL; }

uint8_t nextType() {
  int s = slot % 4;
  if (s == 0) return rotList[rotIdx++ % 5];
  return fixedSlots[s - 1];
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

// ---------- serial commands ----------
void printSensors() {
  for (int s = 0; s < 2; s++) {
    if (!dht[s].ever) { Serial.printf("  sensor %c: no reading%s\n", 'A' + s, s == useSensor ? "  <- selected, NOT being sent" : ""); continue; }
    Serial.printf("  sensor %c: %.1f F (%.1f C)  %.1f %%  %lu s ago  good %lu bad %lu%s\n", 'A' + s,
                  toF(dht[s].tempC), dht[s].tempC, dht[s].hum, (unsigned long)((millis() - dht[s].atMs) / 1000),
                  (unsigned long)dht[s].good, (unsigned long)dht[s].bad,
                  s != useSensor ? "" : fresh(s) ? "  <- being sent" : "  <- selected, too old, NOT being sent");
  }
}

void printStatus() {
  Serial.printf("REAL SENSORS  freq %.3f MHz  id %u  power 0x%02X  tx %s\n", freqMHz, txId, paOn, txOn ? "ON" : "OFF");
  printSensors();
  if (fresh(useSensor))
    Serial.printf("  raw values sent: temp %d  hum %d\n", rawFromTempF(toF(dht[useSensor].tempC)), rawFromHum(dht[useSensor].hum));
  Serial.println("  wind, rain, solar, UV: not fitted");
}

void help() {
  Serial.println(F(
    "Commands:\n"
    "  status            readings and settings\n"
    "  use a | use b     choose which sensor is transmitted\n"
    "  on | off          start/stop transmitting\n"
    "  freq <MHz>        frequency (default 916.45)\n"
    "  id <1-8>          transmitter ID\n"
    "  pwr <level>       TX power: 10, 5, 0, -6, -10, -15, -20, -30 dBm\n"
    "  dir <0-255>       test: direction byte to send while there is no wind vane (default 253)\n"
    "  quiet | verbose   packet printing off/on"));
}

void handleCommand(String line) {
  line.trim(); line.toLowerCase();
  if (!line.length()) return;
  int sp = line.indexOf(' ');
  String c = sp < 0 ? line : line.substring(0, sp);
  String a = sp < 0 ? String("") : line.substring(sp + 1, line.length());
  a.trim();
  if (c == "help") help();
  else if (c == "status") printStatus();
  else if (c == "on")  { txOn = true;  Serial.println("TX on"); }
  else if (c == "off") { txOn = false; Serial.println("TX off"); }
  else if (c == "quiet") verbose = false;
  else if (c == "verbose") verbose = true;
  else if (c == "dir" && a.length()) { noVaneDir = constrain(a.toInt(), 0, 255); Serial.printf("direction byte %u\n", noVaneDir); }
  else if (c == "use" && (a == "a" || a == "b")) { useSensor = a == "b" ? 1 : 0; printSensors(); }
  else if (c == "freq" && a.length()) { freqMHz = a.toFloat(); ccSetFreq(freqMHz); Serial.printf("freq %.3f MHz\n", freqMHz); }
  else if (c == "id" && a.length()) { txId = constrain(a.toInt(), 1, 8); Serial.printf("id %u\n", txId); }
  else if (c == "pwr" && a.length()) {
    int d = a.toInt();
    uint8_t v = d >= 10 ? 0xC0 : d >= 5 ? 0x84 : d >= 0 ? 0x8E : d >= -6 ? 0x2D :
                d >= -10 ? 0x27 : d >= -15 ? 0x1E : d >= -20 ? 0x0E : 0x03;
    ccSetPower(v);
    Serial.printf("power ~%d dBm\n", d);
  }
  else Serial.println("? type help");
}

// ---------- main ----------
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\nVP1 ISS, REAL SENSOR version 4");
  prefs.begin("vp1iss", false);
  tipCount = prefs.getUChar("tips", 6) & 0x7F;   // shared with the emulator
  for (int s = 0; s < 2; s++) {
    pinMode(PIN_DHT[s], INPUT_PULLUP | OUTPUT_OPEN_DRAIN);
    digitalWrite(PIN_DHT[s], HIGH);
  }
  radioInit();
  delay(2000);                                   // the DHT needs time after power-up
  for (int s = 0; s < 2; s++) readSensor(s);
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

  if ((int32_t)(micros() - nextTxUs) >= 0) {
    nextTxUs += intervalUs();
    uint8_t t = nextType();
    slot++;
    if (txOn) {
      uint8_t p[6];
      const char* name = buildPacket(t, p);
      sendPacket(p);
      if (verbose) {
        Serial.printf("%8lu ms  %-18s ", (unsigned long)millis(), name);
        printHex(p, 6);
        Serial.println();
      }
    }
    // Read right after the last packet of each group of four, far from the next one.
    if (slot % 4 == 0) {
      for (int s = 0; s < 2; s++) readSensor(s);
      if (!fresh(useSensor)) Serial.printf("!!! sensor %c is not answering: no temperature or humidity is being sent\n", 'A' + useSensor);
      else if (verbose) printSensors();
    }
  }
}
