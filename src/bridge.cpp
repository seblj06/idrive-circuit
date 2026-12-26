// SPDX-License-Identifier: MPL-2.0
#include "bridge.hpp"

#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#ifdef __QNX__
#include <sys/sockio.h>
#endif
#include <unistd.h>

#include "data.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/log.hpp"

namespace track {

namespace {

int hex(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

/* The units the package may read (release/package.args, bridge-diag). */
bool unit_allowed(uint8_t ecu) { return ecu == 0x12 || ecu == 0x18 || ecu == 0x29 || ecu == 0x30; }

/* The CAN identifier an answer would carry: 7E8 the engine, 7E9 the gearbox,
 * else BMW's 6xx. */
unsigned answer_id(uint8_t ecu) { return ecu == 0x12 ? 0x7E8u : ecu == 0x18 ? 0x7E9u : 0x600u + ecu; }

}  // namespace

Elm::Elm(ElmAsk ask, void* context) : ask_(ask), context_(context), volts_(0), asked_(0), answered_(0) {
  memset(no_pid_, 0, sizeof(no_pid_));
  reset();
}

void Elm::reset() {
  echo_ = true;
  feeds_ = false;
  spaces_ = true;
  headers_ = false;
  ecu_ = 0x12;
  ecu_by_cea_ = false;
}

/* "<text>\r\r>" (with line feeds when asked for). */
size_t Elm::say(const char* text, char* out, size_t capacity) const {
  const char* end = feeds_ ? "\r\n" : "\r";
  const int n = snprintf(out, capacity, "%s%s%s>", text, end, end);
  return n < 0 ? 0 : static_cast<size_t>(n) < capacity ? static_cast<size_t>(n) : capacity - 1;
}

size_t Elm::command(const char* at, char* out, size_t capacity) {
  char text[32];
  if (!strcmp(at, "Z") || !strcmp(at, "WS")) {
    reset();
    return say("\rELM327 v1.5", out, capacity);
  }
  if (!strcmp(at, "D")) {
    reset();
    return say("OK", out, capacity);
  }
  if (!strcmp(at, "I")) return say("ELM327 v1.5", out, capacity);
  if (!strcmp(at, "@1")) return say("OBDII to RS232 Interpreter", out, capacity);
  if (!strcmp(at, "DP")) return say("ISO 15765-4 (CAN 11/500)", out, capacity);
  if (!strcmp(at, "DPN")) return say("6", out, capacity);
  if (!strcmp(at, "RV")) {
    snprintf(text, sizeof(text), "%.1fV", static_cast<double>(volts_ > 5 ? volts_ : 12.0f));
    return say(text, out, capacity);
  }
  if ((at[0] == 'E' || at[0] == 'L' || at[0] == 'S' || at[0] == 'H') && (at[1] == '0' || at[1] == '1') &&
      !at[2]) {
    const bool on = at[1] == '1';
    if (at[0] == 'E') echo_ = on;
    if (at[0] == 'L') feeds_ = on;
    if (at[0] == 'S') spaces_ = on;
    if (at[0] == 'H') headers_ = on;
    return say("OK", out, capacity);
  }
  if (!strncmp(at, "SH", 2)) {
    /* Where requests go: 7DF/7E0 the engine, 7E1 the gearbox, 6xx BMW's
     * unit xx (6F1 is the tester itself: the unit then comes from AT CEA),
     * DA xx F1 the same in 29 bits. */
    const char* h = at + 2;
    const size_t n = strlen(h);
    unsigned v = 0;
    for (size_t i = 0; i < n; ++i) {
      if (hex(h[i]) < 0) return say("?", out, capacity);
      v = v << 4 | static_cast<unsigned>(hex(h[i]));
    }
    if (n == 3) {
      if (v == 0x7DF || v == 0x7E0) {
        if (!ecu_by_cea_) ecu_ = 0x12;
      } else if (v == 0x7E1) {
        if (!ecu_by_cea_) ecu_ = 0x18;
      } else if ((v & 0xF00) == 0x600 && v != 0x6F1) {
        ecu_ = static_cast<uint8_t>(v & 0xFF);
        ecu_by_cea_ = false;
      }
    } else if (n == 6 && (v >> 16) == 0xDA) {
      ecu_ = static_cast<uint8_t>(v >> 8 & 0xFF);
      ecu_by_cea_ = false;
    } else if (n != 3 && n != 6) {
      return say("?", out, capacity);
    }
    return say("OK", out, capacity);
  }
  if (!strncmp(at, "CEA", 3)) {
    if (!at[3]) {
      ecu_by_cea_ = false;
      ecu_ = 0x12;
    } else if (hex(at[3]) >= 0 && hex(at[4]) >= 0 && !at[5]) {
      ecu_ = static_cast<uint8_t>(hex(at[3]) << 4 | hex(at[4]));
      ecu_by_cea_ = true;
    } else {
      return say("?", out, capacity);
    }
    return say("OK", out, capacity);
  }
  /* Settings an application makes on a real adapter and that change nothing
   * here: the protocol, timings, filters, flow control. */
  static const char* const kAccepted[] = {"SP", "TP", "AT", "ST", "M",  "CAF", "AL", "NL", "FC", "CF",
                                          "CM", "CRA", "AR", "PB", "KW", "D0",  "D1", "V",  "CSM", "R",
                                          "BI", "IB",  "SW", "TA", "SR", "JE",  "JS", "PC"};
  for (size_t i = 0; i < sizeof(kAccepted) / sizeof(kAccepted[0]); ++i) {
    if (!strncmp(at, kAccepted[i], strlen(kAccepted[i]))) return say("OK", out, capacity);
  }
  return say("?", out, capacity);
}

/* An answer's bytes as the adapter prints CAN frames: one line when they fit
 * a frame (7 bytes), else the length and numbered lines; with the headers on,
 * the identifier and the frames' own first bytes. */
size_t Elm::frames(const uint8_t* payload, size_t n, char* out, size_t capacity) const {
  const char* gap = spaces_ ? " " : "";
  const char* end = feeds_ ? "\r\n" : "\r";
  size_t at = 0;
#define PUT(...)                                                                         \
  do {                                                                                   \
    if (at < capacity) {                                                                 \
      const int put_n = snprintf(out + at, capacity - at, __VA_ARGS__);                  \
      if (put_n > 0) at += static_cast<size_t>(put_n);                                   \
    }                                                                                    \
  } while (0)
  const unsigned id = answer_id(ecu_);
  if (n <= 7) {
    if (headers_) PUT("%03X%s%02X%s", id, gap, static_cast<unsigned>(n), gap);
    for (size_t i = 0; i < n; ++i) PUT("%02X%s", payload[i], gap);
    PUT("%s", end);
  } else {
    if (!headers_) PUT("%03X%s", static_cast<unsigned>(n), end);
    size_t i = 0;
    unsigned line = 0;
    while (i < n) {
      const size_t take = line == 0 ? 6 : 7;
      if (headers_) {
        if (line == 0) {
          PUT("%03X%s%02X%s%02X%s", id, gap, 0x10u | static_cast<unsigned>(n >> 8), gap,
              static_cast<unsigned>(n & 0xFF), gap);
        } else {
          PUT("%03X%s%02X%s", id, gap, 0x20u | (line & 0x0F), gap);
        }
      } else {
        PUT("%X:%s", line & 0x0F, gap);
      }
      for (size_t k = 0; k < take && i < n; ++k, ++i) PUT("%02X%s", payload[i], gap);
      PUT("%s", end);
      ++line;
    }
  }
  PUT("%s>", end);
#undef PUT
  return at < capacity ? at : capacity - 1;
}

size_t Elm::data(const uint8_t* bytes, size_t n, char* out, size_t capacity) {
  uint8_t answer[300], payload[300];
  size_t got = 0, size = 0;
  if (bytes[0] == 0x01 && n >= 2 && n <= 7) {
    /* The engine computer's standard values, one or several at once: each
     * asked on its own, the answers joined as one. */
    payload[size++] = 0x41;
    for (size_t i = 1; i < n; ++i) {
      const uint8_t pid = bytes[i];
      if (no_pid_[pid >> 3] & (1u << (pid & 7))) continue;
      const uint8_t request[2] = {0x01, pid};
      ++asked_;
      const bool ok = ask_(context_, 0x12, request, sizeof(request), answer, sizeof(answer), &got);
      if (ok && got >= 3 && answer[0] == 0x41 && answer[1] == pid && size + got - 1 <= sizeof(payload)) {
        memcpy(payload + size, answer + 1, got - 1);
        size += got - 1;
        ++answered_;
      } else if (ok && got >= 3 && answer[0] == 0x7F) {
        no_pid_[pid >> 3] |= static_cast<uint8_t>(1u << (pid & 7));  // it said no: not asked again
      }
    }
    if (size <= 1) return say("NO DATA", out, capacity);
    return frames(payload, size, out, capacity);
  }
  if (bytes[0] == 0x22 && n >= 3 && n <= 9 && n % 2 == 1 && unit_allowed(ecu_)) {
    ++asked_;
    if (!ask_(context_, ecu_, bytes, n, answer, sizeof(answer), &got) || got == 0) {
      return say("NO DATA", out, capacity);
    }
    ++answered_;
    return frames(answer, got, out, capacity);
  }
  return say("NO DATA", out, capacity);
}

size_t Elm::line(const char* text, char* out, size_t capacity) {
  // Upper case, without spaces.
  char s[80];
  size_t n = 0;
  for (const char* p = text; *p && n < sizeof(s) - 1; ++p) {
    char c = *p;
    if (c == ' ' || c == '\n' || c == '\t') continue;
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    s[n++] = c;
  }
  s[n] = 0;
  size_t at = 0;
  if (echo_) {
    const int e = snprintf(out, capacity, "%s\r", s);
    if (e > 0) at = static_cast<size_t>(e) < capacity ? static_cast<size_t>(e) : capacity - 1;
  }
  if (n == 0) return at + say("", out + at, capacity - at) ;
  if (s[0] == 'A' && s[1] == 'T') return at + command(s + 2, out + at, capacity - at);
  // A request in hexadecimal; an odd last figure is how many answers to wait for.
  if (n % 2 == 1) s[--n] = 0;
  uint8_t bytes[16];
  size_t count = 0;
  for (size_t i = 0; i + 1 < n + 1 && i < n; i += 2) {
    const int hi = hex(s[i]), lo = hex(s[i + 1]);
    if (hi < 0 || lo < 0 || count >= sizeof(bytes)) return at + say("?", out + at, capacity - at);
    bytes[count++] = static_cast<uint8_t>(hi << 4 | lo);
  }
  if (count == 0) return at + say("?", out + at, capacity - at);
  return at + data(bytes, count, out + at, capacity - at);
}

#ifndef ELM_ONLY  // the unit test takes the adapter alone

namespace {
/* Who may connect. NBT Manager lets these ports through its packet filter on
 * the interfaces the signed rules name and nowhere else (NBT_NET holds the
 * rules it opened: "tcp:35000@uap0+wfd0,..."). The sockets listen on every
 * address, as the phone's network gets its address after this starts, so
 * this looks again at each connection: it is kept only when it came in on
 * the address of one of those interfaces. Without NBT_NET (the desktop's
 * tests, where nothing is opened) only this machine itself may connect.
 * While none of those interfaces has an address this can read (the phone's
 * network is not up yet, or the car does not tell), there is nothing to
 * check against, so the connection is refused; the phone tries again and is
 * let in once an address is known. */
bool came_in_allowed(int client, const char* what) {
  struct sockaddr_in local;
  socklen_t len = sizeof(local);
  memset(&local, 0, sizeof(local));
  if (getsockname(client, reinterpret_cast<struct sockaddr*>(&local), &len) != 0 ||
      local.sin_family != AF_INET) {
    return false;
  }
  const char* rules = getenv("NBT_NET");
  if (!rules || !*rules) return (ntohl(local.sin_addr.s_addr) >> 24) == 127;
  const char* at = strchr(rules, '@');
  bool told = false;
  while (at && *at && *at != ',') {
    ++at;  // past '@' or '+'
    struct ifreq req;
    memset(&req, 0, sizeof(req));
    size_t n = 0;
    while (at[n] && at[n] != '+' && at[n] != ',' && n + 1 < sizeof(req.ifr_name)) {
      req.ifr_name[n] = at[n];
      ++n;
    }
    at += n;
    while (*at && *at != '+' && *at != ',') ++at;
    if (n == 0) continue;
    req.ifr_addr.sa_family = AF_INET;
    if (ioctl(client, SIOCGIFADDR, &req) != 0) continue;
    told = true;
    struct sockaddr_in theirs;
    memcpy(&theirs, &req.ifr_addr, sizeof(theirs));
    if (theirs.sin_addr.s_addr == local.sin_addr.s_addr) return true;
  }
  if (!told) {
    nbt::app::log_info("racechrono: %s: no address to check against yet, refused", what);
    return false;
  }
  nbt::app::log_info("racechrono: %s: not from the phone's network, refused", what);
  return false;
}
}  // namespace
// --- The server ---

ObdBridge::ObdBridge(DiagSource* diag, const Store* store)
    : diag_(diag), store_(store), started_(false), stop_(false), connected_(false), asked_(0),
      answered_(0), listen_fd_(-1), port_(0) {}

ObdBridge::~ObdBridge() { stop(); }

/* The application's own identifier: `22 C1 00` to the default unit is not
 * passed to the car. It is answered here, at once, with everything the
 * pages show, so that one question fills every channel of RaceChrono's
 * vehicle profile (custom OBD-II channels sharing a PID are fed by one
 * answer). After `62 C1 00`, signed 16-bit values, high byte first, each
 * multiplied as said; one the car has not given lately is 0.
 *   offset  0: 1234, to check the equations' offsets
 *           2 steering 0.1 deg       4 pedal 0.1 %         6 brake 0.1 bar
 *           8 speed 0.1 km/h        10 rpm                12 gear
 *          14 lateral 0.001 g       16 longitudinal 0.001 g
 *          18 20 22 24 tyre pressures FL FR RL RR, 0.01 bar
 *          26 28 30 32 tyre temperatures, 0.1 C
 *          34 oil  36 coolant  38 gearbox  40 intake  42 outside, 0.1 C
 *          44 fuel 0.1 l            46 battery 0.01 V
 *          48 50 52 54 wheel speeds, 56 the DSC's speed, 0.1 km/h
 *          58 torque Nm             60 kept empty          62 fuel rate 0.1 l/h
 *          64 brake contact 0/1 */
size_t circuit_frame(const Store& store, uint64_t now_ms, uint8_t* out, size_t capacity) {
  struct Field {
    int channel;
    unsigned max_age;
    float scale;
  };
  static const Field kFields[] = {
      {-1, 0, 0},
      {kSteer, 3000, 10}, {kPedal, 3000, 10}, {kBrakeBar, 2000, 10}, {kSpeed, 2000, 10}, {kRpm, 1500, 1},
      {kGear, 3000, 1}, {kAccLat, 1500, 1000}, {kAccLong, 1500, 1000},
      {kTyreFL, 60000, 100}, {kTyreFR, 60000, 100}, {kTyreRL, 60000, 100}, {kTyreRR, 60000, 100},
      {kTyreTempFL, 60000, 10}, {kTyreTempFR, 60000, 10}, {kTyreTempRL, 60000, 10}, {kTyreTempRR, 60000, 10},
      {kOil, 15000, 10}, {kCoolant, 15000, 10}, {kGearbox, 15000, 10}, {kIntake, 15000, 10},
      {kAmbient, 120000, 10}, {kFuel, 120000, 10}, {kVoltage, 30000, 100},
      {kWheelFL, 2000, 10}, {kWheelFR, 2000, 10}, {kWheelRL, 2000, 10}, {kWheelRR, 2000, 10},
      {kWheelRef, 2000, 10}, {kTorque, 3000, 1}, {-2, 0, 0}, {kFuelRate, 10000, 10},
      {kBrake, 3000, 1},
  };
  const size_t count = sizeof(kFields) / sizeof(kFields[0]);
  if (capacity < 3 + 2 * count) return 0;
  size_t n = 0;
  out[n++] = 0x62;
  out[n++] = 0xC1;
  out[n++] = 0x00;
  for (size_t i = 0; i < count; ++i) {
    float v = 0;
    long raw = 1234;
    if (kFields[i].channel != -1) {
      raw = 0;
      // (-2: a place kept empty. Below -500: the application's own "not known", as a sleeping tyre's temperature.)
      if (kFields[i].channel >= 0 && store.get(static_cast<Channel>(kFields[i].channel), now_ms, kFields[i].max_age, &v) && v > -500) {
        const float scaled = v * kFields[i].scale;
        raw = static_cast<long>(scaled < 0 ? scaled - 0.5f : scaled + 0.5f);
        if (raw > 32767) raw = 32767;
        if (raw < -32768) raw = -32768;
      }
    }
    out[n++] = static_cast<uint8_t>((raw >> 8) & 0xFF);
    out[n++] = static_cast<uint8_t>(raw & 0xFF);
  }
  return n;
}

bool ObdBridge::ask(void* context, uint8_t ecu, const uint8_t* uds, size_t uds_size, uint8_t* answer,
                    size_t capacity, size_t* size) {
  ObdBridge* self = static_cast<ObdBridge*>(context);
  if (ecu == 0x12 && uds_size == 3 && uds[0] == 0x22 && uds[1] == 0xC1 && uds[2] == 0x00) {
    *size = circuit_frame(*self->store_, nbt::app::monotonic_ms(), answer, capacity);
    return *size > 0;
  }
  return static_cast<ObdBridge*>(context)->diag_->outside(ecu, uds, uds_size, answer, capacity, size);
}

bool ObdBridge::start(int port) {
  if (started_) return true;
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    nbt::app::log_info("racechrono: no socket (errno %d)", errno);
    return false;
  }
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(static_cast<uint16_t>(port));
  if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 1) != 0) {
    nbt::app::log_info("racechrono: port %d not opened (errno %d)", port, errno);
    close(fd);
    return false;
  }
  listen_fd_ = fd;
  port_ = port;
  stop_ = false;
  if (pthread_create(&thread_, NULL, &ObdBridge::thread_main, this) != 0) {
    close(fd);
    listen_fd_ = -1;
    return false;
  }
  started_ = true;
  nbt::app::log_info("racechrono: waiting on port %d", port);
  return true;
}

