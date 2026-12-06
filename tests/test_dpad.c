// PC test of dpad8.h (pico-1.9, pico-2.3): eight-direction D-pad from the left trackpad position.
// Run: gcc -std=c11 -Wall -I ../src -o test_dpad test_dpad.c -lm && ./test_dpad
#include <stdio.h>
#include "dpad8.h"
#include "settings.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define R 30000  // a click well away from the centre
#define PI 3.14159265f

static uint8_t at(float deg, int diag) {
  float a = deg * PI / 180.0f;
  return dpad8_from_pad((int32_t)(R * cosf(a)), (int32_t)(R * sinf(a)), diag, 20);
}

// Raw reading of a thumb at physical angle deg: the pad sits 15 degrees rotated, so the raw
// angle is 15 degrees anticlockwise of the physical one (SDL turns it back by -15).
static uint8_t phys(uint8_t prev, float deg) {
  float a = (deg + 15.0f) * PI / 180.0f;
  return dpad8_update(prev, (int32_t)(R * cosf(a)), (int32_t)(R * sinf(a)), DPAD_DIAGONAL_DEGREES,
                      DPAD_PAD_ROTATION_DEGREES, DPAD_HYSTERESIS_DEGREES, DPAD_CENTRE_DEADZONE_PERCENT);
}

static int zone(uint8_t d) {  // 0 = right, 1 = up-right ... 7 = down-right; -1 = other
  static const uint8_t order[8] = {DPAD8_RIGHT, DPAD8_UP | DPAD8_RIGHT, DPAD8_UP, DPAD8_UP | DPAD8_LEFT,
                                   DPAD8_LEFT, DPAD8_DOWN | DPAD8_LEFT, DPAD8_DOWN, DPAD8_DOWN | DPAD8_RIGHT};
  for (int i = 0; i < 8; i++) if (order[i] == d) return i;
  return -1;
}

int main(void) {
  // --- pico-1.9 behaviour (no rotation, no hysteresis) ---
  CHECK(at(0, 45) == DPAD8_RIGHT);
  CHECK(at(90, 45) == DPAD8_UP);
  CHECK(at(180, 45) == DPAD8_LEFT);
  CHECK(at(270, 45) == DPAD8_DOWN);
  CHECK(at(45, 45) == (DPAD8_UP | DPAD8_RIGHT));
  CHECK(at(135, 45) == (DPAD8_UP | DPAD8_LEFT));
  CHECK(at(225, 45) == (DPAD8_DOWN | DPAD8_LEFT));
  CHECK(at(315, 45) == (DPAD8_DOWN | DPAD8_RIGHT));
  CHECK(at(20, 45) == DPAD8_RIGHT);
  CHECK(at(25, 45) == (DPAD8_UP | DPAD8_RIGHT));
  CHECK(at(30, 20) == DPAD8_RIGHT);
  CHECK(at(40, 20) == (DPAD8_UP | DPAD8_RIGHT));
  for (int deg = 0; deg < 360; deg += 5) {
    uint8_t d = at((float)deg + 1.0f, 0);
    CHECK(d == DPAD8_UP || d == DPAD8_DOWN || d == DPAD8_LEFT || d == DPAD8_RIGHT);
  }
  for (int diag = 0; diag <= 60; diag += 15)
    for (int deg = 0; deg < 360; deg += 3) {
      uint8_t d = at((float)deg + 0.5f, diag);
      CHECK(d != 0);
      CHECK(!((d & DPAD8_UP) && (d & DPAD8_DOWN)) && !((d & DPAD8_LEFT) && (d & DPAD8_RIGHT)));
    }
  CHECK(dpad8_from_pad(3000, 3000, 45, 20) == 0);
  CHECK(dpad8_from_pad(7000, 0, 45, 20) == DPAD8_RIGHT);

  // --- pico-2.3 settings ---
  // test report: straight left gave left + down. Physical left, and up to 15 degrees either
  // side of it, is now left alone
  CHECK(phys(0, 180) == DPAD8_LEFT);
  CHECK(phys(0, 195) == DPAD8_LEFT);
  CHECK(phys(0, 165) == DPAD8_LEFT);
  CHECK(phys(0, 0) == DPAD8_RIGHT && phys(0, 90) == DPAD8_UP && phys(0, 270) == DPAD8_DOWN);
  CHECK(phys(0, 225) == (DPAD8_DOWN | DPAD8_LEFT) && phys(0, 45) == (DPAD8_UP | DPAD8_RIGHT));
  // the raw reading of straight left (15 degrees towards down) is what pico-2.2 turned into a
  // diagonal near the zone edge; now it is plain left
  CHECK(dpad8_update(0, (int32_t)(R * cosf(195 * PI / 180)), (int32_t)(R * sinf(195 * PI / 180)),
                     DPAD_DIAGONAL_DEGREES, DPAD_PAD_ROTATION_DEGREES, DPAD_HYSTERESIS_DEGREES, 20) == DPAD8_LEFT);

  // sliding round the pad while it stays clicked: all eight directions in order, each once,
  // both ways round, never two opposite directions, never empty
  for (int dir = -1; dir <= 1; dir += 2) {
    uint8_t d = 0;
    int seen[8] = {0}, changes = 0, last = -2, bad = 0;
    for (int step = 0; step <= 720; step++) {
      float deg = 10.0f + dir * step * 0.5f;  // 360 degrees in half-degree steps
      d = phys(d, deg);
      int z = zone(d);
      if (z < 0) { bad++; continue; }
      if (z != last) {
        if (last >= 0 && z != (last + (dir > 0 ? 1 : 7)) % 8) bad++;  // must be the next zone
        seen[z]++;
        changes++;
        last = z;
      }
    }
    CHECK(bad == 0);
    for (int i = 0; i < 8; i++) CHECK(seen[i] >= 1);
    CHECK(changes == 9);  // eight zones plus the first one again at the end of the circle
  }
  // hysteresis: sitting on a zone edge does not flicker
  {
    float edge = 90.0f - 45.0f - DPAD_DIAGONAL_DEGREES / 2.0f;  // right / up-right edge (27.5)
    uint8_t d = phys(0, edge - 3.0f);
    CHECK(d == DPAD8_RIGHT);
    for (int i = 0; i < 20; i++) {
      d = phys(d, edge + ((i & 1) ? 2.0f : -2.0f));  // jitter of +-2 degrees across the edge
      CHECK(d == DPAD8_RIGHT);
    }
    d = phys(d, edge + 6.0f);
    CHECK(d == (DPAD8_UP | DPAD8_RIGHT));
    d = phys(d, edge - 2.0f);
    CHECK(d == (DPAD8_UP | DPAD8_RIGHT));  // stays until 4 degrees past the edge
    d = phys(d, edge - 6.0f);
    CHECK(d == DPAD8_RIGHT);
  }
  // large hysteresis values are limited: still never opposites, never empty
  for (int diag = 0; diag <= 60; diag += 10) {
    uint8_t d = 0;
    for (int step = 0; step < 1440; step++) {
      float a = step * 0.5f * PI / 180.0f;
      d = dpad8_update(d, (int32_t)(R * cosf(a)), (int32_t)(R * sinf(a)), diag, 15, 40, 20);
      CHECK(d != 0);
      CHECK(!((d & DPAD8_UP) && (d & DPAD8_DOWN)) && !((d & DPAD8_LEFT) && (d & DPAD8_RIGHT)));
    }
  }

  if (fails == 0) printf("all dpad tests passed (0 failures)\n");
  else printf("FAILED (%d failures)\n", fails);
  return fails ? 1 : 0;
}
