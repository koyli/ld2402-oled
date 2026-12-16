// XIAO ESP32S3 or Lolin C3 Mini + HLK-LD2402 + SSD1306 128x64 I2C
// BOOT button: short press = next screen, hold 2 s = calibrate (30 s to leave the room)
#include <Arduino.h>
#include <U8g2lib.h>
#include <Wire.h>
#include "ld2402.h"

#if CONFIG_IDF_TARGET_ESP32C3  // Lolin C3 Mini
const int BUTTON = 9, RADAR_RX = 20, RADAR_TX = 21, OLED_SDA = 8, OLED_SCL = 10;
#define RX_LABEL "GPIO20"
#else  // Seeed XIAO ESP32S3
const int BUTTON = 0, RADAR_RX = D7, RADAR_TX = D6, OLED_SDA = D4, OLED_SCL = D5;
#define RX_LABEL "D7"
#endif
const uint32_t HISTORY_MS = 500;  // per column: 128 columns = 64 s
const uint32_t SCREEN_OFF_MS = 30000;  // blank the OLED after this long with nobody there
const uint32_t SCREEN_INIT_MS = 10000;

U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, U8X8_PIN_NONE);
Ld2402 radar;
Tracker tracker;
uint32_t lastData = 0, lastEnergy = 0, stateSince = 0;
State shownState = NOBODY;
char firmware[20] = "?";
uint8_t history[128];  // decimetres, 0 = nobody
int screen = 0;
bool screenOn = true;
uint32_t lastActive = 0, lastInit = 0;

// The OLED forgets its settings and stays dark after a power dip or loose wire, so set it up again.
void initScreen() {
  lastInit = millis();
  Wire.end();
  Wire.begin(OLED_SDA, OLED_SCL);
  oled.initDisplay();
  oled.setPowerSave(0);
}

bool screenResponds() {
  Wire.beginTransmission(0x3C);
  return Wire.endTransmission() == 0;
}

void wakeScreen() {
  lastActive = millis();
  if (!screenOn) { screenOn = true; initScreen(); }
}

bool energyLive() { return lastEnergy && millis() - lastEnergy < 3000; }
bool dataLive() { return lastData && millis() - lastData < 3000; }
int shownCm() { int d = tracker.distance(millis()); return d < 0 ? radar.cm : d; }

Ld2402::Event pollRadar() {
  while (Serial1.available()) {
    Ld2402::Event e = radar.feed(Serial1.read());
    if (e == Ld2402::NONE) continue;
    if (e != Ld2402::REPLY) {
      uint32_t now = millis();
      lastData = now;
      if (e == Ld2402::DATA) lastEnergy = now;
      if (radar.state == NOBODY) tracker.reset();
      else tracker.add(now, radar.cm);
      // The radar's moving/still split is unreliable for someone sitting, so show presence only.
      State s = radar.state == NOBODY ? NOBODY : PRESENT;
      if (s != shownState) { shownState = s; stateSince = now; }
    }
    return e;
  }
  return Ld2402::NONE;
}

// Sends a command and waits for its reply.
bool command(uint16_t cmd, const uint8_t *data = nullptr, size_t len = 0, uint32_t timeout = 1000) {
  const uint8_t head[] = {0xFD, 0xFC, 0xFB, 0xFA, uint8_t(len + 2), 0, uint8_t(cmd), uint8_t(cmd >> 8)};
  const uint8_t tail[] = {4, 3, 2, 1};
  Serial1.write(head, sizeof head);
  if (len) Serial1.write(data, len);
  Serial1.write(tail, sizeof tail);
  uint32_t start = millis();
  while (millis() - start < timeout) {
    if (pollRadar() == Ld2402::REPLY && radar.replyCmd == (cmd | 0x0100)) return radar.replyStatus == 0;
    delay(1);
  }
  Serial.printf("radar: no reply to command 0x%04X\n", cmd);
  return false;
}

bool configOn() { return command(0x00FF) || command(0x00FF); }
void configOff() { command(0x00FE, nullptr, 0, 300); }