void ObdBridge::stop() {
  if (!started_) return;
  stop_ = true;
  pthread_join(thread_, NULL);
  close(listen_fd_);
  listen_fd_ = -1;
  started_ = false;
  connected_ = false;
  nbt::app::log_info("racechrono: stopped, %u asked, %u answered", asked_, answered_);
}

void* ObdBridge::thread_main(void* self) {
  static_cast<ObdBridge*>(self)->run();
  return NULL;
}

void ObdBridge::run() {
  while (!stop_) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(listen_fd_, &set);
    struct timeval wait = {0, 300 * 1000};
    if (select(listen_fd_ + 1, &set, NULL, NULL, &wait) <= 0) continue;
    const int client = accept(listen_fd_, NULL, NULL);
    if (client < 0) continue;
    if (!came_in_allowed(client, "the adapter")) {
      close(client);
      continue;
    }
    nbt::app::log_info("racechrono: connected");
    connected_ = true;
    serve(client);
    connected_ = false;
    close(client);
    nbt::app::log_info("racechrono: gone, %u asked, %u answered", asked_, answered_);
  }
}

/* One application at a time: its lines in, the adapter's words out, until it
 * leaves or says nothing for two minutes. */
void ObdBridge::serve(int client) {
  Elm elm(&ObdBridge::ask, this);
  char line[96];
  size_t n = 0;
  uint64_t heard = nbt::app::monotonic_ms();
  const unsigned asked0 = asked_, answered0 = answered_;
  while (!stop_) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(client, &set);
    struct timeval wait = {0, 300 * 1000};
    const int ready = select(client + 1, &set, NULL, NULL, &wait);
    if (ready < 0 && errno != EINTR) return;
    if (ready <= 0) {
      if (nbt::app::monotonic_ms() - heard > 120000) return;
      continue;
    }
    char in[128];
    const ssize_t got = recv(client, in, sizeof(in), 0);
    if (got <= 0) return;
    heard = nbt::app::monotonic_ms();
    for (ssize_t i = 0; i < got && !stop_; ++i) {
      if (in[i] != '\r') {
        if (n < sizeof(line) - 1) line[n++] = in[i];
        continue;
      }
      line[n] = 0;
      n = 0;
      float volts = 0;
      if (store_->get(kVoltage, heard, 30000, &volts)) elm.set_voltage(volts);
      char out[1200];
      const size_t size = elm.line(line, out, sizeof(out));
      asked_ = asked0 + elm.asked();
      answered_ = answered0 + elm.answered();
      size_t sent = 0;
      while (sent < size) {
        const ssize_t w = send(client, out + sent, size - sent, 0);
        if (w <= 0) return;
        sent += static_cast<size_t>(w);
      }
    }
  }
}

