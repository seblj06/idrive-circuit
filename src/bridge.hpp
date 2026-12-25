// SPDX-License-Identifier: MPL-2.0
/* The RaceChrono bridge: the head unit answers on the car's Wi-Fi as an
 * ELM327 OBD adapter would ("ELM327 Wi-Fi" in RaceChrono, Torque, ...), and
 * passes the readings asked for to the car's control units through NBT
 * Manager's diagnostics. Reads only: OBD mode 01 and UDS 22, to the units the
 * signed package names; anything else is answered NO DATA here.
 *
 * Elm is the adapter's side of the talk, without a socket (tests/unit);
 * ObdBridge the TCP server around it. */
#ifndef TRACK_BRIDGE_HPP
#define TRACK_BRIDGE_HPP

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

namespace track {

class DiagSource;
class Store;

/* A request to a control unit: the answer's bytes (positive or 7F), false
 * without one. */
typedef bool (*ElmAsk)(void* context, uint8_t ecu, const uint8_t* uds, size_t uds_size,
                       uint8_t* answer, size_t capacity, size_t* size);

class Elm {
 public:
  Elm(ElmAsk ask, void* context);
  void reset();
  /* A line the application sent (without its end); what the adapter says
   * back, prompt included, in `out`. Its length. */
  size_t line(const char* text, char* out, size_t capacity);
  void set_voltage(float volts) { volts_ = volts; }
  unsigned asked() const { return asked_; }
  unsigned answered() const { return answered_; }

 private:
  size_t command(const char* at, char* out, size_t capacity);
  size_t data(const uint8_t* bytes, size_t n, char* out, size_t capacity);
  size_t frames(const uint8_t* payload, size_t n, char* out, size_t capacity) const;
  size_t say(const char* text, char* out, size_t capacity) const;

  ElmAsk ask_;
  void* context_;
  bool echo_, feeds_, spaces_, headers_;
  uint8_t ecu_;       // where requests go
  bool ecu_by_cea_;   // set by AT CEA: AT SH leaves it
  float volts_;
  unsigned asked_, answered_;
  uint8_t no_pid_[32];  // mode 01 values the engine computer does not have
};

/* The other way into RaceChrono: its own "RaceChrono DIY" device over TCP/IP
 * (https://racechrono.com/article/2572). No questions: the head unit sends a
 * $RC3 line twenty times a second with what the application already knows
 * (the Store), so nothing more is asked of the car for it. A line has room
 * for the accelerations, the revs, one digital and fifteen analogue values;
 * the page has two sets, each on its own port:
 *   set 0: lateral and longitudinal g, rpm, gear, then steering angle, pedal,
 *          brake pressure, speed, the four pressures, the four tyre
 *          temperatures, oil, coolant, gearbox;
 *   set 1: brake contact, then intake, outside, fuel, voltage, the four
 *          wheels' speeds, the DSC's speed, torque, consumption, fuel rate.
 * A value the car has not given lately is left empty. */
size_t rc3_line(const Store& store, int set, unsigned count, uint64_t now_ms, char* out, size_t capacity);

class RcStream {
 public:
  RcStream(const Store* store, int set);
  ~RcStream();
  bool start(int port);
  void stop();
  bool running() const { return started_; }
  bool connected() const { return connected_; }
  unsigned sent() const { return sent_; }
  int port() const { return port_; }

 private:
  RcStream(const RcStream&);
  RcStream& operator=(const RcStream&);
  static void* thread_main(void* self);
  void run();

  const Store* store_;
  int set_;
  pthread_t thread_;
  bool started_;
  volatile bool stop_, connected_;
  volatile unsigned sent_;
  int listen_fd_, port_;
};

/* The answer to the application's own identifier 22 C1 00 (bridge.cpp). */
size_t circuit_frame(const Store& store, uint64_t now_ms, uint8_t* out, size_t capacity);

class ObdBridge {
 public:
  ObdBridge(DiagSource* diag, const Store* store);
  ~ObdBridge();
  bool start(int port);
  void stop();
  bool running() const { return started_; }
  bool connected() const { return connected_; }
  unsigned asked() const { return asked_; }
  unsigned answered() const { return answered_; }
  int port() const { return port_; }

 private:
  ObdBridge(const ObdBridge&);
  ObdBridge& operator=(const ObdBridge&);
  static void* thread_main(void* self);
  static bool ask(void* context, uint8_t ecu, const uint8_t* uds, size_t uds_size, uint8_t* answer,
                  size_t capacity, size_t* size);
  void run();
  void serve(int client);

  DiagSource* diag_;
  const Store* store_;
  pthread_t thread_;
  bool started_;
  volatile bool stop_, connected_;
  volatile unsigned asked_, answered_;
  int listen_fd_, port_;
};

}  // namespace track

#endif
