// lizard.h
// Pure logic for lizard mode, kept apart from the Bluetooth and USB code so it can be tested
// on a PC. No library headers here.
//
//   ComboFilter / comboUpdate(): the Start + Select switch, with a short wait so that the
//     first of the two buttons is not sent on its own.
//   PointerTracker / pointerUpdate(): right trackpad finger movement -> mouse counts, as a
//     trackball (pico-2.0: smoothing, start threshold, slow-speed precision, glide with friction).
//   ScrollTracker / scrollUpdate(): left trackpad swipes -> scroll wheel notches.
//   TickCounter / tickUpdate(): when to give a small haptic click while a finger moves.
//   gyroToStick(): gyro turning speed -> right-stick push for motion aiming.
#pragma once
#include <stdint.h>
#include <math.h>

// ----- Start + Select combo -----
// Start and Select are held back for up to windowMs when pressed on their own, to see whether
// the other one follows. Both together (nothing else held) = the switch; neither is sent then,
// until both are released. Otherwise a button is sent once the window ends, or at once if
// another button is held (or the other of the two is already being sent). A tap shorter than
// the window is still sent, for tapMs.
enum ComboPhase : uint8_t { CP_IDLE, CP_WAITING, CP_PASSING, CP_TAP };

struct ComboFilter {
  ComboPhase phase[2] = {CP_IDLE, CP_IDLE};  // [0] = Start, [1] = Select
  uint32_t since[2] = {0, 0};
  bool latched = false;                      // combo used; ignore both until both released
};

// raw[0] = Start, raw[1] = Select as pressed now; out = what to send now.
// Returns true at the moment the combo is pressed.
static inline bool comboUpdate(ComboFilter& f, const bool raw[2], bool otherHeld, uint32_t now,
                               uint32_t windowMs, uint32_t tapMs, bool out[2]) {
  out[0] = out[1] = false;
  if (f.latched) {
    if (!raw[0] && !raw[1]) f.latched = false;
    return false;
  }
  if (raw[0] && raw[1] && !otherHeld && f.phase[0] != CP_PASSING && f.phase[1] != CP_PASSING &&
      f.phase[0] != CP_TAP && f.phase[1] != CP_TAP) {
    f.latched = true;
    f.phase[0] = f.phase[1] = CP_IDLE;
    return true;
  }
  for (int i = 0; i < 2; i++) {
    int o = 1 - i;
    switch (f.phase[i]) {
      case CP_IDLE:
        if (raw[i]) {
          if (otherHeld || f.phase[o] == CP_PASSING) {
            f.phase[i] = CP_PASSING;
          } else {
            f.phase[i] = CP_WAITING;
            f.since[i] = now;
          }
        }
        break;
      case CP_WAITING:
        if (!raw[i]) {
          f.phase[i] = CP_TAP;
          f.since[i] = now;
        } else if (otherHeld || now - f.since[i] >= windowMs) {
          f.phase[i] = CP_PASSING;
        }
        break;
      case CP_PASSING:
        if (!raw[i]) f.phase[i] = CP_IDLE;
        break;
      case CP_TAP:
        if (now - f.since[i] >= tapMs) f.phase[i] = CP_IDLE;
        break;
    }
    out[i] = f.phase[i] == CP_PASSING || f.phase[i] == CP_TAP;
  }
  return false;
}