/* --- The $RC3 stream --- */

namespace {

struct RcField {
  int channel;      // a Channel, or -1: empty
  unsigned max_age;  // ms
  const char* format;
};

// xacc, yacc, zacc, gyrox, gyroy, gyroz, rpm/d1, d2, a1..a15
const RcField kRcSets[2][23] = {
    {{kAccLat, 1500, "%.3f"}, {kAccLong, 1500, "%.3f"}, {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""},
     {kRpm, 1500, "%.0f"}, {kGear, 3000, "%.0f"},
     {kSteer, 3000, "%.1f"}, {kPedal, 3000, "%.1f"}, {kBrakeBar, 2000, "%.1f"}, {kSpeed, 2000, "%.1f"},
     {kTyreFL, 60000, "%.2f"}, {kTyreFR, 60000, "%.2f"}, {kTyreRL, 60000, "%.2f"}, {kTyreRR, 60000, "%.2f"},
     {kTyreTempFL, 60000, "%.0f"}, {kTyreTempFR, 60000, "%.0f"}, {kTyreTempRL, 60000, "%.0f"},
     {kTyreTempRR, 60000, "%.0f"},
     {kOil, 15000, "%.0f"}, {kCoolant, 15000, "%.0f"}, {kGearbox, 15000, "%.0f"}},
    {{-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""},
     {-1, 0, ""}, {kBrake, 3000, "%.0f"},
     {kIntake, 15000, "%.0f"}, {kAmbient, 120000, "%.1f"}, {kFuel, 120000, "%.1f"}, {kVoltage, 30000, "%.2f"},
     {kWheelFL, 2000, "%.2f"}, {kWheelFR, 2000, "%.2f"}, {kWheelRL, 2000, "%.2f"}, {kWheelRR, 2000, "%.2f"},
     {kWheelRef, 2000, "%.2f"}, {kTorque, 3000, "%.0f"}, {-1, 0, ""}, {kFuelRate, 10000, "%.1f"},
     {-1, 0, ""}, {-1, 0, ""}, {-1, 0, ""}},
};

}  // namespace

