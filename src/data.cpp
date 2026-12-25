// SPDX-License-Identifier: MPL-2.0
#include "data.hpp"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "nbt/app/clock.hpp"
#include "nbt/app/log.hpp"
#include "nbt/diag_wire.h"
#include "nbt/most_wire.h"

namespace track {

// --- Store ---

Store::Store() {
  pthread_mutex_init(&mu_, NULL);
  for (int i = 0; i < kChannels; ++i) {
    value_[i] = 0;
    at_[i] = 0;
    has_[i] = false;
  }
}

Store::~Store() { pthread_mutex_destroy(&mu_); }

void Store::image(StoreImage* out) const {
  pthread_mutex_lock(&mu_);
  memcpy(out->value, value_, sizeof(value_));
  memcpy(out->at, at_, sizeof(at_));
  memcpy(out->has, has_, sizeof(has_));
  pthread_mutex_unlock(&mu_);
}

void Store::load(const StoreImage& from) {
  pthread_mutex_lock(&mu_);
  memcpy(value_, from.value, sizeof(value_));
  memcpy(at_, from.at, sizeof(at_));
  memcpy(has_, from.has, sizeof(has_));
  pthread_mutex_unlock(&mu_);
}

void Store::set(Channel ch, float value, uint64_t now_ms) {
  pthread_mutex_lock(&mu_);
  value_[ch] = value;
  at_[ch] = now_ms;
  has_[ch] = true;
  pthread_mutex_unlock(&mu_);
}

bool Store::get(Channel ch, uint64_t now_ms, unsigned max_age_ms, float* out) const {
  pthread_mutex_lock(&mu_);
  const bool ok = has_[ch] && now_ms - at_[ch] <= max_age_ms;
  if (ok) *out = value_[ch];
  pthread_mutex_unlock(&mu_);
  return ok;
}

bool json_number(const char* json, const char* key, double* out) {
  const size_t k = strlen(key);
  for (const char* p = strchr(json, '"'); p; p = strchr(p + 1, '"')) {
    if (strncmp(p + 1, key, k) != 0 || p[1 + k] != '"') continue;
    const char* v = p + 2 + k;
    while (*v == ' ') ++v;
    if (*v != ':') continue;
    ++v;
    while (*v == ' ') ++v;
    char* end = NULL;
    const double number = strtod(v, &end);
    if (end == v) return false;
    *out = number;
    return true;
  }
  return false;
}

// --- iDrive's car data ---

namespace {

/* The names the signed package declares (release/package.args), in order. */
const char* const kNames[] = {
    "navigation.GPSRawData",        // 0
    "engine.temperature",           // 1
    "sensors.temperatureExterior",  // 2
    "sensors.fuel",                 // 3
    "driving.acceleration",         // 4
    "driving.speedActual",          // 5
    "driving.brakeContact",         // 6
    "engine.RPMSpeed",              // 7
    "driving.gear",                 // 8
    "driving.acceleratorPedal",     // 9
    "driving.steeringWheel",        // 10
    "engine.torque",                // 11
    "engine.consumption",           // 12
};
const size_t kNameCount = sizeof(kNames) / sizeof(kNames[0]);
const double kG = 9.80665;

bool plausible(double lat, double lon) {
  return lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180 && (fabs(lat) > 0.01 || fabs(lon) > 0.01);
}

}  // namespace

CarSource::CarSource()
    : ok_(false), gps_count_(0), polls_(0), fuel_count_(-1), fuel_ms_(0), fuel_line_ms_(0) {
  memset(seq_, 0, sizeof(seq_));
  memset(logged_, 0, sizeof(logged_));
}

bool CarSource::init() {
  ok_ = car_.init();
  return ok_;
}

bool CarSource::poll(Store* store, uint64_t now_ms, Fix* fix) {
  if (!ok_) return false;
  bool new_fix = false;
  bool raw_fresh = false;
  ++polls_;
  for (size_t i = 0; i < kNameCount; ++i) {
    char text[256];
    uint64_t seq = 0;
    /* The car writes a value when it changes: one that stays (a standing
     * car's position, the fuel level) is still the current one. Positions are
     * read every time, the rest four times a second. */
    /* Speed, acceleration and the brake are read every time too (twenty
     * times a second): the G-meter and the sprint times live on them. */
    const bool quick = i == 0 || i >= 4;
    if (!quick && polls_ % 5 != 0) continue;
    if (!car_.read(kNames[i], text, sizeof(text), &seq)) continue;
    const bool fresh = seq != seq_[i];
    seq_[i] = seq;
    if (!fresh) {
      if (i == 0) {
        fix->seen_ms = now_ms;
        continue;
      }
    }
    /* The first values of each name, as the car gives them: what a first
     * drive is read from. */
    if (fresh && logged_[i] < (i >= 6 ? 12u : 3u)) {
      ++logged_[i];
      nbt::app::log_info("car data %s: %s", kNames[i], text);
    }
    double a = 0, b = 0;
    switch (i) {
      case 0:  // raw position: preferred, it is not matched to a road
        if (json_number(text, "latitude", &a) && json_number(text, "longitude", &b) &&
            plausible(a, b)) {
          double fixq = 1, speed = -1;
          json_number(text, "fix", &fixq);
          if (fixq <= 0) break;
          fix->lat = a;
          fix->lon = b;
          fix->speed = json_number(text, "speed", &speed) ? static_cast<float>(speed) : -1.0f;
          fix->t_ms = fix->seen_ms = now_ms;
          fix->valid = true;
          new_fix = raw_fresh = true;
          ++gps_count_;
        }
        break;
      case 1:
        if (json_number(text, "oil", &a) && a > -40 && a < 200) {
          store->set(kOil, static_cast<float>(a), now_ms);
        }
        if (json_number(text, "engine", &a) && a > -40 && a < 200) {
          store->set(kCoolant, static_cast<float>(a), now_ms);
        }
        break;
      case 2:
        if (json_number(text, "temperatureExterior", &a) && a > -50 && a < 70) {
          store->set(kAmbient, static_cast<float>(a), now_ms);
        }
        break;
      case 3:
        if (json_number(text, "tanklevel", &a) && a >= 0 && a < 200) {
          store->set(kFuel, static_cast<float>(a), now_ms);
        }
        break;
      case 4:
        /* m/s2 as the car's bus carries them (not confirmed in a car). */
        if (json_number(text, "lateral", &a)) {
          store->set(kAccLat, static_cast<float>(a / kG), now_ms);
        }
        if (json_number(text, "longitudinal", &a)) {
          store->set(kAccLong, static_cast<float>(a / kG), now_ms);
        }
        break;
      case 5:
        if (json_number(text, "speedActual", &a) && a >= 0 && a < 400) {
          store->set(kSpeed, static_cast<float>(a), now_ms);
        }
        break;
      case 6:  // the brake pedal: what the numbers stand for is to be read from a drive
        if (json_number(text, "brakeContact", &a)) store->set(kBrake, static_cast<float>(a), now_ms);
        break;
      /* What iDrive is told, as another car showed it (the gauges application's
       * notes): rpm, percent, degrees, Nm; the field's highest number (65535,
       * 4095, 1024) when the car has none: left out. The gear: 1 N, 2 R, 3 P,
       * 4 D, 5 and up the gears. */
      case 7:
        if (json_number(text, "RPMSpeed", &a) && a >= 0 && a <= 12000) store->set(kRpm, static_cast<float>(a), now_ms);
        break;
      case 8:
        if (json_number(text, "gear", &a) && a >= 1 && a <= 16) store->set(kGear, static_cast<float>(a), now_ms);
        break;
      case 9:
        if (json_number(text, "position", &a) && a >= 0 && a <= 100) store->set(kPedal, static_cast<float>(a), now_ms);
        break;
      case 10:
        if (json_number(text, "angle", &a) && a >= -1000 && a <= 1000) store->set(kSteer, static_cast<float>(a), now_ms);
        break;
      case 11:
        if (json_number(text, "torque", &a) && a >= -1000 && a <= 1000) store->set(kTorque, static_cast<float>(a), now_ms);
        break;
      case 12:
        /* A counter of the fuel burnt, going up as the engine runs (seen: 86,
         * 196, 385, ... at idle): its pace is the consumption. Taken as
         * microlitres until a tank's worth says otherwise; the log keeps it
         * beside the tank's level to set that right. */
        if (json_number(text, "consumption", &a) && a >= 0) {
          store->set(kConsumption, static_cast<float>(a), now_ms);
          if (fuel_count_ < 0 || a < fuel_count_) {  // the first, or the counter began again
            fuel_count_ = a;
            fuel_ms_ = now_ms;
          } else if (now_ms - fuel_ms_ >= 1000) {
            const double per_s = (a - fuel_count_) * 1000.0 / static_cast<double>(now_ms - fuel_ms_);
            store->set(kFuelRate, static_cast<float>(per_s * 0.0036), now_ms);
            fuel_count_ = a;
            fuel_ms_ = now_ms;
          }
          if (now_ms - fuel_line_ms_ >= 30000) {
            fuel_line_ms_ = now_ms;
            float tank = -1;
            store->get(kFuel, now_ms, 600000, &tank);
            nbt::app::log_info("consumption counter %.0f at %llu ms, tank %.0f l", a,
                               static_cast<unsigned long long>(now_ms), static_cast<double>(tank));
          }
        }
        break;
      default:
        break;
    }
  }
  return new_fix;
}

// --- The engine and gearbox computers ---

DiagSource::DiagSource(Store* store)
    : store_(store), started_(false), stop_(false), state_(0), obd_mode_(0), scan_ecu_(0),
      scan_percent_(-1), scan_done_(false), scan_hits_(0),
      scan_silent_(0), scan_asked_(0), scan_began_(0), tyres_on_(false), tyres_read_(0),
      tyres_fails_(0), tyres_wait_(0), gearbox_mode_(0),
      gearbox_fails_(0), gearbox_said_(false), probes_on_(false), probe_cycle_(0), boost_air_kpa_(0), probe_line_ms_(0),
      wheels_on_(false), wheels_line_ms_(0) {
  brake_lines_ = 0;
  lights_want_ = -1;
  lights_pattern_ = -1;
  lights_code_ = -1;
  lights_taken_ = 0;
  flap_want_ = -1;
  flap_state_ = kFlapIdle;
  flap_mode_ = -1;
  flap_nrc_ = 0;
  lights_cancel_ = false;
  lights_state_ = kLightsIdle;
  lights_lit_ = 0;
  scan_dir_[0] = 0;
  memset(tyre_logged_, 0, sizeof(tyre_logged_));
  memset(tyre_last_mbar_, 0, sizeof(tyre_last_mbar_));
  memset(tyre_last_temp_, 0, sizeof(tyre_last_temp_));
  memset(tyre_record_, 0, sizeof(tyre_record_));
  memset(tyre_live_mbar_, 0, sizeof(tyre_live_mbar_));
  memset(tyre_live_temp_, 0, sizeof(tyre_live_temp_));
  pthread_mutex_init(&probe_mu_, NULL);
  pthread_mutex_init(&diag_mu_, NULL);
  outside_waiting_ = 0;
  memset(probe_, 0, sizeof(probe_));
  memset(probe_logged_, 0, sizeof(probe_logged_));
  memset(probe_silent_, 0, sizeof(probe_silent_));
  memset(probe_lines_, 0, sizeof(probe_lines_));
  memset(&watch_, 0, sizeof(watch_));
}

DiagSource::~DiagSource() {
  stop();
  pthread_mutex_destroy(&probe_mu_);
  pthread_mutex_destroy(&diag_mu_);
}

bool DiagSource::start() {
  if (started_) return true;
  if (!diag_.init()) return false;
  stop_ = false;
  if (pthread_create(&thread_, NULL, &DiagSource::thread_main, this) != 0) return false;
  started_ = true;
  return true;
}

void DiagSource::stop() {
  if (!started_) return;
  stop_ = true;
  diag_.cancel();
  pthread_join(thread_, NULL);
  if (!scan_done_) scan_save();  // where the search got to
  started_ = false;
}

/* The manager takes one request at a time: this thread's own and the
 * bridge's go through one lock, and this thread lets a waiting bridge pass
 * first (its reader is a lap timer asking many times a second). */
nbt::app::Diag::Status DiagSource::dread(uint8_t ecu, uint16_t did, uint8_t* out, size_t capacity,
                                         size_t* size, uint8_t* nrc) {
  for (int i = 0; i < 200 && outside_waiting_ > 0 && !stop_; ++i) {
    struct timespec ts = {0, 1000 * 1000};
    nanosleep(&ts, NULL);
  }
  pthread_mutex_lock(&diag_mu_);
  const nbt::app::Diag::Status s = diag_.read(ecu, did, out, capacity, size, nrc);
  pthread_mutex_unlock(&diag_mu_);
  return s;
}

nbt::app::Diag::Status DiagSource::dreq(uint8_t ecu, const uint8_t* uds, size_t uds_size,
                                        uint8_t* answer, size_t capacity, size_t* size,
                                        unsigned timeout_ms) {
  for (int i = 0; i < 200 && outside_waiting_ > 0 && !stop_; ++i) {
    struct timespec ts = {0, 1000 * 1000};
    nanosleep(&ts, NULL);
  }
  pthread_mutex_lock(&diag_mu_);
  const nbt::app::Diag::Status s = diag_.request(ecu, uds, uds_size, answer, capacity, size, timeout_ms);
  pthread_mutex_unlock(&diag_mu_);
  return s;
}

bool DiagSource::outside(uint8_t ecu, const uint8_t* uds, size_t uds_size, uint8_t* answer,
                         size_t capacity, size_t* size) {
  *size = 0;
  if (!started_ || stop_) return false;
  __sync_fetch_and_add(&outside_waiting_, 1);
  pthread_mutex_lock(&diag_mu_);
  __sync_fetch_and_sub(&outside_waiting_, 1);
  size_t n = 0;
  const nbt::app::Diag::Status s = diag_.request(ecu, uds, uds_size, answer, capacity, &n, 400);
  pthread_mutex_unlock(&diag_mu_);
  if (s != nbt::app::Diag::kOk || n == 0) return false;
  *size = n;
  return true;
}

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

void* DiagSource::thread_main(void* self) {
  static_cast<DiagSource*>(self)->run();
  return NULL;
}

/* A standard value of the engine computer: 22 F4<pid>, or OBD mode 01 for an
 * engine computer without those identifiers. */
bool DiagSource::obd(uint8_t pid, uint8_t* data, size_t capacity, size_t* size) {
  using nbt::app::Diag;
  if (obd_mode_ != 2) {
    uint8_t nrc = 0;
    size_t n = 0;
    const Diag::Status s =
        dread(0x12, static_cast<uint16_t>(0xF400 | pid), data, capacity, &n, &nrc);
    if (s == Diag::kOk && n > 0) {
      obd_mode_ = 1;
      *size = n;
      return true;
    }
    if (s != Diag::kOk || obd_mode_ == 1) return false;
  }
  const uint8_t request[2] = {0x01, pid};
  uint8_t answer[16];
  size_t n = 0;
  const Diag::Status s = dreq(0x12, request, sizeof(request), answer, sizeof(answer), &n);
  if (s != Diag::kOk || n < 3 || answer[0] != 0x41 || answer[1] != pid) return false;
  if (obd_mode_ == 0) nbt::app::log_info("engine computer: OBD mode 01");
  obd_mode_ = 2;
  n -= 2;
  if (n > capacity) n = capacity;
  memcpy(data, answer + 2, n);
  *size = n;
  return true;
}

namespace {
/* An answer's data in the log, whole: 32 bytes a line, "<what> len <n>: ..."
 * then "<what> +<offset>: ...". */
void log_bytes(const char* what, const uint8_t* data, size_t n) {
  size_t from = 0;
  do {
    char hex[3 * 32 + 1];
    size_t at = 0;
    for (size_t b = from; b < n && b < from + 32; ++b) {
      at += static_cast<size_t>(snprintf(hex + at, sizeof(hex) - at, "%02x ", data[b]));
    }
    hex[at ? at - 1 : 0] = 0;
    if (from == 0) {
      nbt::app::log_info("%s len %u: %s", what, static_cast<unsigned>(n), hex);
    } else {
      nbt::app::log_info("%s +%u: %s", what, static_cast<unsigned>(from), hex);
    }
    from += 32;
  } while (from < n);
}

/* Where BMW control units keep their measured values. */
const unsigned kScanRanges[][2] = {{0xD000, 0xDFFF}, {0x4000, 0x5FFF}, {0x2000, 0x3FFF}};
const unsigned kScanRangeCount = sizeof(kScanRanges) / sizeof(kScanRanges[0]);
unsigned scan_total() {
  unsigned total = 0;
  for (unsigned i = 0; i < kScanRangeCount; ++i) total += kScanRanges[i][1] - kScanRanges[i][0] + 1;
  return total;
}
}  // namespace

/* scan<ecu>.pos in the data folder: "<asked> <hits>", or "done". */
void DiagSource::scan_save() const {
  if (!scan_dir_[0] || !scan_ecu_) return;
  char path[300];
  snprintf(path, sizeof(path), "%s/scan%02x.pos", scan_dir_, scan_ecu_);
  FILE* f = fopen(path, "w");
  if (!f) return;
  if (scan_done_) {
    fprintf(f, "done\n");
  } else {
    fprintf(f, "%u %u\n", scan_asked_, scan_hits_);
  }
  fclose(f);
}

void DiagSource::set_scan(uint8_t ecu, const char* dir) {
  if (ecu == scan_ecu_) return;
  scan_ecu_ = 0;  // the thread leaves its batch
  snprintf(scan_dir_, sizeof(scan_dir_), "%s", dir ? dir : "");
  scan_done_ = false;
  scan_asked_ = scan_hits_ = scan_silent_ = 0;
  scan_began_ = 0;
  scan_percent_ = -1;
  if (!ecu) return;
  if (scan_dir_[0]) {
    char path[300], word[16];
    snprintf(path, sizeof(path), "%s/scan%02x.pos", scan_dir_, ecu);
    FILE* f = fopen(path, "r");
    if (f) {
      unsigned asked = 0, hits = 0;
      word[0] = 0;
      if (fscanf(f, "%15s", word) == 1) {
        if (!strcmp(word, "done")) {
          scan_done_ = true;
        } else {
          asked = static_cast<unsigned>(strtoul(word, NULL, 10));
          if (fscanf(f, "%u", &hits) != 1) hits = 0;
          if (asked < scan_total()) {
            scan_asked_ = asked;
            scan_hits_ = hits;
          }
        }
      }
      fclose(f);
    }
  }
  scan_ecu_ = ecu;
}

/* A batch of the search: 22 <identifier>, each answer logged as it is. Only
 * while the car is known to stand. */
void DiagSource::scan_step() {
  using nbt::app::Diag;
  const int ecu = scan_ecu_;
  if (!ecu || scan_done_) return;
  const uint64_t now = nbt::app::monotonic_ms();
  float speed = 1;
  if (!store_->get(kSpeed, now, 3000, &speed) || speed > 0.5f) return;
  if (!scan_began_) {
    float oil = 0, coolant = 0;
    const bool has_oil = store_->get(kOil, now, 10000, &oil);
    const bool has_coolant = store_->get(kCoolant, now, 10000, &coolant);
    nbt::app::log_info("scan %02X: from %u of %u identifiers, oil %.0f C, coolant %.0f C", ecu,
                       scan_asked_, scan_total(), has_oil ? static_cast<double>(oil) : -1.0,
                       has_coolant ? static_cast<double>(coolant) : -1.0);
    scan_began_ = now;
  }
  for (int i = 0; i < 96 && !stop_ && scan_ecu_ == ecu; ++i) {
    // The identifier at this place of the ranges, one after the other.
    unsigned left = scan_asked_, did = 0;
    for (unsigned r = 0; r < kScanRangeCount; ++r) {
      const unsigned size = kScanRanges[r][1] - kScanRanges[r][0] + 1;
      if (left < size) {
        did = kScanRanges[r][0] + left;
        break;
      }
      left -= size;
    }
    const uint8_t request[3] = {0x22, static_cast<uint8_t>(did >> 8), static_cast<uint8_t>(did & 0xFF)};
    static uint8_t answer[NBT_DIAG_WIRE_REPLY_MAX];  // this thread's only
    size_t n = 0;
    const Diag::Status s = dreq(static_cast<uint8_t>(ecu), request, sizeof(request), answer,
                                         sizeof(answer), &n, 400);
    if (s == Diag::kCancelled || s == Diag::kNoChannel) return;  // closing: asked again next time
    if (s == Diag::kOk && n >= 3 && answer[0] == 0x62) {
      char what[24];
      snprintf(what, sizeof(what), "scan %02X.%04X", ecu, did);
      log_bytes(what, answer + 3, n - 3);
      ++scan_hits_;
    }
    if (s == Diag::kOk) {
      scan_silent_ = 0;
    } else if (++scan_silent_ >= 25) {
      nbt::app::log_info("scan %02X: stopped at %04X, no answer (status %d)", ecu, did,
                         static_cast<int>(s));
      scan_done_ = true;
      scan_percent_ = -1;
      return;  // not kept as done: asked again, it goes on from here
    }
    ++scan_asked_;
    if (scan_asked_ % 1024 == 0) {
      scan_save();
      nbt::app::log_info("scan %02X: %u of %u asked, %u answers, %u s", ecu, scan_asked_,
                         scan_total(), scan_hits_,
                         static_cast<unsigned>((nbt::app::monotonic_ms() - scan_began_) / 1000));
    }
    if (scan_asked_ >= scan_total()) {
      nbt::app::log_info("scan %02X: done, %u answers of %u", ecu, scan_hits_, scan_asked_);
      scan_done_ = true;
      scan_percent_ = -1;
      scan_save();
      return;
    }
  }
  scan_percent_ = static_cast<int>(scan_asked_ * 100 / scan_total());
}

// --- The tyres, from the DSC ---

namespace {
const uint8_t kDsc = 0x29;
const uint16_t kTyreFirst = 0xDC98;  // .. DC9B: a wheel sensor each
}  // namespace

/* A sensor's record (29 bytes), as an F87 gave it parked and on a drive:
 *   0-3   the sensor's number
 *   4     the wheel
 *   5-6   the pressure above the air's, mbar, low byte first, in steps of 25
 *   7     the air's temperature in the tyre, degrees
 *         (6300 and 127 while the sensor sleeps: a parked car)
 *   8-9   the pressure kept at the last reset, and 15 its temperature
 *   10    counts the sensor's messages (one every ten seconds or so, rolling)
 * iDrive's own screen shows the first, cut to a tenth of a bar. */
void DiagSource::tyres_step() {
  using nbt::app::Diag;
  if (!tyres_on_) {
    tyres_read_ = 0;
    return;
  }
  if (tyres_wait_) {  // nothing answered: seldom
    --tyres_wait_;
    return;
  }
  int got = 0;
  Diag::Status last = Diag::kOk;
  uint8_t last_nrc = 0;
  for (unsigned w = 0; w < 4 && !stop_; ++w) {
    uint8_t d[64];
    size_t n = 0;
    uint8_t nrc = 0;
    const Diag::Status s =
        dread(kDsc, static_cast<uint16_t>(kTyreFirst + w), d, sizeof(d), &n, &nrc);
    if (s == Diag::kCancelled || s == Diag::kNoChannel) return;
    if (s != Diag::kOk || n < 16) {
      last = s;
      last_nrc = nrc;
      continue;
    }
    const unsigned live = static_cast<unsigned>(d[5]) | static_cast<unsigned>(d[6]) << 8;
    const int live_temp = d[7];
    const unsigned kept = static_cast<unsigned>(d[8]) | static_cast<unsigned>(d[9]) << 8;
    const bool awake = live >= 300 && live <= 6000 && live_temp < 127;
    if (awake) {
      tyre_live_mbar_[w] = live;
      tyre_live_temp_[w] = live_temp;
    }
    const uint64_t now = nbt::app::monotonic_ms();
    const Channel bar = static_cast<Channel>(kTyreFL + w), deg = static_cast<Channel>(kTyreTempFL + w);
    if (tyre_live_mbar_[w]) {
      // Heard on this drive: that reading, also once the car stands again.
      store_->set(bar, static_cast<float>(tyre_live_mbar_[w]) / 1000.0f, now);
      store_->set(deg, static_cast<float>(tyre_live_temp_[w]), now);
    } else if (kept >= 300 && kept <= 6000) {
      store_->set(bar, static_cast<float>(kept) / 1000.0f, now);
      store_->set(deg, kTyreNoTemp, now);
    } else {
      continue;  // a wheel without a sensor: nothing shown
    }
    ++got;
    /* The record itself: the first, then as the tyre warms or loses air. */
    const unsigned mbar = awake ? live : 0;
    const int temp = awake ? live_temp : 0;
    const unsigned moved = mbar > tyre_last_mbar_[w] ? mbar - tyre_last_mbar_[w] : tyre_last_mbar_[w] - mbar;
    const int warmed = temp > tyre_last_temp_[w] ? temp - tyre_last_temp_[w] : tyre_last_temp_[w] - temp;
    if (tyre_logged_[w] < 60 && (tyre_logged_[w] == 0 || moved >= 50 || warmed >= 3)) {
      ++tyre_logged_[w];
      tyre_last_mbar_[w] = mbar;
      tyre_last_temp_[w] = temp;
      char what[64];
      if (awake) {
        snprintf(what, sizeof(what), "tyres 29.%04X (%u.%03u bar, %d C)", kTyreFirst + w, live / 1000,
                 live % 1000, live_temp);
      } else {
        snprintf(what, sizeof(what), "tyres 29.%04X (asleep, kept %u.%03u bar)", kTyreFirst + w,
                 kept / 1000, kept % 1000);
      }
      log_bytes(what, d, n < 32 ? n : 32);
    }
  }
  if (stop_) return;
  tyres_read_ = got;
  if (got) {
    tyres_fails_ = 0;
  } else if (++tyres_fails_ >= 3) {
    if (tyres_fails_ == 3) {
      nbt::app::log_info("tyres 29.DC98: no value (status %d, nrc %02x)", static_cast<int>(last),
                         last_nrc);
    }
    tyres_wait_ = 20;
  }
}

// --- Values on trial ---

namespace {
const char* const kProbeNames[kProbes] = {"oil 12.586F", "boost 12.4205-4201", "rpm obd 0C",
                                          "pedal 12.480B", "steering 30.DB57", "lambda 12.5889",
                                          "timing 12.4A49", "rail obd 23"};
unsigned be16(const uint8_t* d) { return static_cast<unsigned>(d[0]) << 8 | d[1]; }
int sbe16(const uint8_t* d) {
  const int raw = static_cast<int>(be16(d));
  return raw >= 32768 ? raw - 65536 : raw;
}
}  // namespace

void DiagSource::probes(ProbeResult out[kProbes]) const {
  pthread_mutex_lock(&probe_mu_);
  memcpy(out, probe_, sizeof(probe_));
  pthread_mutex_unlock(&probe_mu_);
}

TyreWatch DiagSource::tyre_watch() const {
  pthread_mutex_lock(&probe_mu_);
  const TyreWatch w = watch_;
  pthread_mutex_unlock(&probe_mu_);
  return w;
}

/* A result for the page; and for the log, with the answer as it came, each
 * time the state changes (a value: the first one). */
void DiagSource::probe_set(Probe p, ProbeState state, float value, uint8_t nrc, size_t len,
                           const uint8_t* raw) {
  pthread_mutex_lock(&probe_mu_);
  probe_[p].state = state;
  probe_[p].value = value;
  probe_[p].nrc = nrc;
  probe_[p].len = static_cast<uint8_t>(len > 255 ? 255 : len);
  pthread_mutex_unlock(&probe_mu_);
  probe_silent_[p] = state == kProbeSilent ? probe_silent_[p] + 1 : 0;
  if (probe_logged_[p] == state) return;
  probe_logged_[p] = state;
  if (++probe_lines_[p] > 6) return;  // enough to know it by
  char what[64];
  switch (state) {
    case kProbeValue:
      snprintf(what, sizeof(what), "engine %s = %.2f, from", kProbeNames[p], static_cast<double>(value));
      log_bytes(what, raw, len < 48 ? len : 48);
      break;
    case kProbeOdd:
      snprintf(what, sizeof(what), "engine %s: not understood,", kProbeNames[p]);
      log_bytes(what, raw, len < 48 ? len : 48);
      break;
    case kProbeRefused:
      nbt::app::log_info("engine %s: refused, nrc %02x", kProbeNames[p], nrc);
      break;
    default:
      nbt::app::log_info("engine %s: no answer", kProbeNames[p]);
      break;
  }
}

/* 22 <did> with a short wait: the data, or why there is none. */
ProbeState DiagSource::ask(uint8_t ecu, uint16_t did, uint8_t* out, size_t capacity, size_t* size,
                           uint8_t* nrc) {
  using nbt::app::Diag;
  const uint8_t request[3] = {0x22, static_cast<uint8_t>(did >> 8), static_cast<uint8_t>(did & 0xFF)};
  uint8_t answer[96];
  size_t n = 0;
  *size = 0;
  *nrc = 0;
  const Diag::Status s = dreq(ecu, request, sizeof(request), answer, sizeof(answer), &n, 500);
  if (s != Diag::kOk || n < 3) return kProbeSilent;
  if (answer[0] == 0x7F) {
    *nrc = answer[2];
    return kProbeRefused;
  }
  if (answer[0] != 0x62 || answer[1] != request[1] || answer[2] != request[2]) return kProbeSilent;
  n -= 3;
  if (n > capacity) n = capacity;
  memcpy(out, answer + 3, n);
  *size = n;
  return kProbeValue;
}

/* The brake pressure: 22 DBE5 of the DSC, its first two bytes, signed, high
 * byte first, in tenths of a bar (on a standing car: 0 to 2 with the foot
 * off, 45 to 97 on a light foot, 180 to 905 on a firm one; a few below 0 as
 * it lets go). */
void DiagSource::brake_step() {
  uint8_t d[16];
  size_t n = 0;
  uint8_t nrc = 0;
  if (ask(0x29, 0xDBE5, d, sizeof(d), &n, &nrc) != kProbeValue || n < 2) return;
  float bar = static_cast<float>(sbe16(d)) / 10.0f;
  if (bar < 0) bar = 0;
  store_->set(kBrakeBar, bar, nbt::app::monotonic_ms());
  if (bar >= 30 && brake_lines_ < 20) {  // some hard ones, to check the scale by
    ++brake_lines_;
    log_bytes("brake 29.DBE5", d, n);
  }
}

/* The four wheels' speeds: 22 DBE4 of the DSC, 19 bytes; five numbers of two
 * bytes, high byte first, the four wheels then the car's own. Hundredths of a
 * km/h (the fifth: 3600 at 37 km/h on the dial, 5900 at 61). The rear wheels
 * read some 2 to 3 % below the front ones on this car's tyres: the page
 * sets each against the car's speed once it has learnt its own measure. */
void DiagSource::wheels_step() {
  uint8_t d[32];
  size_t n = 0;
  uint8_t nrc = 0;
  if (ask(0x29, 0xDBE4, d, sizeof(d), &n, &nrc) != kProbeValue || n < 10) return;
  const uint64_t now = nbt::app::monotonic_ms();
  for (int w = 0; w < 4; ++w) {
    store_->set(static_cast<Channel>(kWheelFL + w), static_cast<float>(be16(d + 2 * w)) / 100.0f, now);
  }
  store_->set(kWheelRef, static_cast<float>(be16(d + 8)) / 100.0f, now);
  if (!wheels_line_ms_ || now - wheels_line_ms_ >= 20000) {
    wheels_line_ms_ = now;
    float speed = -1;
    store_->get(kSpeed, now, 3000, &speed);
    char what[48];
    snprintf(what, sizeof(what), "wheels 29.DBE4 (speed %.0f)", static_cast<double>(speed));
    log_bytes(what, d, n);
  }
}

/* One reading of each. The layouts are those of the cars they were found
 * on (see README): a value shown here is a candidate, not a fact. */
void DiagSource::probes_step() {
  if (!probes_on_) return;
  ++probe_cycle_;
  uint8_t d[64], e[16];
  size_t n = 0, m = 0;
  uint8_t nrc = 0;
  for (int i = 0; i < kProbes && !stop_ && probes_on_; ++i) {
    const Probe p = static_cast<Probe>(i);
    // One that stays silent is asked seldom: its wait is the cycle's.
    if (probe_silent_[p] >= 3 && probe_cycle_ % 20 != 0) continue;
    // The slow ones, in their turn: oil pressure about every second and a half, the rail every three.
    if (p == kProbeOilBar && probe_cycle_ % 3 != 1) continue;
    if (p == kProbeRail && probe_cycle_ % 6 != 2) continue;
    ProbeState s = kProbeSilent;
    switch (p) {
      case kProbeOilBar:
        s = ask(0x12, 0x586F, d, sizeof(d), &n, &nrc);
        if (s == kProbeValue) {
          const float bar = n >= 2 ? static_cast<float>(be16(d)) / 1000.0f : -1;
          probe_set(p, n == 2 && bar <= 12 ? kProbeValue : kProbeOdd, bar, 0, n, d);
          continue;
        }
        break;
      case kProbeBoost: {
        s = ask(0x12, 0x4205, d, sizeof(d), &n, &nrc);
        if (s != kProbeValue) break;
        // The air's own pressure hardly moves: asked now and then.
        if (boost_air_kpa_ <= 0 || probe_cycle_ % 40 == 0) {
          s = ask(0x12, 0x4201, e, sizeof(e), &m, &nrc);
          if (s != kProbeValue) break;
          if (m != 2) {
            probe_set(p, kProbeOdd, 0, 0, m, e);
            continue;
          }
          boost_air_kpa_ = static_cast<float>(be16(e)) / 256.0f;
        }
        if (n != 2) {
          probe_set(p, kProbeOdd, 0, 0, n, d);
          continue;
        }
        const float abs_kpa = static_cast<float>(be16(d)) / 128.0f;
        const unsigned air = static_cast<unsigned>(boost_air_kpa_ * 256.0f + 0.5f);
        d[2] = static_cast<uint8_t>(air >> 8);
        d[3] = static_cast<uint8_t>(air & 0xFF);
        const bool fine = boost_air_kpa_ > 60 && boost_air_kpa_ < 115 && abs_kpa > 10 && abs_kpa < 400;
        probe_set(p, fine ? kProbeValue : kProbeOdd, (abs_kpa - boost_air_kpa_) / 100.0f, 0, 4, d);
        continue;
      }
      case kProbeRpm:
        if (obd(0x0C, d, sizeof(d), &n) && n >= 2) {
          probe_set(p, kProbeValue, static_cast<float>(be16(d)) / 4.0f, 0, 2, d);
          continue;
        }
        break;
      case kProbePedal:
        // 0 with the foot off, 65535 taken as the floor (to be confirmed).
        s = ask(0x12, 0x480B, d, sizeof(d), &n, &nrc);
        if (s == kProbeValue) {
          probe_set(p, n == 2 ? kProbeValue : kProbeOdd,
                    n >= 2 ? static_cast<float>(be16(d)) * 100.0f / 65535.0f : 0, 0, n, d);
          continue;
        }
        break;
      case kProbeSteering:
        s = ask(0x30, 0xDB57, d, sizeof(d), &n, &nrc);
        if (s == kProbeValue) {
          if (n != 7) {
            probe_set(p, kProbeOdd, 0, 0, n, d);
            continue;
          }
          const uint32_t raw = static_cast<uint32_t>(d[0]) << 24 | static_cast<uint32_t>(d[1]) << 16 |
                               static_cast<uint32_t>(d[2]) << 8 | d[3];
          const double angle = raw & 0x80000000u ? static_cast<double>(raw) - 4294967296.0
                                                 : static_cast<double>(raw);
          // Hundredths of a degree of the wheel; byte 6 is 3 with a sensor that knows where it is.
          const bool fine = angle >= -90000 && angle <= 90000 && d[6] == 3;
          probe_set(p, fine ? kProbeValue : kProbeOdd, static_cast<float>(-angle / 100.0), 0, n, d);
          continue;
        }
        break;
      case kProbeLambda:
        // 4096 is 1.00; far above it with the fuel cut on the overrun.
        s = ask(0x12, 0x5889, d, sizeof(d), &n, &nrc);
        if (s == kProbeValue) {
          const float lambda = n >= 2 ? static_cast<float>(be16(d)) / 4096.0f : 0;
          probe_set(p, n == 2 && lambda > 0.4f ? kProbeValue : kProbeOdd, lambda, 0, n, d);
          continue;
        }
        break;
      case kProbeTiming:
        s = ask(0x12, 0x4A49, d, sizeof(d), &n, &nrc);
        if (s == kProbeValue) {
          const bool fine = n == 2 && be16(d) != 0xFFFF;
          probe_set(p, fine ? kProbeValue : kProbeOdd, n >= 2 ? static_cast<float>(sbe16(d)) / 10.0f : 0,
                    0, n, d);
          continue;
        }
        break;
      case kProbeRail:
        if (obd(0x23, d, sizeof(d), &n) && n >= 2) {
          probe_set(p, kProbeValue, static_cast<float>(be16(d)) / 10.0f, 0, 2, d);
          continue;
        }
        break;
      default:
        break;
    }
    if (stop_) return;
    probe_set(p, s == kProbeRefused ? kProbeRefused : kProbeSilent, 0, nrc, 0, d);
  }
  /* What the page shows, now and then, to set beside another reading. */
  if (!stop_) brake_step();
  const uint64_t line_now = nbt::app::monotonic_ms();
  if (!stop_ && (!probe_line_ms_ || line_now - probe_line_ms_ >= 20000)) {
    probe_line_ms_ = line_now;
    ProbeResult r[kProbes];
    probes(r);
    char line[256];
    size_t at = 0;
    for (int i = 0; i < kProbes && at < sizeof(line) - 12; ++i) {
      if (r[i].state == kProbeValue) {
        at += static_cast<size_t>(snprintf(line + at, sizeof(line) - at, " %.2f", static_cast<double>(r[i].value)));
      } else {
        at += static_cast<size_t>(snprintf(line + at, sizeof(line) - at, " -"));
      }
    }
    nbt::app::log_info("engine (oil boost rpm pedal steer lambda timing rail):%s", line);
  }
}

/* The gearbox oil. A double-clutch gearbox (GS7D36SG) gives a block of 38
 * bytes at 22 DE31 with the temperature in degrees, signed, at 20-21 (seen
 * to rise from 20 to 43 on a cold drive); an automatic one, 22 DA12 less 48. */
void DiagSource::gearbox_step(uint64_t now, bool* any) {
  uint8_t d[64];
  size_t n = 0;
  uint8_t nrc = 0;
  if (gearbox_mode_ == 3) return;
  const uint16_t did = gearbox_mode_ == 2 ? 0xDA12 : 0xDE31;
  const ProbeState s = ask(0x18, did, d, sizeof(d), &n, &nrc);
  double value = -1000;
  if (s == kProbeValue && did == 0xDE31 && n == 38) value = sbe16(d + 20);
  if (s == kProbeValue && did == 0xDA12 && n >= 2) value = static_cast<double>(be16(d)) - 48.0;
  if (value > -48 && value < 180) {
    if (!gearbox_said_) {
      nbt::app::log_info("gearbox 22 %04X: %.0f C", did, value);
      gearbox_said_ = true;
    }
    if (gearbox_mode_ == 0) gearbox_mode_ = 1;
    gearbox_fails_ = 0;
    store_->set(kGearbox, static_cast<float>(value), now);
    *any = true;
    return;
  }
  if (++gearbox_fails_ < 5) return;
  nbt::app::log_info("gearbox 22 %04X: no value (state %d, nrc %02x, %u bytes)", did,
                     static_cast<int>(s), nrc, static_cast<unsigned>(n));
  gearbox_fails_ = 0;
  // The other layout, then none. One that answered once is asked on.
  if (gearbox_mode_ == 0) {
    gearbox_mode_ = 2;
  } else if (gearbox_mode_ == 2) {
    gearbox_mode_ = 3;
  }
}

void DiagSource::run() {
  using nbt::app::Diag;
  unsigned cycle = 0, misses = 0;
  while (!stop_) {
    {  // the exhaust flap, asked for on its page
      const int mode = flap_want_;
      if (mode >= 0) {
        flap_want_ = -1;
        flap_run(mode);
        continue;
      }
    }
    {  // the lamps, asked for on their page: before the readings
      const int pattern = lights_want_;
      if (pattern >= 0) {
        lights_want_ = -1;
        lights_run(pattern);
        continue;
      }
    }
    const uint64_t now = nbt::app::monotonic_ms();
    uint8_t d[8];
    size_t n = 0;
    bool any = false;

    /* The engine page shown: its quick values at every turn, without a
     * pause, and the rest every sixth turn (about every three seconds). */
    const bool fast = (probes_on_ || wheels_on_) && scan_percent_ < 0;
    if (!fast || cycle % 6 == 0) {
      // Intake air: every cycle.
      if (obd(0x0F, d, sizeof(d), &n) && n >= 1) {
        store_->set(kIntake, static_cast<float>(d[0]) - 40.0f, now);
        any = true;
      }
      if (stop_) continue;
      // The control module's voltage: every other cycle.
      if (cycle % 2 == 0 && obd(0x42, d, sizeof(d), &n) && n >= 2) {
        store_->set(kVoltage, static_cast<float>((d[0] << 8) | d[1]) / 1000.0f, now);
        any = true;
      }
      if (stop_) continue;
      // Oil and coolant when iDrive's own values are silent.
      float unused = 0;
      if (!store_->get(kOil, now, 5000, &unused) && obd(0x5C, d, sizeof(d), &n) && n >= 1) {
        store_->set(kOil, static_cast<float>(d[0]) - 40.0f, now);
        any = true;
      }
      if (!store_->get(kCoolant, now, 5000, &unused) && obd(0x05, d, sizeof(d), &n) && n >= 1) {
        store_->set(kCoolant, static_cast<float>(d[0]) - 40.0f, now);
        any = true;
      }
      if (stop_) continue;
      if (fast || cycle % 2 == 1) gearbox_step(now, &any);

      if (any) {
        misses = 0;
        state_ = 1;
      } else if (++misses >= 3) {
        state_ = 2;
      }
    }
    if (stop_) break;
    // The tyres: every other cycle (their sensors speak less often than that).
    if (!stop_ && (fast ? cycle % 8 == 4 : cycle % 2 == 0)) tyres_step();
    if (!stop_) probes_step();
    if (!stop_ && wheels_on_) {
      wheels_step();
      ++probe_cycle_;
      if (!stop_) brake_step();
    }
    ++cycle;
    if (!stop_) scan_step();
    // About one cycle a second; slower while nothing answers; none while searching.
    const unsigned pause_ms = scan_percent_ >= 0 ? 0 : misses >= 3 ? 3000 : fast ? 0 : 700;
    if (fast && !stop_) {  // a breath, so that answers that come at once do not make it spin
      struct timespec ts = {0, 10 * 1000 * 1000};
      nanosleep(&ts, NULL);
    }
    for (unsigned waited = 0; waited < pause_ms && !stop_ && lights_want_ < 0 && flap_want_ < 0; waited += 50) {
      struct timespec ts = {0, 50 * 1000 * 1000};
      nanosleep(&ts, NULL);
    }
  }
}

// --- Tyre pressure messages ---

namespace {
/* The Vehicle FBlock's tyre functions (the manager's docs/most-functions.tsv). */
const uint16_t kTyreFunctions[8] = {0xC01, 0xC02, 0xC09, 0xC18, 0xCFA, 0xCFD, 0xCFE, 0};
}  // namespace

TyreListener::TyreListener() : fd_(-1), count_(0) {
  memset(logged_, 0, sizeof(logged_));
  memset(last_len_, 0, sizeof(last_len_));
  memset(last_, 0, sizeof(last_));
}

void TyreListener::init() {
  const char* text = getenv("NBT_MOST_FD");
  if (!text || !*text) return;
  const int fd = atoi(text);
  if (fd < 3) return;
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return;
  fd_ = fd;
  nbt::app::log_info("tyres: listening to iDrive's own messages");
}

void TyreListener::poll(Store* store, bool fill) {
  if (fd_ < 0) return;
  static uint8_t record[NBT_MOST_WIRE_RECORD_MAX];
  for (int i = 0; i < 64; ++i) {
    const ssize_t n = recv(fd_, record, sizeof(record), 0);
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        close(fd_);
        fd_ = -1;
      }
      return;
    }
    if (n == 0) return;
    if (nbt_most_wire_type(record, static_cast<size_t>(n)) != NBT_MOST_WIRE_MESSAGE) continue;
    nbt_most_wire_message m;
    if (nbt_most_wire_decode_message(record, static_cast<size_t>(n), &m) != 0) continue;
    if (m.fblock != 0x05) continue;
    int slot = -1;
    for (int k = 0; k < 7; ++k) {
      if (kTyreFunctions[k] == m.fkt) slot = k;
    }
    if (slot < 0) continue;
    ++count_;
    /* C02: four pressures in tenths of a bar; C09: four temperatures plus
     * 40; two bytes each, front left first (set against the DSC's on a drive). */
    if (fill && store && m.length >= 8 && (m.fkt == 0xC02 || m.fkt == 0xC09)) {
      const uint64_t now = nbt::app::monotonic_ms();
      for (int w = 0; w < 4; ++w) {
        const unsigned raw = static_cast<unsigned>(m.data[2 * w]) << 8 | m.data[2 * w + 1];
        if (m.fkt == 0xC02 && raw >= 3 && raw <= 60) {
          store->set(static_cast<Channel>(kTyreFL + w), static_cast<float>(raw) / 10.0f, now);
        } else if (m.fkt == 0xC09 && raw >= 1 && raw <= 190) {
          store->set(static_cast<Channel>(kTyreTempFL + w), static_cast<float>(raw) - 40.0f, now);
        }
      }
    }
    const size_t keep = m.length < sizeof(last_[0]) ? m.length : sizeof(last_[0]);
    if (keep == last_len_[slot] && !memcmp(last_[slot], m.data, keep)) continue;
    last_len_[slot] = keep;
    memcpy(last_[slot], m.data, keep);
    /* The status (C01) only counts up: a few lines of it; the others, a
     * drive's worth each. */
    if (logged_[slot] >= (slot == 0 ? 5u : 80u)) continue;
    ++logged_[slot];
    char hex[3 * 48 + 1];
    size_t at = 0;
    for (size_t b = 0; b < keep && b < 48; ++b) {
      at += static_cast<size_t>(snprintf(hex + at, sizeof(hex) - at, "%02x ", m.data[b]));
    }
    hex[at ? at - 1 : 0] = 0;
    nbt::app::log_info("tyres 05.%02X.%03X op %u len %u: %s", m.inst, m.fkt, m.op,
                       static_cast<unsigned>(m.length), hex);
  }
}