// ----- Right trackpad -> mouse, as a trackball (pico-2.0) -----
// Input: running totals of finger movement on the pad (pad units, 65536 across the 40 mm pad,
// y down-positive) and whether a finger is on the pad. Output: whole mouse counts to send.
// Modelled on the Steam Controller's trackpad mouse settings (Steam's "input source modes"):
//   - smoothing: removes jitter (each finger step is blended with the previous one);
//   - minimum movement threshold: from rest, movement is held back until it passes a small
//     distance, so a resting or pressing thumb does not nudge the cursor;
//   - precision: slow finger movement moves the cursor less per mm than fast movement
//     (Steam's "acceleration"), for fine positioning;
//   - trackball: a flick keeps the cursor rolling, slowed by friction; touching stops it.
// p.travel collects how far the "ball" has rolled (counts, finger and glide), for the
// trackball haptic ticks.
struct PointerConfig {
  float unitsPerCount;       // pad units per mouse count at full gain (52 = one pad width ~1,250 counts)
  bool momentum;             // trackball: glide after a flick
  float glideMinSpeed;       // counts per ms at lift-off needed to glide
  float glideStopSpeed;      // glide ends below this
  float glideDecayPerMs;     // speed kept per ms while gliding (friction)
  uint32_t glideMaxPauseMs;  // the finger must have moved this recently before lift-off
  float precisionGain;       // gain for slow finger movement (fraction of full)
  float precisionSlow;       // finger speed (pad units per ms) at or below which precisionGain applies
  float precisionFast;       // finger speed at or above which the gain is full
  float smoothing;           // 0..0.9: share of the previous step blended into each step
  float startThreshold;      // pad units the finger must move from rest before the cursor moves
  uint32_t restMs;           // no movement for this long = at rest again
};

struct PointerTracker {
  bool primed = false;
  int32_t lastTotalX = 0, lastTotalY = 0;
  float remX = 0, remY = 0;    // fractions of a count
  float velX = 0, velY = 0;    // counts per ms
  float prevU = 0, prevV = 0;  // previous smoothed finger step (pad units)
  float accU = 0, accV = 0;    // movement held back below the start threshold
  bool moving = false;
  uint32_t lastMoveMs = 0, lastTickMs = 0;
  bool wasTouch = false;
  bool gliding = false;
  float travel = 0;            // counts rolled, for haptic ticks (the caller takes them out)
};

// Gain for a finger speed (pad units per ms)
static inline float pointerGain(const PointerConfig& c, float speed) {
  if (c.precisionFast <= c.precisionSlow) return 1.0f;
  float f = (speed - c.precisionSlow) / (c.precisionFast - c.precisionSlow);
  if (f < 0) f = 0;
  if (f > 1) f = 1;
  return c.precisionGain + (1.0f - c.precisionGain) * f;
}