void startEnergyMode() {
  if (!configOn()) return;
  if (command(0x0000) && radar.replyLen > 2) {
    size_t n = min<size_t>({radar.reply[0], size_t(radar.replyLen - 2), sizeof firmware - 1});
    memcpy(firmware, radar.reply + 2, n);
    firmware[n] = 0;
  }
  const uint8_t mode[] = {0, 0, 4, 0, 0, 0};
  command(0x0012, mode, sizeof mode);
  configOff();
}

void message(const char *a, const char *b) {
  oled.clearBuffer();
  oled.setFont(u8g2_font_7x13B_tf);
  oled.drawStr(0, 12, a);
  oled.drawStr(0, 40, b);
  oled.sendBuffer();
}

void calibrate() {
  char s[24];
  while (digitalRead(BUTTON) == LOW) delay(10);
  delay(50);
  for (int i = 30; i > 0; i--) {
    snprintf(s, sizeof s, "Starts in %d s", i);
    message("LEAVE THE ROOM", s);
    for (uint32_t t = millis(); millis() - t < 1000; delay(10)) {
      pollRadar();
      if (digitalRead(BUTTON) == LOW) {
        message("CALIBRATION", "Cancelled");
        while (digitalRead(BUTTON) == LOW) delay(10);
        delay(500);
        return;
      }
    }
  }
  const uint8_t sensitivity[] = {30, 0, 30, 0, 30, 0};  // x10: trigger, hold, micromotion
  bool ok = false;
  if (configOn() && command(0x0009, sensitivity, sizeof sensitivity)) {
    for (uint32_t t = millis(); !ok && millis() - t < 120000; delay(1000)) {
      if (!command(0x000A) || radar.replyLen < 2) continue;
      int pct = radar.reply[0] | radar.reply[1] << 8;
      snprintf(s, sizeof s, "%d%%", pct);
      message("CALIBRATING", s);
      ok = pct >= 100;
    }
    if (ok) ok = command(0x00FD, nullptr, 0, 4000);  // save to radar flash
  }
  configOff();
  message("CALIBRATION", ok ? "Done and saved" : "Failed");
  delay(2500);
  startEnergyMode();
}

void drawMain() {
  char s[24];
  uint32_t secs = (millis() - stateSince) / 1000;
  oled.setFont(u8g2_font_7x13B_tf);
  oled.drawStr(0, 12, shownState == NOBODY ? "NOBODY" : "PRESENT");
  snprintf(s, sizeof s, "%lu:%02lu", (unsigned long)secs / 60, (unsigned long)secs % 60);
  oled.drawStr(128 - oled.getStrWidth(s), 12, s);
  if (shownState == NOBODY) return;
  oled.setFont(u8g2_font_logisoso24_tf);
  snprintf(s, sizeof s, "%.1f m", shownCm() / 100.0);
  oled.drawStr(0, 45, s);
  oled.setFont(u8g2_font_6x12_tf);
  if (tracker.direction < 0) {
    oled.drawTriangle(0, 54, 8, 54, 4, 62);
    oled.drawStr(14, 62, "Approaching");
  } else if (tracker.direction > 0) {
    oled.drawTriangle(0, 62, 8, 62, 4, 54);
    oled.drawStr(14, 62, "Moving away");
  }
}

void drawEnergy() {
  oled.setFont(u8g2_font_5x7_tf);
  oled.drawStr(0, 7, "Solid:move Line:micro");
  if (!energyLive()) { oled.drawStr(0, 36, "No energy data"); return; }
  for (int i = 0; i < Ld2402::ZONES; i++) {
    int a = constrain(int(radar.motionDb[i] / 2), 0, 38);  // 2 dB per pixel
    int b = constrain(int(radar.microDb[i] / 2), 0, 38);
    if (a) oled.drawBox(i * 8, 54 - a, 4, a);
    if (b) oled.drawVLine(i * 8 + 5, 54 - b, b);
  }
  oled.drawHLine(0, 54, 128);
  oled.drawStr(0, 63, "0m");
  oled.drawStr(52, 63, "~5m");
  oled.drawStr(108, 63, "~11m");
}