// --- Demo ---

namespace {

/* A closed curve of about 2.4 km: where the car is `s` metres into the lap. */
const double kDemoLength = 2400.0;
void demo_point(double s, double* x, double* y) {
  const double a = 2.0 * M_PI * s / kDemoLength;
  *x = 330.0 * cos(a) + 90.0 * cos(2 * a) + 40.0 * sin(3 * a);
  *y = 190.0 * sin(a) - 70.0 * sin(2 * a) + 25.0 * cos(3 * a);
}

}  // namespace

Demo::Demo() : start_ms_(0), last_fix_ms_(0), s_(0), last_ms_(0) {}

void Demo::poll(Store* store, uint64_t now_ms, Fix* fix, bool* new_fix) {
  if (!start_ms_) start_ms_ = last_ms_ = now_ms;
  const double t = static_cast<double>(now_ms - start_ms_) / 1000.0;
  const double dt = static_cast<double>(now_ms - last_ms_) / 1000.0;
  last_ms_ = now_ms;

  // Speed from the curve's bend: slow in the corners.
  double x0, y0, x1, y1, x2, y2;
  demo_point(s_ - 8, &x0, &y0);
  demo_point(s_, &x1, &y1);
  demo_point(s_ + 8, &x2, &y2);
  const double h0 = atan2(y1 - y0, x1 - x0), h1 = atan2(y2 - y1, x2 - x1);
  double bend = h1 - h0;
  while (bend > M_PI) bend -= 2 * M_PI;
  while (bend < -M_PI) bend += 2 * M_PI;
  /* `s` is the curve's parameter, not its length: `stretch` real metres a metre of it. */
  double stretch = sqrt((x2 - x0) * (x2 - x0) + (y2 - y0) * (y2 - y0)) / 16.0;
  if (stretch < 0.05) stretch = 0.05;
  const double curvature = bend / (8.0 * stretch);  // 1/m
  double v = 58.0;                                  // m/s on the straights
  if (fabs(curvature) > 1e-4) {
    const double corner = sqrt(1.25 * 9.81 / fabs(curvature));
    if (corner < v) v = corner;
  }
  if (v < 14) v = 14;
  s_ += v * dt / stretch;
  while (s_ >= kDemoLength) s_ -= kDemoLength;

  store->set(kSpeed, static_cast<float>(v * 3.6), now_ms);
  double demo_lat = v * v * curvature / 9.81;
  if (demo_lat > 1.3) demo_lat = 1.3;
  if (demo_lat < -1.3) demo_lat = -1.3;
  store->set(kAccLat, static_cast<float>(demo_lat), now_ms);
  store->set(kAccLong, static_cast<float>(0.35 * sin(t * 0.9)), now_ms);
  const double warm = t < 240 ? t / 240.0 : 1.0;
  store->set(kOil, static_cast<float>(88 + 34 * warm + 2 * sin(t / 7)), now_ms);
  store->set(kCoolant, static_cast<float>(86 + 16 * warm + sin(t / 5)), now_ms);
  store->set(kGearbox, static_cast<float>(70 + 28 * warm), now_ms);
  store->set(kIntake, static_cast<float>(34 + 22 * warm + 4 * sin(t / 3)), now_ms);
  store->set(kVoltage, static_cast<float>(14.1 + 0.1 * sin(t / 4)), now_ms);
  store->set(kFuel, static_cast<float>(38.0 - t * 0.012), now_ms);
  store->set(kAmbient, 17.5f, now_ms);
  store->set(kTyreFL, static_cast<float>(2.05 + 0.27 * warm), now_ms);
  store->set(kTyreFR, static_cast<float>(2.05 + 0.24 * warm), now_ms);
  store->set(kTyreRL, static_cast<float>(2.00 + 0.33 * warm), now_ms);
  store->set(kTyreRR, static_cast<float>(2.00 + 0.30 * warm), now_ms);
  for (int w = 0; w < 4; ++w) {
    store->set(static_cast<Channel>(kTyreTempFL + w), static_cast<float>(22 + (36 + 3 * (w % 2)) * warm), now_ms);
  }

  // What the driving page shows.
  const double push = 0.5 + 0.5 * sin(t * 0.9);
  store->set(kPedal, static_cast<float>(100 * push), now_ms);
  store->set(kBrake, push < 0.15 ? 1.0f : 0.0f, now_ms);
  store->set(kSteer, static_cast<float>(curvature * 2600.0), now_ms);
  store->set(kGear, static_cast<float>(v < 20 ? 6 : v < 32 ? 7 : v < 45 ? 8 : 9), now_ms);
  store->set(kRpm, static_cast<float>(2500 + 4700 * push), now_ms);
  store->set(kTorque, static_cast<float>(450 * push), now_ms);
  store->set(kFuelRate, static_cast<float>(8 + 30 * push), now_ms);
  store->set(kBrakeBar, push < 0.15 ? static_cast<float>(60 * (0.15 - push) / 0.15) : 0.0f, now_ms);
  store->set(kWheelRef, static_cast<float>(v * 3.6), now_ms);
  for (int w = 0; w < 4; ++w) {
    const double slip = w >= 2 && push > 0.9 ? 1.07 : 1.0;
    store->set(static_cast<Channel>(kWheelFL + w), static_cast<float>(v * 3.6 * slip * (w % 2 ? 1.01 : 0.99)), now_ms);
  }

  *new_fix = false;
  if (now_ms - last_fix_ms_ >= 200) {  // 5 positions a second
    last_fix_ms_ = now_ms;
    const double lat0 = 43.3640, lon0 = 6.3290;
    fix->lat = lat0 + y1 / 110540.0;
    fix->lon = lon0 + x1 / (111320.0 * cos(lat0 * M_PI / 180.0));
    fix->speed = static_cast<float>(v * 3.6);
    fix->t_ms = fix->seen_ms = now_ms;
    fix->valid = true;
    *new_fix = true;
  }
}

}  // namespace track
