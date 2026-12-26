// SPDX-License-Identifier: MPL-2.0
/* The values the screen shows, where they come from, and how fresh they are.
 * iDrive's car data is read on the main loop; the engine and gearbox
 * computers are asked on a thread of their own (their answers block). */
#ifndef TRACK_DATA_HPP
#define TRACK_DATA_HPP

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "nbt/app/car_data.hpp"
#include "nbt/app/diag.hpp"

namespace track {

enum Channel {
  kOil,      // degrees Celsius
  kCoolant,  // degrees Celsius
  kGearbox,  // degrees Celsius
  kIntake,   // degrees Celsius
  kVoltage,  // volts
  kFuel,     // litres
  kAmbient,  // degrees Celsius
  kAccLat,   // g
  kAccLong,  // g
  kSpeed,    // km/h
  kTyreFL,   // bar
  kTyreFR,
  kTyreRL,
  kTyreRR,
  kTyreTempFL,  // degrees Celsius, the air in the tyre
  kTyreTempFR,
  kTyreTempRL,
  kTyreTempRR,
  kBrake,  // the brake pedal, as the car tells it (driving.brakeContact)
  // As iDrive is told them (their units are read from a first drive's log):
  kRpm,          // engine.RPMSpeed
  kGear,         // driving.gear
  kPedal,        // driving.acceleratorPedal, position
  kSteer,        // driving.steeringWheel, angle
  kTorque,       // engine.torque
  kConsumption,  // engine.consumption
  // The wheels' own speeds, km/h, from the DSC (22 DBE4):
  kWheelFL,
  kWheelFR,
  kWheelRL,
  kWheelRR,
  kWheelRef,  // the car's own speed as the DSC has it, km/h
  kBrakeBar,  // the brake pressure, bar (DSC, 22 DBE5)
  kFuelRate,  // l/h, from the consumption counter
  kChannels
};

/* The engine page's values, asked only while it is shown. Their layouts come
 * from other cars' projects and were set against this car's answers on a
 * drive (README): boost at full load, the pedal's end and the steering's
 * side are still to be confirmed. */
enum Probe {
  kProbeOilBar,    // oil pressure, bar: 12, 22 586F
  kProbeBoost,     // boost, bar: 12, 22 4205 less 22 4201
  kProbeRpm,       // engine speed, rpm: OBD 0C
  kProbePedal,     // accelerator, percent: 12, 22 480B
  kProbeSteering,  // steering wheel, degrees: 30, 22 DB57
  kProbeLambda,    // lambda: 12, 22 5889
  kProbeTiming,    // ignition, degrees: 12, 22 4A49
  kProbeRail,      // rail pressure, bar: OBD 23
  kProbes
};

enum ProbeState {
  kProbeNotAsked,
  kProbeValue,    // answered and understood
  kProbeRefused,  // a negative answer: `nrc`
  kProbeSilent,   // no answer
  kProbeOdd       // an answer of another length or out of bounds: `len` bytes
};

struct ProbeResult {
  ProbeState state;
  float value;
  uint8_t nrc;
  uint8_t len;
};

/* How alive the tyres' records are. */
struct TyreWatch {
  unsigned reads;       // times the four were read
  unsigned changes;     // times a record came back different
  uint64_t changed_ms;  // when one last did; 0: never
};

struct Fix {
  double lat, lon;  // degrees
  float speed;      // km/h, negative when unknown
  uint64_t t_ms;    // when it was read
  uint64_t seen_ms; // when the car last had it (a standing car gives no new one)
  bool valid;
};

const float kTyreNoTemp = -1000.0f;

/* A Store's content, to hand to another process. */
struct StoreImage {
  float value[kChannels];
  uint64_t at[kChannels];
  bool has[kChannels];
};

class Store {
 public:
  Store();
  ~Store();
  void image(StoreImage* out) const;
  void load(const StoreImage& from);
  void set(Channel ch, float value, uint64_t now_ms);
  /* False when there is no value newer than `max_age_ms`. */
  bool get(Channel ch, uint64_t now_ms, unsigned max_age_ms, float* out) const;

 private:
  Store(const Store&);
  Store& operator=(const Store&);
  mutable pthread_mutex_t mu_;
  float value_[kChannels];
  uint64_t at_[kChannels];
  bool has_[kChannels];
};

/* "key": number anywhere in `json`. */
bool json_number(const char* json, const char* key, double* out);

/* iDrive's car data (capability car-data). */
class CarSource {
 public:
  CarSource();
  bool init();
  bool available() const { return ok_; }
  /* Reads what changed into `store`; true with a new position in `fix`. */
  bool poll(Store* store, uint64_t now_ms, Fix* fix);
  unsigned gps_count() const { return gps_count_; }

