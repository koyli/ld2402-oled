// HLK-LD2402 stream parser and approach/recede tracker. No Arduino dependencies.
//
// Data frame:  F4 F3 F2 F1 | len(2) | state(1) distance_cm(2) energy(4 x 32) | F8 F7 F6 F5
// Reply frame: FD FC FB FA | len(2) | cmd|0x0100 (2) status(2) data... | 04 03 02 01
// Text mode:   "distance:123" / "OFF" lines
// The data frame layout is inferred (131 = 1 + 2 + 32*4); check it against real hardware.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum State : uint8_t { NOBODY = 0, MOVING = 1, STILL = 2, PRESENT = 3 };  // PRESENT: text mode

struct Ld2402 {
  static const int ZONES = 16;
  enum Event { NONE, DATA, TEXT, REPLY };

  State state = NOBODY;
  int cm = 0;
  float motionDb[ZONES] = {}, microDb[ZONES] = {};
  uint16_t replyCmd = 0, replyStatus = 0, replyLen = 0;
  uint8_t reply[64] = {};
  uint16_t lastDataLen = 0;
  uint8_t head[12] = {};  // start of last data payload, for debugging

  Event feed(uint8_t c) {
    if (n_ == 0) {
      if (c == 0xF4 || c == 0xFD) { buf_[n_++] = c; return NONE; }
      return feedText(c);
    }
    buf_[n_++] = c;
    if (n_ <= 4) {
      if (c != (uint8_t)(buf_[0] - (n_ - 1))) { n_ = 0; return feed(c); }
      return NONE;
    }
    if (n_ < 6) return NONE;
    size_t len = buf_[4] | buf_[5] << 8;
    if (len + 10 > sizeof buf_) { n_ = 0; return NONE; }
    if (n_ < len + 10) return NONE;
    n_ = 0;
    static const uint8_t dataEnd[] = {0xF8, 0xF7, 0xF6, 0xF5}, replyEnd[] = {4, 3, 2, 1};
    bool isData = buf_[0] == 0xF4;
    if (memcmp(buf_ + 6 + len, isData ? dataEnd : replyEnd, 4)) return NONE;
    return isData ? parseData(buf_ + 6, len) : parseReply(buf_ + 6, len);
  }

 private:
  uint8_t buf_[320];
  size_t n_ = 0;
  char line_[48];
  size_t ln_ = 0;

  Event feedText(uint8_t c) {
    if (c != '\n') {
      if (c >= 32 && c < 127 && ln_ < sizeof line_ - 1) line_[ln_++] = c;
      return NONE;
    }
    line_[ln_] = 0;
    ln_ = 0;
    if (const char *p = strstr(line_, "distance:")) {
      cm = atoi(p + 9);
      state = PRESENT;
      return TEXT;
    }
    if (!strcmp(line_, "OFF")) { state = NOBODY; return TEXT; }
    return NONE;
  }

  Event parseData(const uint8_t *p, size_t len) {
    if (len < 3) return NONE;
    lastDataLen = len;
    memset(head, 0, sizeof head);
    memcpy(head, p, len < sizeof head ? len : sizeof head);
    state = p[0] == 0 ? NOBODY : p[0] == 1 ? MOVING : p[0] == 2 ? STILL : PRESENT;
    cm = p[1] | p[2] << 8;
    for (int i = 0; i < 2 * ZONES; i++) {
      size_t o = 3 + i * 4;
      uint32_t v = 0;
      if (o + 4 <= len) v = p[o] | p[o + 1] << 8 | p[o + 2] << 16 | (uint32_t)p[o + 3] << 24;
      (i < ZONES ? motionDb[i] : microDb[i - ZONES]) = v ? 10 * log10f(v) : 0;
    }
    return DATA;
  }

  Event parseReply(const uint8_t *p, size_t len) {
    if (len < 4) return NONE;
    replyCmd = p[0] | p[1] << 8;
    replyStatus = p[2] | p[3] << 8;
    replyLen = len - 4 < sizeof reply ? len - 4 : sizeof reply;
    memcpy(reply, p + 4, replyLen);
    return REPLY;
  }
};

// Smooths distance and detects sustained approach/recede. Speeds are cm/s, negative = approaching.
struct Tracker {
  static const int N = 120;                 // at 90 ms or more apart, covers the 10 s window
  static const uint32_t FAST_MS = 2000;     // window for speed, and for distance while walking
  static const uint32_t SLOW_MS = 10000;    // window for distance otherwise
  static const uint32_t SUSTAIN_MS = 2000;  // speed must keep one direction this long to count
  static const int MIN_SPEED = 30;

  uint32_t t[N];
  int d[N], count = 0, next = 0;
  int direction = 0;  // -1 approaching, 1 moving away, 0 neither

  void reset() { count = next = direction = trend_ = 0; }

  void add(uint32_t ms, int cm) {
    if (count && ms - t[at(count - 1)] < 90) return;
    t[next] = ms; d[next] = cm;
    next = (next + 1) % N;
    if (count < N) count++;
    float v = speed(ms);
    int trend = v > MIN_SPEED ? 1 : v < -MIN_SPEED ? -1 : 0;
    if (trend != trend_) { trend_ = trend; trendSince_ = ms; }
    direction = trend && ms - trendSince_ >= SUSTAIN_MS ? trend : 0;
    // While walking, forget older positions so they don't drag the distance back afterwards.
    if (direction) while (count && ms - t[at(0)] > FAST_MS) count--;
  }

  // Median distance in cm over the last 10 s (2 s while walking), or -1 with no recent samples.
  int distance(uint32_t now) const {
    uint32_t window = direction ? FAST_MS : SLOW_MS;
    int v[N], n = 0;
    for (int k = 0; k < count; k++) {
      if (now - t[at(k)] > window) continue;
      int x = d[at(k)], j = n++;
      for (; j > 0 && v[j - 1] > x; j--) v[j] = v[j - 1];
      v[j] = x;
    }
    return n ? v[n / 2] : -1;
  }

  // Line fit over the last 2 s.
  float speed(uint32_t now) const {
    float sx = 0, sy = 0, sxx = 0, sxy = 0, lo = 0, hi = -9;
    int n = 0;
    for (int k = 0; k < count; k++) {
      int i = at(k);
      if (now - t[i] > FAST_MS) continue;
      float x = -(float)(now - t[i]) / 1000, y = d[i];
      sx += x; sy += y; sxx += x * x; sxy += x * y; n++;
      if (x < lo) lo = x;
      if (x > hi) hi = x;
    }
    if (n < 5 || hi - lo < 0.8f) return 0;
    return (n * sxy - sx * sy) / (n * sxx - sx * sx);
  }

 private:
  int trend_ = 0;
  uint32_t trendSince_ = 0;
  int at(int k) const { return (next + N - count + k) % N; }  // k = 0 is the oldest sample
};
