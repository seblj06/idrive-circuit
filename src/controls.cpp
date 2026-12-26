// SPDX-License-Identifier: MPL-2.0
/* Everything of this application that changes something on the car: the
 * lamps' patterns, the safety car's flashing and the exhaust flap. Compiled
 * into the full edition only (make EDITION=full, release/package-full.args);
 * the catalogue edition links src/no_controls.cpp instead, and its package
 * asks for no `control` permission: it can only read. */
#include "data.hpp"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "nbt/app/clock.hpp"
#include "nbt/app/log.hpp"

namespace track {

/* --- The lamps ------------------------------------------------------------
 * The front electronic module (0x40) flashes a lamp by itself for the time
 * written to D542 (here 160 ms): nothing is held on, and a flash ends
 * without this application. Sent only to the module this was written for
 * (its F150 identity), in its extended session, each step after a fresh
 * speed of the engine computer's that says the car stands. That check is
 * this application's alone: NBT Manager 0.32.4 never took this car for
 * standing (status 4 with the engine off, in P), so the rule has `drive`. */
namespace {
const uint8_t kFem = 0x40;
const uint8_t kLampFunction[4] = {0x08, 0x05, 0x01, 0x0F};  // fog, high beam, position, reverse
const unsigned kFlashMs = 160, kBeatMs = 500, kQuickMs = 250, kQuick = 16;
// The strobe: flashes of 80 ms every 160 (six a second), the front lamps.
const unsigned kStrobe = 32, kStrobeFlashMs = 80, kStrobeMs = 160;
const unsigned kStandKph = 3;
const uint8_t kFront[] = {kLampFog, kLampHigh, kLampFog, kLampHigh, kLampFog | kLampHigh, 0,
                          kLampFog | kLampHigh, 0};
const uint8_t kRear[] = {kLampPosition, kLampReverse, kLampPosition, kLampReverse,
                         kLampPosition | kLampReverse, 0, kLampPosition | kLampReverse, 0};
const uint8_t kCross[] = {kLampFog | kLampReverse, kLampHigh | kLampPosition, kLampFog | kLampReverse,
                          kLampHigh | kLampPosition, kLampFog | kLampPosition, kLampHigh | kLampReverse,
                          kLampFog | kLampPosition, kLampHigh | kLampReverse};
const uint8_t kShow[] = {kLampFog, kLampPosition, kLampHigh, kLampReverse, 0,
                         kLampHigh | kQuick, kLampHigh | kQuick, kLampReverse | kQuick, kLampReverse | kQuick,
                         kLampFog | kLampPosition, kLampHigh | kLampReverse, 0,
                         kLampFog | kQuick, kLampPosition | kQuick, kLampFog | kQuick, kLampPosition | kQuick,
                         kLampFog | kLampHigh | kLampPosition | kLampReverse, 0,
                         kLampFog | kLampHigh | kLampPosition | kLampReverse, 0};
#define S (kLampFog | kLampHigh | kStrobe)
const uint8_t kStrobeBeats[] = {S, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S, S,
                                S, S, S, S, S, S, S, S, S, S};  // about five seconds
#undef S
const uint8_t* const kPatterns[kLightPatterns] = {kFront, kRear, kCross, kShow, kStrobeBeats};
const size_t kPatternSize[kLightPatterns] = {sizeof(kFront), sizeof(kRear), sizeof(kCross), sizeof(kShow),
                                             sizeof(kStrobeBeats)};
}  // namespace

/* The safety car: the hazard warning lights (lighting function 12: found on
 * the car by the scan, which the module took where it refused the
 * indicators' own 06 and 07), three flashes as quick as the request allows,
 * half a second dark, again, until stopped. At any speed: the owner's
 * choice, for a car that leads others on a circuit. */
LightState DiagSource::lights_safety_car() {
  using nbt::app::Diag;
  static const uint8_t kTurn[1] = {0x12};
  const unsigned kOnMs = 60, kEveryMs = 130, kDarkMs = 500;
  unsigned failed = 0;
  bool any = false;
  for (;;) {
    for (int flash = 0; flash < 3; ++flash) {
      const uint64_t step = nbt::app::monotonic_ms();
      for (int side = 0; side < 1; ++side) {
        if (stop_ || lights_cancel_) return kLightsStopped;
        const uint8_t pulse[] = {0x2E, 0xD5, 0x42, 0x00, kTurn[side], 0x00, static_cast<uint8_t>(kOnMs / 10)};
        uint8_t a[16];
        size_t n = 0;
        const Diag::Status s = dreq(kFem, pulse, sizeof(pulse), a, sizeof(a), &n, 400);
        if (s == Diag::kRefused) return kLightsNotAllowed;
        if (s == Diag::kOk && n == 3 && a[0] == 0x6E && a[1] == 0xD5 && a[2] == 0x42) {
          any = true;
          failed = 0;
        } else {
          // Refused or unheard: said once, tried again; given up after two seconds of it.
          if (failed == 0 || !any) {
            nbt::app::log_info("lights: indicator %02X: status %d, %u bytes, %02X %02X %02X", kTurn[side],
                               static_cast<int>(s), static_cast<unsigned>(n), n > 0 ? a[0] : 0,
                               n > 1 ? a[1] : 0, n > 2 ? a[2] : 0);
          }
          if (!any) return s == Diag::kOk && n >= 3 && a[0] == 0x7F && a[2] == 0x31 ? kLightsNoLamp : kLightsFailed;
          if (++failed > 12) return kLightsFailed;
        }
      }
      lights_lit_ = kLampTurn;
      const uint64_t off = nbt::app::monotonic_ms() + kOnMs;
      while (!stop_ && !lights_cancel_ && nbt::app::monotonic_ms() < step + kEveryMs) {
        if (nbt::app::monotonic_ms() >= off) lights_lit_ = 0;
        struct timespec ts = {0, 5 * 1000 * 1000};
        nanosleep(&ts, NULL);
      }
      lights_lit_ = 0;
    }
    const uint64_t dark = nbt::app::monotonic_ms() + kDarkMs;
    while (nbt::app::monotonic_ms() < dark) {
      if (stop_ || lights_cancel_) return kLightsStopped;
      struct timespec ts = {0, 10 * 1000 * 1000};
      nanosleep(&ts, NULL);
    }
  }
}

namespace {
/* What the module says of its flash (22 D5 42), once: it may tell which
 * functions it has. Always false: it stands in a chain of conditions. */
bool log_d542(const uint8_t* a, size_t n) {
  static bool said = false;
  if (said) return false;
  said = true;
  char hex[3 * 24 + 1];
  size_t at = 0;
  hex[0] = 0;
  for (size_t i = 0; i < n && i < 24; ++i) at += static_cast<size_t>(snprintf(hex + at, sizeof(hex) - at, "%02x ", a[i]));
  nbt::app::log_info("lights: 22 D542 len %u: %s", static_cast<unsigned>(n), hex);
  return false;
}
}  // namespace

/* The safety car, the other way: the indicators' own lamp outputs, switched
 * one by one (request 4501: front module 40 `2F 45 01 03 <output> <state>`,
 * outputs 0D/0E front left/right; rear module 72 `2E 45 01 <output>
 * <state>`, outputs 20/21 rear left/right; all taken on the car by 0.12.0's
 * test). Until stopped, at any speed (the owner's choice). At the end every
 * output is switched off, the front ones given back, and both modules asked
 * for their default session. */
LightState DiagSource::lights_safety_direct() {
  using nbt::app::Diag;
  static const uint8_t kRem = 0x72;
  struct Out {
    uint8_t ecu, id;
  };
  static const Out kOuts[4] = {{kFem, 0x0D}, {kFem, 0x0E}, {kRem, 0x20}, {kRem, 0x21}};
  uint8_t a[16];
  size_t n = 0;
  static const uint8_t kExtended[] = {0x10, 0x03}, kDefault[] = {0x10, 0x01};
  Diag::Status s = dreq(kRem, kExtended, sizeof(kExtended), a, sizeof(a), &n, 600);
  if (s == Diag::kRefused) return kLightsNotAllowed;
  if (s != Diag::kOk || n < 2 || a[0] != 0x50) {
    nbt::app::log_info("lights: rear module session: status %d, %u bytes, %02X %02X %02X", static_cast<int>(s),
                       static_cast<unsigned>(n), n > 0 ? a[0] : 0, n > 1 ? a[1] : 0, n > 2 ? a[2] : 0);
    return kLightsNoSession;
  }
  LightState result = kLightsStopped;
  unsigned failed = 0;
  bool any = false, logged = false;
  // One output on or off; false when the module did not take it.
  struct Switch {
    DiagSource* self;
    bool set(const Out& out, bool on, uint8_t* answer, size_t* size, Diag::Status* status) {
      const uint8_t front[] = {0x2F, 0x45, 0x01, 0x03, out.id, static_cast<uint8_t>(on ? 1 : 0)};
      const uint8_t rear[] = {0x2E, 0x45, 0x01, out.id, static_cast<uint8_t>(on ? 1 : 0)};
      *size = 0;
      *status = out.ecu == kFem ? self->dreq(kFem, front, sizeof(front), answer, 16, size, 400)
                                : self->dreq(out.ecu, rear, sizeof(rear), answer, 16, size, 400);
      return *status == Diag::kOk && *size >= 3 && answer[0] == (out.ecu == kFem ? 0x6F : 0x6E) &&
             answer[1] == 0x45 && answer[2] == 0x01;
    }
  } sw = {this};
  /* A lamp's flash costs two requests, and the car answers one at a time:
   * four lamps together cannot flash faster than eight requests a flash. So
   * the ends take turns: three flashes of the front pair (four requests
   * each), three of the rear pair, and again. Each end shows three quick
   * flashes, then stays dark while the other end has its three. */
  bool running = true;
  unsigned sent = 0, flashes = 0;
  const uint64_t begun = nbt::app::monotonic_ms();
  while (running) {
    for (int end = 0; end < 2 && running; ++end) {
      for (int flash = 0; flash < 3 && running; ++flash) {
        if (stop_ || lights_cancel_) {
          running = false;
          break;
        }
        for (int step = 0; step < 4 && running; ++step) {  // left on, right on, left off, right off
          const Out& out = kOuts[end * 2 + (step & 1)];
          const bool on = step < 2;
          ++sent;
          if (sw.set(out, on, a, &n, &s)) {
            any = true;
            failed = 0;
          } else {
            if (s == Diag::kRefused) {
              result = kLightsNotAllowed;
              running = false;
              break;
            }
            if (!logged) {
              logged = true;
              nbt::app::log_info("lights: output %02X.%02X %s: status %d, %u bytes, %02X %02X %02X", out.ecu, out.id,
                                 on ? "on" : "off", static_cast<int>(s), static_cast<unsigned>(n),
                                 n > 0 ? a[0] : 0, n > 1 ? a[1] : 0, n > 2 ? a[2] : 0);
            }
            if (!any || ++failed > 16) {
              result = kLightsFailed;
              running = false;
              break;
            }
          }
          lights_lit_ = step < 2 && running ? kLampTurn : 0;
        }
        ++flashes;
      }
    }
  }
  const uint64_t took = nbt::app::monotonic_ms() - begun;
  nbt::app::log_info("lights: direct: %u requests in %u ms (%u ms each), %u flashes", sent,
                     static_cast<unsigned>(took), sent ? static_cast<unsigned>(took / sent) : 0, flashes);
  // Whatever happened: every output off, the front ones given back, the rear
  // module's default session (the front's is asked by the caller).
  lights_lit_ = 0;
  for (int k = 0; k < 4; ++k) sw.set(kOuts[k], false, a, &n, &s);
  for (int k = 0; k < 2; ++k) {
    const uint8_t back[] = {0x2F, 0x45, 0x01, 0x00, kOuts[k].id};
    dreq(kFem, back, sizeof(back), a, sizeof(a), &n, 400);
  }
  dreq(kRem, kDefault, sizeof(kDefault), a, sizeof(a), &n, 600);
  return result;
}

LightState DiagSource::lights_show(int pattern) {
  using nbt::app::Diag;
  unsigned missing = 0;
  bool any = false;
  for (size_t i = 0; i < kPatternSize[pattern]; ++i) {
    if (stop_ || lights_cancel_) return kLightsStopped;
    const uint64_t step = nbt::app::monotonic_ms();
    const unsigned beat = kPatterns[pattern][i];
    const bool strobe = (beat & kStrobe) != 0;
    const unsigned flash_ms = strobe ? kStrobeFlashMs : kFlashMs;
    // The car's speed, asked anew before each step (the strobe's steps are
    // short: before every third, twice a second).
    uint8_t a[16];
    size_t n = 0;
    static const uint8_t kSpeed[] = {0x01, 0x0D};
    if (!strobe || i % 3 == 0) {
      if (dreq(0x12, kSpeed, sizeof(kSpeed), a, sizeof(a), &n, 400) != Diag::kOk || n != 3 || a[0] != 0x41 ||
          a[1] != 0x0D) {
        return kLightsNoSpeed;
      }
      if (a[2] > kStandKph) return kLightsMoving;
    }
    unsigned lit = 0;
    for (int k = 0; k < 4; ++k) {
      const unsigned lamp = 1u << k;
      if (!(beat & lamp) || (missing & lamp)) continue;
      if (stop_ || lights_cancel_) return kLightsStopped;
      const uint8_t flash[] = {0x2E, 0xD5, 0x42, 0x00, kLampFunction[k], 0x00,
                               static_cast<uint8_t>(flash_ms / 10)};
      n = 0;
      const Diag::Status s = dreq(kFem, flash, sizeof(flash), a, sizeof(a), &n, 400);
      if (s == Diag::kRefused) return kLightsNotAllowed;
      if (s == Diag::kNotParked) return kLightsMoving;
      if (s == Diag::kOk && n == 3 && a[0] == 0x6E && a[1] == 0xD5 && a[2] == 0x42) {
        lit |= lamp;
        any = true;
      } else if (s == Diag::kOk && n >= 3 && a[0] == 0x7F && a[2] == 0x31) {
        missing |= lamp;  // a lamp this car does not have
        nbt::app::log_info("lights: lamp %02X not there", kLampFunction[k]);
      } else {
        nbt::app::log_info("lights: flash %02X: status %d, %u bytes, %02X %02X %02X", kLampFunction[k],
                           static_cast<int>(s), static_cast<unsigned>(n), n > 0 ? a[0] : 0, n > 1 ? a[1] : 0,
                           n > 2 ? a[2] : 0);
        return kLightsFailed;
      }
    }
    lights_lit_ = lit;
    const uint64_t off = nbt::app::monotonic_ms() + flash_ms;
    const uint64_t next = step + (strobe ? kStrobeMs : (beat & kQuick) ? kQuickMs : kBeatMs);
    while (!stop_ && !lights_cancel_ && nbt::app::monotonic_ms() < next) {
      if (nbt::app::monotonic_ms() >= off) lights_lit_ = 0;
      struct timespec ts = {0, 10 * 1000 * 1000};
      nanosleep(&ts, NULL);
    }
    lights_lit_ = 0;
  }
  return !any ? kLightsNoLamp : missing ? kLightsPartly : kLightsDone;
}

void DiagSource::lights_run(int pattern) {
  using nbt::app::Diag;
  if (pattern < 0 || pattern >= kLightPatterns) return;
  const bool safety = pattern == kSafetyPattern || pattern == kSafetyDirect;
  lights_pattern_ = pattern;
  lights_state_ = kLightsChecking;
  lights_lit_ = 0;
  uint8_t a[64];
  size_t n = 0;
  LightState result;
  // The module this was written for, and that it knows the flash: reads only.
  static const uint8_t kIdentity[] = {0x22, 0xF1, 0x50}, kKnown[] = {0x62, 0xF1, 0x50, 0x0F, 0x16, 0xB0};
  static const uint8_t kFlash[] = {0x22, 0xD5, 0x42};
  static const uint8_t kSpeed[] = {0x01, 0x0D};
  const Diag::Status s = dreq(kFem, kIdentity, sizeof(kIdentity), a, sizeof(a), &n, 600);
  if (s == Diag::kRefused) {
    result = kLightsNotAllowed;
  } else if (s != Diag::kOk || n != sizeof(kKnown) || memcmp(a, kKnown, sizeof(kKnown)) != 0) {
    nbt::app::log_info("lights: module 40 identity: status %d, %u bytes, %02X %02X %02X %02X %02X %02X",
                       static_cast<int>(s), static_cast<unsigned>(n), n > 0 ? a[0] : 0, n > 1 ? a[1] : 0,
                       n > 2 ? a[2] : 0, n > 3 ? a[3] : 0, n > 4 ? a[4] : 0, n > 5 ? a[5] : 0);
    result = kLightsUnknown;
  } else if (dreq(kFem, kFlash, sizeof(kFlash), a, sizeof(a), &n, 600) != Diag::kOk || n <= 3 || a[0] != 0x62) {
    nbt::app::log_info("lights: module 40 has no D542 (%u bytes, %02X)", static_cast<unsigned>(n), n ? a[0] : 0);
    result = kLightsUnknown;
  } else if (log_d542(a, n), !safety &&
             (dreq(0x12, kSpeed, sizeof(kSpeed), a, sizeof(a), &n, 400) != Diag::kOk || n != 3 || a[0] != 0x41)) {
    result = kLightsNoSpeed;
  } else if (!safety && a[2] > kStandKph) {
    nbt::app::log_info("lights: the car moves (%u km/h)", static_cast<unsigned>(a[2]));
    result = kLightsMoving;
  } else if (stop_ || lights_cancel_) {
    result = kLightsStopped;
  } else {
    // Nothing was changed up to here. The module's extended session, the
    // pattern, and its default session again whatever happened.
    static const uint8_t kExtended[] = {0x10, 0x03}, kDefault[] = {0x10, 0x01};
    const Diag::Status e = dreq(kFem, kExtended, sizeof(kExtended), a, sizeof(a), &n, 600);
    if (e == Diag::kRefused) {
      result = kLightsNotAllowed;
    } else if (e == Diag::kNotParked) {
      nbt::app::log_info("lights: session held back by NBT Manager (car not known to stand)");
      result = kLightsMoving;
    } else if (e != Diag::kOk || n < 2 || a[0] != 0x50 || a[1] != 0x03) {
      nbt::app::log_info("lights: session: status %d, %u bytes, %02X %02X %02X", static_cast<int>(e),
                         static_cast<unsigned>(n), n > 0 ? a[0] : 0, n > 1 ? a[1] : 0, n > 2 ? a[2] : 0);
      result = kLightsNoSession;
    } else {
      lights_state_ = kLightsPlaying;
      nbt::app::log_info("lights: pattern %d", pattern);
      lights_code_ = -1;
      result = pattern == kSafetyDirect ? lights_safety_direct()
                                        : safety ? lights_safety_car() : lights_show(pattern);
      lights_code_ = -1;
    }
    if (e != Diag::kRefused) dreq(kFem, kDefault, sizeof(kDefault), a, sizeof(a), &n, 600);
  }
  lights_lit_ = 0;
  lights_state_ = result;
  nbt::app::log_info("lights: ended %d", static_cast<int>(result));
}

/* --- The exhaust flap -------------------------------------------------------
 * One input/output control of the engine computer's (2F 60FD): 00 gives the
 * flap back to the engine, 03 with a value holds it open or closed. Sent
 * once, on the knob, the car standing or moving (the policy's `drive`): the
 * owner's choice. What the engine computer does with it afterwards is its
 * own: whether it takes it while driving and until when it holds has to be
 * seen on the car. */
void DiagSource::flap_run(int mode) {
  using nbt::app::Diag;
  if (mode < 0 || mode > 2) return;
  flap_state_ = kFlapWorking;
  flap_nrc_ = 0;
  static const uint8_t kAuto[] = {0x2F, 0x60, 0xFD, 0x00};
  static const uint8_t kHold[2][6] = {{0x2F, 0x60, 0xFD, 0x03, 0x14, 0xFE},   // open
                                      {0x2F, 0x60, 0xFD, 0x03, 0x23, 0x28}};  // closed
  // An engine computer that wants four bytes (it answers 13 to two): the workshop test's own.
  static const uint8_t kHoldLong[2][8] = {{0x2F, 0x60, 0xFD, 0x03, 0x19, 0x99, 0x0A, 0xFF},
                                          {0x2F, 0x60, 0xFD, 0x03, 0xE6, 0x66, 0x0A, 0xFF}};
  uint8_t a[32];
  size_t n = 0;
  FlapState result;
  {
    n = 0;
    Diag::Status s = mode == 0 ? dreq(0x12, kAuto, sizeof(kAuto), a, sizeof(a), &n, 1600)
                               : dreq(0x12, kHold[mode - 1], 6, a, sizeof(a), &n, 1600);
    if (mode && s == Diag::kOk && n >= 3 && a[0] == 0x7F && a[2] == 0x13) {
      n = 0;
      s = dreq(0x12, kHoldLong[mode - 1], 8, a, sizeof(a), &n, 1600);
    }
    if (s == Diag::kRefused) {
      result = kFlapNotAllowed;
    } else if (s == Diag::kNotParked) {
      result = kFlapMoving;
    } else if (s == Diag::kOk && n >= 3 && a[0] == 0x6F && a[1] == 0x60 && a[2] == 0xFD) {
      flap_mode_ = mode;
      result = kFlapConfirmed;
    } else if (s == Diag::kOk && n >= 3 && a[0] == 0x7F) {
      flap_nrc_ = a[2];
      result = kFlapRefused;
    } else {
      result = kFlapNoAnswer;
    }
    nbt::app::log_info("flap: mode %d: status %d, %u bytes, %02X %02X %02X %02X", mode, static_cast<int>(s),
                       static_cast<unsigned>(n), n > 0 ? a[0] : 0, n > 1 ? a[1] : 0, n > 2 ? a[2] : 0,
                       n > 3 ? a[3] : 0);
  }
  flap_state_ = result;
  nbt::app::log_info("flap: ended %d", static_cast<int>(result));
}

}  // namespace track