 private:
  nbt::app::CarData car_;
  bool ok_;
  uint64_t seq_[16];
  unsigned logged_[16];
  unsigned gps_count_;
  unsigned polls_;
  double fuel_count_;  // the counter at fuel_ms_
  uint64_t fuel_ms_, fuel_line_ms_;
};

/* The engine (0x12), gearbox (0x18) and DSC (0x29: the tyres) computers,
 * read-only, on a thread. */
/* The exterior lamps flashed while the car stands: the one thing this
 * application asks the car to do rather than to tell. */
enum LightState {
  kLightsIdle,       // nothing asked
  kLightsChecking,   // the lighting module and the speed being asked
  kLightsPlaying,
  kLightsDone,
  kLightsPartly,     // done, a lamp the car has not left out
  kLightsStopped,    // by the driver
  kLightsMoving,     // the car is not standing: nothing sent
  kLightsNoSpeed,    // its speed is not known: nothing sent
  kLightsUnknown,    // not the lighting module this was written for: nothing sent
  kLightsNotAllowed, // the permission is not granted
  kLightsNoSession,  // the module did not open its session
  kLightsNoLamp,     // it has none of the lamps asked
  kLightsFailed      // it did not confirm a flash
};
/* The exhaust flap, asked of the engine computer as a workshop's actuator
 * test asks it: left to the engine (auto), held open, held closed. */
enum FlapState {
  kFlapIdle,
  kFlapWorking,
  kFlapConfirmed,   // the engine computer took it: flap_mode() says which
  kFlapRefused,     // it answered no: flap_nrc() says why
  kFlapNoAnswer,
  kFlapMoving,      // the car is not standing: nothing sent
  kFlapNoSpeed,     // its speed is not known: nothing sent
  kFlapNotAllowed   // the permission is not granted
};
/* The edition. 0, the catalogue's (the default): this program only reads the
 * car. 1, the full one (make EDITION=full): the lamps, the safety car and the
 * exhaust flap of src/controls.cpp as well. */
#ifndef TRACK_CONTROLS
#define TRACK_CONTROLS 0
#endif
enum { kControls = TRACK_CONTROLS };

enum { kLampFog = 1, kLampHigh = 2, kLampPosition = 4, kLampReverse = 8, kLampTurn = 16,
       kLightPatterns = 7, kSafetyPattern = 5, kSafetyDirect = 6 };

class DiagSource {
 public:
  explicit DiagSource(Store* store);
  ~DiagSource();
  bool start();
  void stop();
  bool available() const { return started_; }
  /* 0: nothing yet, 1: answering, 2: no answer. */
  int state() const { return state_; }
  /* The search for a control unit's readable identifiers (read-only, while
   * the car stands): `ecu` 0x18 (gearbox) or 0x29 (DSC), 0 for none. Where
   * it got to is kept in `dir`, so it goes on at the next start. */
  void set_scan(uint8_t ecu, const char* dir);
  /* The tyres' pressures and temperatures from the DSC: 22 DC98..DC9B, a
   * wheel sensor each (front left, front right, rear left, rear right). A
   * tyre's temperature of kTyreNoTemp says its pressure is the one kept at
   * the last reset, its sensor asleep and not heard yet. */
  void set_tyres(bool on) { tyres_on_ = on; }
  /* Wheels with a value at the last reading. */
  int tyres_read() const { return tyres_read_; }
  /* A request of another thread's (the RaceChrono bridge), in its turn
   * among this one's own: the answer's bytes, positive or 7F negative; false
   * without one. */
  bool outside(uint8_t ecu, const uint8_t* uds, size_t uds_size, uint8_t* answer, size_t capacity,
               size_t* size);
  /* The values on trial, asked only while wanted (the test page shown). */
  void set_probes(bool on) { probes_on_ = on; }
  /* The wheels' speeds, asked only while wanted (the driving page shown). */
  void set_wheels(bool on) { wheels_on_ = on; }
  void probes(ProbeResult out[kProbes]) const;
  /* The lamps: a pattern (0..kLightPatterns-1) played once by this thread
   * between its readings; stopped at the next step. */
  void lights_start(int pattern) {
    if (!kControls) return;
    lights_cancel_ = false;
    lights_want_ = pattern;
  }
  /* The safety car's flashing is on (or about to be): it goes on whatever the
   * page and the speed, until stopped. */
  bool lights_safety() const {
    return lights_busy() && (lights_pattern_ == kSafetyPattern || lights_pattern_ == kSafetyDirect);
  }
  void lights_stop() { lights_want_ = -1; lights_cancel_ = true; }
  /* The exhaust flap: 0 auto, 1 open, 2 closed; sent once by this thread. */
  void flap_set(int mode) { if (kControls) flap_want_ = mode; }
  FlapState flap_state() const { return static_cast<FlapState>(flap_state_); }
  int flap_mode() const { return flap_mode_; }  // the last confirmed; -1: none yet
  unsigned flap_nrc() const { return flap_nrc_; }
  bool flap_busy() const { return flap_want_ >= 0 || flap_state_ == kFlapWorking; }
  LightState lights_state() const { return static_cast<LightState>(lights_state_); }
  unsigned lights_lit() const { return lights_lit_; }
  /* The scan: the lighting function being tried (0-31), or -1; and those the
   * module took, a bit each. */
  int lights_code() const { return lights_code_; }
  uint32_t lights_taken() const { return lights_taken_; }  // kLamp* lit now
  bool lights_busy() const { return lights_want_ >= 0 || lights_state_ == kLightsChecking || lights_state_ == kLightsPlaying; }
  TyreWatch tyre_watch() const;
  /* Percent done while it runs, else -1. */
  int scan_progress() const { return scan_percent_; }