size_t rc3_line(const Store& store, int set, unsigned count, uint64_t now_ms, char* out, size_t capacity) {
  if (capacity < 320 || set < 0 || set > 1) return 0;
  size_t n = static_cast<size_t>(snprintf(out, capacity, "$RC3,,%u", count & 0xFFFFu));
  for (int i = 0; i < 23; ++i) {
    const RcField& f = kRcSets[set][i];
    out[n++] = ',';
    float v = 0;
    if (f.channel >= 0 && store.get(static_cast<Channel>(f.channel), now_ms, f.max_age, &v) && v > -500) {
      n += static_cast<size_t>(snprintf(out + n, capacity - n, f.format, static_cast<double>(v)));
    }
  }
  uint8_t sum = 0;
  for (size_t i = 1; i < n; ++i) sum ^= static_cast<uint8_t>(out[i]);
  n += static_cast<size_t>(snprintf(out + n, capacity - n, "*%02X\r\n", sum));
  return n;
}

RcStream::RcStream(const Store* store, int set)
    : store_(store), set_(set), thread_(), started_(false), stop_(false), connected_(false), sent_(0),
      listen_fd_(-1), port_(0) {}

RcStream::~RcStream() { stop(); }

bool RcStream::start(int port) {
  if (started_) return true;
  const int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return false;
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  struct sockaddr_in addr;
  memset(&addr, 0, sizeof(addr));
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_ANY);
  addr.sin_port = htons(static_cast<uint16_t>(port));
  if (bind(fd, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd, 1) != 0) {
    nbt::app::log_info("racechrono: stream %d: port %d not opened (errno %d)", set_ + 1, port, errno);
    close(fd);
    return false;
  }
  listen_fd_ = fd;
  port_ = port;
  stop_ = false;
  if (pthread_create(&thread_, NULL, &RcStream::thread_main, this) != 0) {
    close(fd);
    listen_fd_ = -1;
    return false;
  }
  started_ = true;
  nbt::app::log_info("racechrono: stream %d waiting on port %d", set_ + 1, port);
  return true;
}