// Call often (every loop). Adds whole counts to *outX / *outY.
static inline void pointerUpdate(PointerTracker& p, const PointerConfig& c, int32_t totalX,
                                 int32_t totalY, bool touch, uint32_t now, int32_t* outX,
                                 int32_t* outY) {
  if (!p.primed) {
    p = PointerTracker();
    p.primed = true;
    p.lastTotalX = totalX;
    p.lastTotalY = totalY;
    p.lastTickMs = now;
    p.lastMoveMs = now;
    p.wasTouch = touch;
    return;
  }
  int32_t du = totalX - p.lastTotalX;
  int32_t dv = totalY - p.lastTotalY;
  p.lastTotalX = totalX;
  p.lastTotalY = totalY;
  uint32_t dt = now - p.lastTickMs;
  p.lastTickMs = now;

  float cx = 0, cy = 0;
  if (touch) {
    p.gliding = false;  // a finger on the ball stops it
    if (du != 0 || dv != 0) {
      uint32_t span = now - p.lastMoveMs;
      if (span < 1) span = 1;
      if (span > 50) span = 50;
      p.lastMoveMs = now;
      float rawSpeed = sqrtf((float)du * du + (float)dv * dv) / (float)span;
      // jitter filter
      float su = c.smoothing * p.prevU + (1.0f - c.smoothing) * (float)du;
      float sv = c.smoothing * p.prevV + (1.0f - c.smoothing) * (float)dv;
      p.prevU = su;
      p.prevV = sv;
      // minimum movement threshold from rest
      if (!p.moving) {
        p.accU += su;
        p.accV += sv;
        if (p.accU * p.accU + p.accV * p.accV >= c.startThreshold * c.startThreshold) {
          p.moving = true;
          su = p.accU;
          sv = p.accV;
          p.accU = p.accV = 0;
        } else {
          su = sv = 0;
        }
      }
      float g = pointerGain(c, rawSpeed) / c.unitsPerCount;
      cx = su * g;
      cy = sv * g;
      // smoothed speed of the ball (counts per ms), used for the glide after a flick
      p.velX = 0.5f * p.velX + 0.5f * (cx / span);
      p.velY = 0.5f * p.velY + 0.5f * (cy / span);
    } else if (now - p.lastMoveMs > c.restMs) {
      p.velX = p.velY = 0;  // finger resting: at rest again
      p.moving = false;
      p.accU = p.accV = p.prevU = p.prevV = 0;
    }
  } else {
    if (p.wasTouch) {
      p.moving = false;
      p.accU = p.accV = p.prevU = p.prevV = 0;
      if (c.momentum && now - p.lastMoveMs <= c.glideMaxPauseMs) {
        float sp2 = p.velX * p.velX + p.velY * p.velY;
        p.gliding = sp2 >= c.glideMinSpeed * c.glideMinSpeed;
      }
    }
    if (p.gliding && dt > 0) {
      cx = p.velX * dt;
      cy = p.velY * dt;
      float f = powf(c.glideDecayPerMs, (float)dt);
      p.velX *= f;
      p.velY *= f;
      float sp2 = p.velX * p.velX + p.velY * p.velY;
      if (sp2 < c.glideStopSpeed * c.glideStopSpeed) p.gliding = false;
    }
    if (!p.gliding) p.velX = p.velY = 0;
  }
  p.wasTouch = touch;

  p.travel += fabsf(cx) + fabsf(cy);
  p.remX += cx;
  p.remY += cy;
  int32_t wx = (int32_t)p.remX;  // whole counts (toward zero)
  int32_t wy = (int32_t)p.remY;
  p.remX -= wx;
  p.remY -= wy;
  *outX += wx;
  *outY += wy;
}

// ----- Left trackpad -> scroll wheel -----
// A swipe scrolls one notch per unitsPerStep of finger travel. Up/down swipes give wheel
// notches, sideways swipes give horizontal scroll (pan). Once one direction has scrolled
// during a touch, the other is ignored until the finger lifts, so a slightly slanted swipe
// does not scroll both ways. Nothing scrolls while the pad is clicked (the click quadrants are
// the arrow keys).
struct ScrollConfig {
  int32_t unitsPerStep;  // pad units (65536 across the pad) per notch
  bool natural;          // true: content follows the finger (like a phone); false: like a wheel
  bool horizontal;       // allow sideways scrolling
};

struct ScrollTracker {
  bool primed = false;
  int32_t lastX = 0, lastY = 0;
  int32_t accX = 0, accY = 0;
  int8_t lockedAxis = 0;  // 0 none yet, 1 vertical, 2 horizontal (for this touch)
};

// Adds notches to *wheel (positive = scroll up) and *pan (positive = scroll right).
static inline void scrollUpdate(ScrollTracker& s, const ScrollConfig& c, int32_t totalX, int32_t totalY,
                                bool touch, bool clicked, int32_t* wheel, int32_t* pan) {
  if (!s.primed) {
    s.primed = true;
    s.lastX = totalX;
    s.lastY = totalY;
    return;
  }
  int32_t du = totalX - s.lastX;
  int32_t dv = totalY - s.lastY;  // down-positive
  s.lastX = totalX;
  s.lastY = totalY;
  if (!touch || clicked || c.unitsPerStep <= 0) {
    s.accX = s.accY = 0;
    if (!touch) s.lockedAxis = 0;
    return;
  }
  if (s.lockedAxis != 2) s.accY += dv;
  if (s.lockedAxis != 1 && c.horizontal) s.accX += du;
  // Finger down (dv > 0): natural -> content moves down -> scroll up (wheel +).
  //                       wheel-like -> scroll down (wheel -).
  while (s.accY >= c.unitsPerStep || s.accY <= -c.unitsPerStep) {
    int32_t dir = s.accY > 0 ? 1 : -1;
    s.accY -= dir * c.unitsPerStep;
    *wheel += c.natural ? dir : -dir;
    s.lockedAxis = 1;
    s.accX = 0;
  }
  // Finger right (du > 0): natural -> content moves right -> scroll left (pan -).
  while (s.lockedAxis != 1 && (s.accX >= c.unitsPerStep || s.accX <= -c.unitsPerStep)) {
    int32_t dir = s.accX > 0 ? 1 : -1;
    s.accX -= dir * c.unitsPerStep;
    *pan += c.natural ? -dir : dir;
    s.lockedAxis = 2;
    s.accY = 0;
  }
}