 private:
  DiagSource(const DiagSource&);
  DiagSource& operator=(const DiagSource&);
  static void* thread_main(void* self);
  void run();
  bool obd(uint8_t pid, uint8_t* data, size_t capacity, size_t* size);
  void scan_step();
  void tyres_step();
  void probes_step();
  void probe_set(Probe p, ProbeState state, float value, uint8_t nrc, size_t len,
                 const uint8_t* raw);
  ProbeState ask(uint8_t ecu, uint16_t did, uint8_t* out, size_t capacity, size_t* size,
                 uint8_t* nrc);

  Store* store_;
  nbt::app::Diag diag_;
  pthread_t thread_;
  bool started_;
  volatile bool stop_;
  volatile int state_;
  int obd_mode_;  // 0: not known, 1: 22 F4xx, 2: mode 01
  volatile int scan_ecu_;  // 0: none
  char scan_dir_[256];
  volatile int scan_percent_;
  bool scan_done_;
  unsigned scan_hits_, scan_silent_, scan_asked_;
  uint64_t scan_began_;
  void scan_save() const;
  volatile bool tyres_on_;
  volatile int tyres_read_;
  unsigned tyres_fails_, tyres_wait_;
  unsigned tyre_logged_[4];
  unsigned tyre_last_mbar_[4];
  int tyre_last_temp_[4];
  uint8_t tyre_record_[4][32];
  unsigned tyre_live_mbar_[4];  // the last heard; 0: none yet
  int tyre_live_temp_[4];
  int gearbox_mode_;  // 0: to find, 1: 22 DE31, 2: 22 DA12, 3: none
  unsigned gearbox_fails_;
  bool gearbox_said_;
  void gearbox_step(uint64_t now, bool* any);
  volatile bool probes_on_;
  mutable pthread_mutex_t probe_mu_;
  ProbeResult probe_[kProbes];
  ProbeState probe_logged_[kProbes];
  unsigned probe_silent_[kProbes];
  unsigned probe_lines_[kProbes];
  unsigned probe_cycle_;
  float boost_air_kpa_;  // the air's pressure, read now and then; 0: not yet
  uint64_t probe_line_ms_;
  void brake_step();
  unsigned brake_lines_;
  nbt::app::Diag::Status dread(uint8_t ecu, uint16_t did, uint8_t* out, size_t capacity, size_t* size,
                               uint8_t* nrc);
  nbt::app::Diag::Status dreq(uint8_t ecu, const uint8_t* uds, size_t uds_size, uint8_t* answer,
                              size_t capacity, size_t* size, unsigned timeout_ms = 0);
  pthread_mutex_t diag_mu_;
  volatile int outside_waiting_;
  void wheels_step();
  volatile bool wheels_on_;
  uint64_t wheels_line_ms_;
  TyreWatch watch_;
  volatile int lights_want_;  // a pattern to play, or -1
  volatile bool lights_cancel_;
  volatile int lights_state_;
  volatile unsigned lights_lit_;
  void lights_run(int pattern);
  volatile int lights_pattern_;
  volatile int lights_code_;
  volatile uint32_t lights_taken_;
  LightState lights_safety_direct();
  LightState lights_safety_car();
  volatile int flap_want_, flap_state_, flap_mode_;
  volatile unsigned flap_nrc_;
  void flap_run(int mode);
  LightState lights_show(int pattern);
};

/* The tyre pressure messages iDrive itself receives (capability most),
 * written to the log as they are: their layout is not known yet. */
class TyreListener {
 public:
  TyreListener();
  void init();
  /* `store` takes the pressures and temperatures iDrive is told (a tenth
   * of a bar, a degree) while `fill` says the DSC gives none. */
  void poll(Store* store, bool fill);
  unsigned count() const { return count_; }
  bool available() const { return fd_ >= 0; }

 private:
  int fd_;
  unsigned count_;
  unsigned logged_[8];  // lines written, a function
  uint8_t last_[8][64];
  size_t last_len_[8];
};

/* A drive around a made-up circuit, for the desktop and for a first look. */
class Demo {
 public:
  Demo();
  void poll(Store* store, uint64_t now_ms, Fix* fix, bool* new_fix);

 private:
  uint64_t start_ms_, last_fix_ms_;
  double s_;  // metres along the lap
  uint64_t last_ms_;
};

}  // namespace track

#endif