void RcStream::stop() {
  if (!started_) return;
  stop_ = true;
  pthread_join(thread_, NULL);
  close(listen_fd_);
  listen_fd_ = -1;
  started_ = false;
  connected_ = false;
}

void* RcStream::thread_main(void* self) {
  static_cast<RcStream*>(self)->run();
  return NULL;
}

/* One application at a time: a line every 50 ms until it leaves. What it
 * sends is read and dropped. */
void RcStream::run() {
  while (!stop_) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(listen_fd_, &set);
    struct timeval wait = {0, 300 * 1000};
    if (select(listen_fd_ + 1, &set, NULL, NULL, &wait) <= 0) continue;
    const int client = accept(listen_fd_, NULL, NULL);
    if (client < 0) continue;
    if (!came_in_allowed(client, "a stream")) {
      close(client);
      continue;
    }
    nbt::app::log_info("racechrono: stream %d connected", set_ + 1);
    connected_ = true;
    unsigned count = 0;
    bool alive = true;
    while (alive && !stop_) {
      char line[400];
      const size_t size = rc3_line(*store_, set_, count++, nbt::app::monotonic_ms(), line, sizeof(line));
      size_t done = 0;
      while (done < size) {
#ifdef MSG_NOSIGNAL
        const ssize_t w = send(client, line + done, size - done, MSG_NOSIGNAL);
#else
        const ssize_t w = send(client, line + done, size - done, 0);
#endif
        if (w <= 0) {
          alive = false;
          break;
        }
        done += static_cast<size_t>(w);
      }
      ++sent_;
      FD_ZERO(&set);
      FD_SET(client, &set);
      struct timeval pause = {0, 50 * 1000};
      if (alive && select(client + 1, &set, NULL, NULL, &pause) > 0) {
        char in[64];
        if (recv(client, in, sizeof(in), 0) <= 0) alive = false;
      }
    }
    connected_ = false;
    close(client);
    nbt::app::log_info("racechrono: stream %d gone, %u lines sent", set_ + 1, sent_);
  }
}

#endif  // ELM_ONLY

}  // namespace track