void drawHistory() {
  oled.setFont(u8g2_font_5x7_tf);
  oled.drawStr(0, 7, "Distance, last 64 s");
  oled.drawStr(113, 16, "10m");
  oled.drawHLine(0, 63, 128);
  for (int x = 0; x < 128; x++)
    if (history[x]) oled.drawBox(x, 62 - min<int>(history[x], 100) * 44 / 100, 1, 2);
}

void drawInfo() {
  char s[32];
  oled.setFont(u8g2_font_6x12_tf);
  snprintf(s, sizeof s, "Radar fw %s", firmware);
  oled.drawStr(0, 12, s);
  oled.drawStr(0, 28, energyLive() ? "Mode: energy" : "Mode: text");
  snprintf(s, sizeof s, "Speed: %d cm/s", (int)tracker.speed(millis()));
  oled.drawStr(0, 42, s);
  oled.drawStr(0, 60, "Hold BOOT: calibrate");
}

void handleButton() {
  static uint32_t downAt = 0;
  static bool wakeOnly = false;  // a press that wakes the screen doesn't also change it
  bool down = digitalRead(BUTTON) == LOW;
  if (down && !downAt) { downAt = millis(); wakeOnly = !screenOn; }
  if (down) wakeScreen();
  if (down && millis() - downAt > 2000) { downAt = 0; calibrate(); wakeScreen(); return; }
  if (!down && downAt) {
    if (millis() - downAt > 30 && !wakeOnly) screen = (screen + 1) % 4;
    downAt = 0;
  }
}

void setup() {
  setCpuFrequencyMhz(80);
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);  // don't stall when no monitor is attached
  pinMode(BUTTON, INPUT_PULLUP);
  Serial1.setRxBufferSize(2048);
  Serial1.begin(115200, SERIAL_8N1, RADAR_RX, RADAR_TX);
  Wire.begin(OLED_SDA, OLED_SCL);
  oled.setBusClock(400000);
  oled.begin();
  message("LD2402", "Starting...");
  delay(1500);
  startEnergyMode();
}

void loop() {
  static uint32_t lastDraw = 0, lastHistory = 0, lastLog = 0, lastTry = millis();
  static int tries = 0;
  while (pollRadar() != Ld2402::NONE) {}
  handleButton();
  uint32_t now = millis();

  if (energyLive()) tries = 0;
  else if (now - lastTry > 15000 && (tries < 3 || !dataLive())) {
    lastTry = now; tries++;
    startEnergyMode();
  }

  if (now - lastHistory >= HISTORY_MS) {
    lastHistory = now;
    memmove(history, history + 1, 127);
    history[127] = dataLive() && shownState != NOBODY ? constrain(shownCm() / 10, 1, 255) : 0;
  }
  if (now - lastLog >= 1000) {
    lastLog = now;
    Serial.printf("state=%d cm=%d shown=%d dir=%d speed=%.0f len=%u data:", radar.state, radar.cm,
                  shownCm(), tracker.direction, tracker.speed(now), radar.lastDataLen);
    for (uint8_t b : radar.head) Serial.printf(" %02X", b);
    Serial.printf(" oled=%s\n", !screenOn ? "off" : screenResponds() ? "ok" : "NO REPLY");
  }
  // Stay on if the radar goes quiet, so the fault is visible.
  if (shownState != NOBODY || !dataLive()) wakeScreen();
  else if (screenOn && millis() - lastActive > SCREEN_OFF_MS) { screenOn = false; oled.setPowerSave(1); }

  if (screenOn && millis() - lastInit >= SCREEN_INIT_MS) {
    uint32_t start = millis();
    initScreen();
    Serial.printf("oled: set up again in %lu ms\n", (unsigned long)(millis() - start));
  }

  if (screenOn && now - lastDraw >= 100) {
    lastDraw = now;
    if (!dataLive() && screen != 3) { message("No radar data", "TX -> " RX_LABEL); delay(5); return; }
    oled.clearBuffer();
    if (screen == 0) drawMain();
    else if (screen == 1) drawEnergy();
    else if (screen == 2) drawHistory();
    else drawInfo();
    oled.sendBuffer();
  }
  delay(5);  // lets the CPU idle
}
