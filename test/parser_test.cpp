// g++ -Wall -Wextra -o /tmp/t test/parser_test.cpp && /tmp/t
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <vector>
#include "../src/ld2402.h"
int main() {
  Ld2402 r;
  auto run = [&](std::vector<uint8_t> v) { auto e = Ld2402::NONE; for (auto c : v) { auto x = r.feed(c); if (x) e = x; } return e; };
  auto text = [&](const char *s) { return run({s, s + strlen(s)}); };
  assert(text("distance:123\r\n") == Ld2402::TEXT && r.cm == 123 && r.state == PRESENT);
  assert(text("OFF\r\n") == Ld2402::TEXT && r.state == NOBODY);
  std::vector<uint8_t> f = {0xF4, 0xF3, 0xF2, 0xF1, 0x83, 0, 2, 0x2C, 1};
  for (int i = 0; i < 32; i++) { uint32_t v = i < 16 ? 1000 : 100000; for (int b = 0; b < 4; b++) f.push_back(v >> (8 * b)); }
  for (uint8_t b : {0xF8, 0xF7, 0xF6, 0xF5}) f.push_back(b);
  assert(run(f) == Ld2402::DATA && r.state == STILL && r.cm == 300);
  assert(fabs(r.motionDb[15] - 30) < .01 && fabs(r.microDb[0] - 50) < .01);
  auto g = f; g.insert(g.begin(), {0xF4, 0xF3});  // broken header then a good frame
  assert(run(g) == Ld2402::DATA);
  auto bad = f; bad.back() = 0; assert(run(bad) == Ld2402::NONE); assert(run(f) == Ld2402::DATA);
  // reply documented in the ESPHome component: calibration at 50%
  assert(run({0xFD,0xFC,0xFB,0xFA,6,0,0x0A,1,0,0,50,0,4,3,2,1}) == Ld2402::REPLY);
  assert(r.replyCmd == 0x010A && r.replyStatus == 0 && r.replyLen == 2 && r.reply[0] == 50);
  Tracker t; for (int i = 0; i < 30; i++) t.add(5000 + i * 100, 500 - i * 10);
  assert(fabs(t.speed(7900) + 100) < 1); assert(t.speed(20000) == 0);
  // walk away from 1 m to 5 m at 1 m/s, then stand there
  Tracker w; uint32_t ms = 1000;
  for (int i = 0; i < 50; i++, ms += 100) w.add(ms, 100);
  assert(w.direction == 0 && w.distance(ms) == 100);
  for (int i = 1; i <= 40; i++, ms += 100) w.add(ms, 100 + i * 10);
  assert(w.direction == 1 && w.distance(ms) > 350);
  for (int i = 0; i < 40; i++, ms += 100) w.add(ms, 500);
  assert(w.direction == 0 && w.distance(ms) == 500);
  // a one-second jump neither moves the distance nor shows a direction
  for (int i = 0; i < 10; i++, ms += 100) { w.add(ms, 300); assert(w.direction == 0 && w.distance(ms) == 500); }
  w.reset(); assert(w.distance(ms) == -1);
  puts("ok");
}