// ----- Haptic clicks while a finger moves -----
// Returns true when a click is due: every unitsPerTick of finger travel (|dx| + |dy|), at most
// one per minGapMs. Travel is forgotten when the finger lifts.
struct TickCounter {
  bool primed = false;
  int32_t lastX = 0, lastY = 0;
  int32_t acc = 0;
  uint32_t lastTickMs = 0;
};

static inline bool tickUpdate(TickCounter& t, int32_t totalX, int32_t totalY, bool touch, uint32_t now,
                              int32_t unitsPerTick, uint32_t minGapMs) {
  if (!t.primed) {
    t.primed = true;
    t.lastX = totalX;
    t.lastY = totalY;
    t.lastTickMs = now - minGapMs;
    return false;
  }
  int32_t du = totalX - t.lastX;
  int32_t dv = totalY - t.lastY;
  t.lastX = totalX;
  t.lastY = totalY;
  if (!touch || unitsPerTick <= 0) {
    t.acc = 0;
    return false;
  }
  t.acc += (du < 0 ? -du : du) + (dv < 0 ? -dv : dv);
  if (t.acc > 2 * unitsPerTick) t.acc = 2 * unitsPerTick;  // no backlog of clicks
  if (t.acc >= unitsPerTick && now - t.lastTickMs >= minGapMs) {
    t.acc -= unitsPerTick;
    t.lastTickMs = now;
    return true;
  }
  return false;
}

// ----- Gyro -> right stick -----
// Turning speed maps to stick push: deadzoneDps and below = no push; above it the push starts
// at minStickFrac (to get past a game's own stick dead zone) and reaches full at fullStickDps.
// Raw gyro units: 16.384 per degree per second (Steam Controller, +/-2000 deg/s).
// pitchRaw: positive = nose up. yawRaw: positive = turning left (right-handed, Y up).
struct GyroConfig {
  float fullStickDps;
  float minStickFrac;
  float deadzoneDps;
  bool invertX;
  bool invertY;
};

static inline int32_t gyroAxis(const GyroConfig& c, float dps) {
  float mag = dps < 0 ? -dps : dps;
  if (mag <= c.deadzoneDps) return 0;
  float span = c.fullStickDps - c.deadzoneDps;
  float frac = span > 0 ? (mag - c.deadzoneDps) / span : 1.0f;
  if (frac > 1.0f) frac = 1.0f;
  float push = c.minStickFrac + (1.0f - c.minStickFrac) * frac;
  int32_t v = (int32_t)(push * 32767.0f + 0.5f);
  if (v > 32767) v = 32767;
  return dps < 0 ? -v : v;
}

// outX: right positive. outY: down positive (HID/Android stick convention).
static inline void gyroToStick(const GyroConfig& c, int32_t pitchRaw, int32_t yawRaw, int32_t* outX,
                               int32_t* outY) {
  const float LSB_PER_DPS = 16.384f;
  float yawDps = yawRaw / LSB_PER_DPS;
  float pitchDps = pitchRaw / LSB_PER_DPS;
  int32_t x = gyroAxis(c, -yawDps);    // turning right (negative yaw) -> stick right
  int32_t y = gyroAxis(c, -pitchDps);  // nose up (positive pitch) -> stick up (negative)
  *outX = c.invertX ? -x : x;
  *outY = c.invertY ? -y : y;
}
