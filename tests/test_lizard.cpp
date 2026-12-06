// PC test of the trackball mouse in lizard.h (pico-2.0).
// Run: g++ -std=c++17 -Wall -I ../src -o test_lizard test_lizard.cpp && ./test_lizard
#include <stdio.h>
#include <stdlib.h>
#include "lizard.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Same values as players.cpp with the default settings (75 % speed, medium friction)
static PointerConfig cfg(float decay) {
  return PointerConfig{52.0f * 100.0f / 75.0f, true, 0.3f, 0.02f, decay, 40, 0.40f, 15.0f, 150.0f, 0.5f, 600.0f, 60};
}

struct Sim {
  PointerTracker p;
  PointerConfig c;
  int32_t x = 0, y = 0;   // finger totals
  int32_t outX = 0, outY = 0;
  uint32_t now = 1000;
  bool touch = false;
  explicit Sim(PointerConfig cc) : c(cc) { pointerUpdate(p, c, x, y, touch, now, &outX, &outY); }
  // one millisecond; a new finger report every 4 ms
  void step(int32_t vx_per_report, int32_t vy_per_report) {
    now++;
    if (touch && now % 4 == 0) { x += vx_per_report; y += vy_per_report; }
    pointerUpdate(p, c, x, y, touch, now, &outX, &outY);
  }
  void run(uint32_t ms, int32_t vx = 0, int32_t vy = 0) { for (uint32_t i = 0; i < ms; i++) step(vx, vy); }
};

int main(void) {
  // 1. A resting thumb with jitter (+-200 units) does not move the cursor or roll the ball
  {
    Sim s(cfg(0.993f));
    s.touch = true;
    for (int i = 0; i < 250; i++) { s.run(4, (i % 2) ? 200 : -200, (i % 4 < 2) ? 150 : -150); }  // zero-mean noise
    CHECK(s.outX == 0 && s.outY == 0);
    CHECK(s.p.travel < 0.5f);
  }
  // 2. Precision: the same 20,000-unit finger move, slow (10 units/ms) vs fast (200 units/ms)
  int32_t slowCounts, fastCounts;
  {
    Sim s(cfg(0.993f));
    s.touch = true;
    s.run(2000, 40, 0);  // 40 units per 4 ms report = 10 units/ms, 2 s = 20,000 units
    slowCounts = s.outX;
  }
  {
    Sim s(cfg(0.993f));
    s.touch = true;
    s.run(100, 800, 0);  // 200 units/ms, 0.1 s = 20,000 units
    fastCounts = s.outX;
    s.touch = false;
  }
  printf("slow move: %d counts, fast move: %d counts (full gain would be %d)\n", (int)slowCounts, (int)fastCounts,
         (int)(20000 / (52.0f * 100.0f / 75.0f)));
  CHECK(fastCounts > 250 && fastCounts < 300);         // about full gain (288)
  CHECK(slowCounts > 0.35f * fastCounts && slowCounts < 0.45f * fastCounts);
  // 3. Trackball: a flick keeps rolling after the finger lifts, then stops
  int32_t glideMedium;
  {
    Sim s(cfg(0.993f));
    s.touch = true;
    s.run(60, 1200, 0);  // flick: 300 units/ms
    int32_t atLift = s.outX;
    s.touch = false;
    s.run(3000);
    glideMedium = s.outX - atLift;
    CHECK(glideMedium > 50);
    CHECK(!s.p.gliding);
    int32_t stopped = s.outX;
    s.run(500);
    CHECK(s.outX == stopped);
    CHECK(s.p.travel > 50);  // the ball rolled during the glide too (haptic ticks)
  }
  // 4. Friction: low rolls farther than medium, high less far
  {
    Sim lo(cfg(0.997f)), hi(cfg(0.985f));
    lo.touch = hi.touch = true;
    lo.run(60, 1200, 0); hi.run(60, 1200, 0);
    int32_t loLift = lo.outX, hiLift = hi.outX;
    lo.touch = hi.touch = false;
    lo.run(5000); hi.run(5000);
    CHECK(lo.outX - loLift > glideMedium && glideMedium > hi.outX - hiLift);
  }
  // 5. Touching the pad stops the ball
  {
    Sim s(cfg(0.997f));
    s.touch = true;
    s.run(60, 1200, 0);
    s.touch = false;
    s.run(100);
    CHECK(s.p.gliding);
    s.touch = true;
    int32_t at = s.outX;
    s.run(500);  // resting finger
    CHECK(!s.p.gliding && s.outX == at);
  }
  // 6. A slow drag still moves (the start threshold only holds back the first 600 units)
  {
    Sim s(cfg(0.993f));
    s.touch = true;
    s.run(400, 20, 0);  // 5 units/ms for 0.4 s = 2,000 units
    CHECK(s.outX > 5);
  }

  if (fails == 0) printf("all lizard tests passed (0 failures)\n");
  else printf("FAILED (%d failures)\n", fails);
  return fails ? 1 : 0;
}
