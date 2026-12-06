// dpad8.h - 8-direction D-pad from a trackpad position (pico-1.9, reworked in pico-2.3).
//
// The Steam Controller reports its left-trackpad D-pad as four click quadrants, one direction
// at a time. An Xbox D-pad also gives the diagonals (two neighbouring directions at once), so
// the bridge works the direction out from where the thumb is while the pad is clicked: eight
// zones around the centre. Each diagonal zone is diag_deg wide (45 = all eight zones equal;
// 0 = four directions only); the four straight zones share the rest.
//
// pico-2.3:
// - The trackpads sit 15 degrees rotated in the controller body, so the raw position of a
//   thumb pressing straight left reads about 15 degrees towards down. SDL's Steam Controller
//   driver turns the left pad back by 15 degrees (RotatePad(..., -15 degrees)); rot_deg does
//   the same here.
// - Hysteresis: a direction that is on stays on until the thumb is hyst_deg past its zone
//   edge, and one that is off needs hyst_deg inside its zone, so the edge does not flicker.
// - The caller runs it for every new position while the pad stays clicked (the controller only
//   sends its buttons when they change), so sliding round the pad goes through all eight.
#pragma once

#include <math.h>
#include <stdint.h>

// Same bit values as Bluepad32's DPAD_UP / DOWN / RIGHT / LEFT
#define DPAD8_UP 0x01
#define DPAD8_DOWN 0x02
#define DPAD8_RIGHT 0x04
#define DPAD8_LEFT 0x08

// Angle difference folded into 0..180 degrees.
static inline float dpad8_angle_off(float a, float b) {
    float d = fmodf(fabsf(a - b), 360.0f);
    return d > 180.0f ? 360.0f - d : d;
}

// x right-positive, y up-positive, raw pad units (-32768..32767). prev = the last result for
// this click (0 for a new click). rot_deg turns the reading back by that many degrees
// (positive = clockwise). Returns 0 inside the centre dead zone (deadzone_pct of the radius),
// where the caller keeps the controller's own quadrant.
static inline uint8_t dpad8_update(uint8_t prev, int32_t x, int32_t y, int diag_deg, int rot_deg, int hyst_deg,
                                   int deadzone_pct) {
    if (diag_deg < 0) diag_deg = 0;
    if (diag_deg > 60) diag_deg = 60;
    if (hyst_deg < 0) hyst_deg = 0;
    if (hyst_deg > diag_deg / 2) hyst_deg = diag_deg / 2;  // a direction is always on
    if (2 * hyst_deg >= 90 - diag_deg) hyst_deg = (89 - diag_deg) / 2;  // never opposites together
    float fx = (float)x, fy = (float)y;
    float dz = 32767.0f * (float)deadzone_pct / 100.0f;
    if (fx * fx + fy * fy < dz * dz)
        return 0;
    float angle = atan2f(fy, fx) * (180.0f / 3.14159265f) - (float)rot_deg;
    // A direction is on while the thumb is within 45 + diag/2 degrees of its axis.
    float half = 45.0f + (float)diag_deg / 2.0f;
    static const uint8_t bits[4] = {DPAD8_RIGHT, DPAD8_UP, DPAD8_LEFT, DPAD8_DOWN};
    uint8_t d = 0;
    for (int i = 0; i < 4; i++) {
        float off = dpad8_angle_off(angle, 90.0f * (float)i);
        float limit = (prev & bits[i]) ? half + (float)hyst_deg : half - (float)hyst_deg;
        if (off < limit)
            d |= bits[i];
    }
    if (d == 0)  // only on an exact zone edge: fall back to no hysteresis
        for (int i = 0; i < 4; i++)
            if (dpad8_angle_off(angle, 90.0f * (float)i) < half)
                d |= bits[i];
    return d;
}

// pico-1.9 call, kept for the tests: no rotation, no hysteresis.
static inline uint8_t dpad8_from_pad(int32_t x, int32_t y, int diag_deg, int deadzone_pct) {
    return dpad8_update(0, x, y, diag_deg, 0, 0, deadzone_pct);
}
