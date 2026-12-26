// SPDX-License-Identifier: MPL-2.0
/* Circuit: a track-day screen for NBT Manager, on the NBT App SDK. One page:
 * lap times from the car's position with the lap's outline learned on the
 * way, tyre pressures, oil, coolant, gearbox and intake temperatures, fuel,
 * battery, outside temperature and a g meter, with limits that turn a value
 * orange, then red.
 *
 * The knob turned goes through the pages: the circuit, the engine, driving,
 * the laps, the graphs of the last quarter of an hour, the RaceChrono bridge.
 * A finger on a tyre's pressure sets that wheel's target with the knob. The
 * knob pushed twice sets the start line where the car is; OPTION twice
 * forgets the session's laps; BACK held closes. Use it parked or let a
 * passenger do it: nothing here needs a hand while driving. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "data.hpp"
#include "lap.hpp"
#include "nbt/app/clock.hpp"
#include "nbt/app/lifecycle.hpp"
#include "nbt/app/log.hpp"
#include "nbt/ui/surface.hpp"
#include "nbt/ui/window.hpp"
#include "sprint.hpp"
#include "bridge.hpp"
#include "nbt/app/wifi.hpp"
#include "nbt/wifi_wire.h"
#include "link.hpp"
#include "ui.hpp"

namespace {

/* "2-3" (a setting's choice) is 2.3. */
float number(const char* text, float fallback) {
  if (!text || !*text) return fallback;
  char copy[16];
  snprintf(copy, sizeof(copy), "%s", text);
  for (char* c = copy; *c; ++c) {
    if (*c == '-') *c = '.';
  }
  char* end = NULL;
  const double value = strtod(copy, &end);
  return end == copy ? fallback : static_cast<float>(value);
}

struct Options {
  track::Limits limits;
  bool demo;
  uint8_t scan;  // the control unit to search, 0: none
  bool racechrono;  // the OBD bridge on the car's Wi-Fi
  bool tyres;    // the tyres read from the DSC
};

void apply_settings(const nbt::app::Lifecycle& lifecycle, Options* options) {
  const nbt::app::Settings& s = lifecycle.settings();
  nbt::app::log_set_debug(!strcmp(s.get("debug_log", "off"), "on"));
  options->limits.oil = number(s.get("oil_max", "130"), 130);
  options->limits.coolant = number(s.get("coolant_max", "110"), 110);
  options->limits.gearbox = number(s.get("gearbox_max", "110"), 110);
  options->limits.intake = number(s.get("intake_max", "60"), 60);
  options->limits.tyre_front = number(s.get("tyre_front", "2-3"), 2.3f);
  options->limits.tyre_rear = number(s.get("tyre_rear", "2-3"), 2.3f);
  options->limits.fuel_min = number(s.get("fuel_min", "15"), 15);
  options->limits.volt_min = number(s.get("volt_min", "12-0"), 12.0f);
  options->racechrono = !strcmp(s.get("racechrono", "off"), "on");
  const char* scan = s.get("scan", "off");
  options->scan = !strcmp(scan, "boite") ? 0x18 : !strcmp(scan, "pneus") ? 0x29 : 0;
  options->tyres = strcmp(s.get("tyres", "on"), "off") != 0;
  const char* demo_env = getenv("TRACK_DEMO");
  options->demo = !strcmp(s.get("source", "auto"), "demo") || (demo_env && *demo_env == '1');
}

/* What a lap asked of the car: for its line in the log. */
struct LapStats {
  float oil, coolant, gearbox, intake, lat, speed;
  void clear() { oil = coolant = gearbox = intake = lat = speed = -1000; }
  static void up(float* max, const track::Store& store, track::Channel ch, uint64_t now, bool abs) {
    float v = 0;
    if (!store.get(ch, now, 8000, &v)) return;
    if (abs && v < 0) v = -v;
    if (v > *max) *max = v;
  }
  void sample(const track::Store& store, uint64_t now) {
    up(&oil, store, track::kOil, now, false);
    up(&coolant, store, track::kCoolant, now, false);
    up(&gearbox, store, track::kGearbox, now, false);
    up(&intake, store, track::kIntake, now, false);
    up(&lat, store, track::kAccLat, now, true);
    up(&speed, store, track::kSpeed, now, false);
  }
};

/* "118" or "--". */
const char* shown(char* out, size_t size, float v, int decimals) {
  if (v <= -999) {
    snprintf(out, size, "--");
  } else {
    snprintf(out, size, "%.*f", decimals, static_cast<double>(v));
  }
  return out;
}

/* tour 12  1:03.199  huile 118  eau 104  boite --  adm 48  pneus 2.52/2.50/2.61/2.58
 * 36/35/41/40 C  carbu 31  G lat 1.21  vmax 171 */
void log_lap(const char* what, uint32_t ms, const LapStats& s, const track::Store& store,
             uint64_t now) {
  char a[6][12], tyres[64], temps[48], fuel[12];
  size_t at = 0, bt = 0;
  for (int w = 0; w < 4; ++w) {
    float v = 0;
    char one[12];
    at += static_cast<size_t>(snprintf(
        tyres + at, sizeof(tyres) - at, "%s%s", w ? "/" : "",
        shown(one, sizeof(one), store.get(static_cast<track::Channel>(track::kTyreFL + w), now, 30000, &v) ? v : -1000, 2)));
    bt += static_cast<size_t>(snprintf(
        temps + bt, sizeof(temps) - bt, "%s%s", w ? "/" : "",
        shown(one, sizeof(one), store.get(static_cast<track::Channel>(track::kTyreTempFL + w), now, 30000, &v) ? v : -1000.0f, 0)));
  }
  float f = 0;
  shown(fuel, sizeof(fuel), store.get(track::kFuel, now, 60000, &f) ? f : -1000, 0);
  nbt::app::log_info("%s  %u:%02u.%03u  huile %s  eau %s  boite %s  adm %s  pneus %s  %s C  carbu %s  G lat %s  vmax %s",
                     what, ms / 60000, ms / 1000 % 60, ms % 1000, shown(a[0], 12, s.oil, 0),
                     shown(a[1], 12, s.coolant, 0), shown(a[2], 12, s.gearbox, 0),
                     shown(a[3], 12, s.intake, 0), tyres, temps, fuel, shown(a[4], 12, s.lat, 2),
                     shown(a[5], 12, s.speed, 0));
}

/* Circuits known by where they are: a name for the map. Their start lines are
 * not known here: the line is set once on the spot and kept with the track. */
struct Venue {
  const char* name;
  double lat, lon;
};
const Venue kVenues[] = {
    {"CIRCUIT DU VAR", 43.34815, 6.33281},
    {"PAUL RICARD", 43.2506, 5.79167},
};

const char* venue_at(double lat, double lon) {
  for (size_t i = 0; i < sizeof(kVenues) / sizeof(kVenues[0]); ++i) {
    const double dy = (lat - kVenues[i].lat) * 111320.0;
    const double dx = (lon - kVenues[i].lon) * 111320.0 * 0.727;  // the cosine of 43 degrees
    if (dx * dx + dy * dy < 3500.0 * 3500.0) return kVenues[i].name;
  }
  return NULL;
}

/* The centre console's favourite keys (1-8), as they are pressed: kept until
 * the loop takes them. */
class Favourites : public nbt::ui::InputObserver {
 public:
  Favourites() : pressed_(0) {}
  virtual void on_controller(const nbt_controller_wire_state& state, const nbt::controller::Event& event) {
    (void)state;
    pressed_ |= event.pressed;
  }
  bool take(int key) {  // key 1-8
    const uint32_t bit = NBT_CONTROLLER_FAVOURITE(key - 1);
    if (!(pressed_ & bit)) return false;
    pressed_ &= ~bit;
    return true;
  }

 private:
  uint32_t pressed_;
};

/* A finger put on the screen (the SDK's tap: lifted where it went down),
 * kept until the loop takes it. */
class Taps {
 public:
  Taps() : pending_(false), x_(0), y_(0) {}
  void put(int x, int y) {
    pending_ = true;
    x_ = x;
    y_ = y;
  }
  bool take(int* x, int* y) {
    if (!pending_) return false;
    pending_ = false;
    *x = x_;
    *y = y_;
    return true;
  }

 private:
  bool pending_;
  int x_, y_;
};

/* Each wheel's target pressure, set on the screen: kept in the data folder,
 * before the settings' two (front, rear). */
bool load_targets(const char* dir, float out[4]) {
  char path[300];
  snprintf(path, sizeof(path), "%s/tyre_targets", dir);
  FILE* f = fopen(path, "r");
  if (!f) return false;
  float v[4];
  const int n = fscanf(f, "%f %f %f %f", &v[0], &v[1], &v[2], &v[3]);
  fclose(f);
  if (n != 4) return false;
  for (int i = 0; i < 4; ++i) {
    if (!(v[i] >= 1.0f && v[i] <= 4.0f)) return false;
  }
  memcpy(out, v, sizeof(v));
  return true;
}

void save_targets(const char* dir, const float v[4]) {
  char path[300], tmp[310];
  snprintf(path, sizeof(path), "%s/tyre_targets", dir);
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  FILE* f = fopen(tmp, "w");
  if (!f) return;
  fprintf(f, "%.2f %.2f %.2f %.2f\n", static_cast<double>(v[0]), static_cast<double>(v[1]),
          static_cast<double>(v[2]), static_cast<double>(v[3]));
  fclose(f);
  rename(tmp, path);
  nbt::app::log_info("tyre targets: %.2f %.2f %.2f %.2f", static_cast<double>(v[0]),
                     static_cast<double>(v[1]), static_cast<double>(v[2]), static_cast<double>(v[3]));
}

/* The frame as a picture (binary PPM), for the desktop: TRACK_SHOT=<file>. */
void write_shot(const nbt::ui::Frame& frame, const char* path) {
  FILE* f = fopen(path, "wb");
  if (!f) return;
  fprintf(f, "P6\n%u %u\n255\n", static_cast<unsigned>(frame.width),
          static_cast<unsigned>(frame.height));
  for (size_t y = 0; y < frame.height; ++y) {
    const unsigned char* row = frame.pixels + y * frame.stride;
    for (size_t x = 0; x < frame.width; ++x) {
      const unsigned char rgb[3] = {row[4 * x + 2], row[4 * x + 1], row[4 * x]};
      fwrite(rgb, 1, 3, f);
    }
  }
  fclose(f);
}

enum Confirm { kConfirmNone, kConfirmLine, kConfirmReset };

/* Where a finger was put, in the screen's own terms: what both processes
 * understand. */
track::Event where_is(const track::Screen& screen, int x, int y) {
  track::Event e;
  memset(&e, 0, sizeof(e));
  e.magic = track::Picture::kMagic;
  e.kind = track::Event::kTap;
  e.tab = screen.tab_at(x, y);
  e.flap_row = screen.flap_row_at(x, y);
  e.light_row = screen.light_row_at(x, y);
  e.wheel = screen.tyre_at(x, y);
  e.rev = screen.rev_tile_at(x, y) ? 1 : 0;
  return e;
}

/* The car's two networks, a line each ("" when down): an answer takes a moment. */
void ask_nets(nbt::app::Wifi* wifi, char net[2][96]) {
  static const char* const kNets[2] = {"Point d'acc\xC3\xA8s", "Wi-Fi Direct"};
  for (int i = 0; i < 2; ++i) {
    nbt_wifi_ap ap;
    memset(&ap, 0, sizeof(ap));
    net[i][0] = 0;
    if (wifi->ask(i == 0 ? NBT_WIFI_HOTSPOT : NBT_WIFI_DIRECT, &ap, 300) && ap.up) {
      snprintf(net[i], 96, "%s \xC2\xAB %.32s \xC2\xBB   IP %u.%u.%u.%u", kNets[i], ap.ssid[0] ? ap.ssid : "?",
               ap.ip[0], ap.ip[1], ap.ip[2], ap.ip[3]);
    }
    memset(&ap, 0, sizeof(ap));  // it held passphrases
  }
}

/* The screen process beside a service: it draws what the service sends and
 * sends it what the driver does. Returns 0 at its end, 1 when no service
 * answered within six seconds: the caller then runs alone, as without one. */
int run_viewer(nbt::app::Lifecycle& lifecycle, nbt::ui::Window& window, nbt::ui::Surface& surface,
               track::Screen& screen) {
  static track::Picture pic;
  static track::Store store;
  static Favourites favourites;
  track::ViewerLink link;
  link.set_dir(lifecycle.data_dir());
  window.observe(&favourites);
  nbt::app::Wifi wifi;
  wifi.init();
  char nets[2][96];
  nets[0][0] = nets[1][0] = 0;
  uint64_t wifi_asked = 0;
  const uint64_t began = nbt::app::monotonic_ms();
  uint64_t tried = 0;
  bool ever = false, have = false, shot_done = false;
  int shown_page = -1;
  const char* shot = getenv("TRACK_SHOT");
  const char* shot_after_text = getenv("TRACK_SHOT_AFTER_MS");
  const uint64_t shot_after = shot_after_text ? strtoull(shot_after_text, NULL, 10) : 3000;
  const char* tap_env = getenv("TRACK_TAP");  // "x,y,ms": a finger, for the tests
  int tap_x = 0, tap_y = 0, tap_after = 0;
  bool tap_planned = tap_env && sscanf(tap_env, "%d,%d,%d", &tap_x, &tap_y, &tap_after) == 3;
  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    window.poll(now);
    if (!link.connected() && (!tried || now - tried >= 300)) {
      tried = now;
      if (link.connect_now()) {
        ever = true;
        nbt::app::log_info("screen: with the service");
      }
    }
    if (!ever && now - began >= 6000) {
      nbt::app::log_info("screen: no service answered, running alone");
      return 1;
    }
    for (nbt::ui::NavEvent event; window.next(now, &event);) {
      if (event.key == nbt::ui::kNavQuit) {
        nbt::app::log_info("BACK held: closing the screen, the service goes on");
        lifecycle.request_stop();
      } else if (event.key == nbt::ui::kNavTap) {
        link.send(where_is(screen, event.x, event.y));
      } else {
        track::Event e;
        memset(&e, 0, sizeof(e));
        e.magic = track::Picture::kMagic;
        e.kind = track::Event::kKey;
        e.key = static_cast<int>(event.key);
        link.send(e);
      }
    }
    if (tap_planned && link.connected() && now - began >= static_cast<uint64_t>(tap_after)) {
      tap_planned = false;
      link.send(where_is(screen, tap_x, tap_y));
    }
    for (int key = 3; key <= 4; ++key) {
      if (!favourites.take(key)) continue;
      track::Event e;
      memset(&e, 0, sizeof(e));
      e.magic = track::Picture::kMagic;
      e.kind = track::Event::kFavourite;
      e.key = key;
      link.send(e);
    }
    if (link.latest(&pic)) have = true;
    if (have) {
      const bool live = link.connected();
      if (pic.page != shown_page && pic.page >= 0 && pic.page <= 8) {
        shown_page = pic.page;
        screen.show_page(shown_page);
      }
      store.load(pic.store);
      pic.circuit[sizeof(pic.circuit) - 1] = pic.source[sizeof(pic.source) - 1] = 0;
      pic.banner[sizeof(pic.banner) - 1] = pic.status_line[sizeof(pic.status_line) - 1] = 0;
      track::Status status;
      status.circuit = pic.has_circuit ? pic.circuit : NULL;
      status.tyre_edit = pic.tyre_edit;
      status.rev_edit = pic.rev_edit;
      status.fuel_laps = pic.fuel_laps;
      status.source = live ? pic.source : "SERVICE ARRETE";
      status.banner = pic.has_banner ? pic.banner : NULL;
      status.shown_lap_ms = pic.shown_lap_ms;
      screen.safety(live && pic.safety, (now / 300) % 2 == 0);
      screen.flash(live && pic.flash);
      screen.update(store, pic.lap, pic.limits, status, now);
      if (shown_page == track::Screen::kDashPage) screen.update_dash(store, pic.lap, pic.limits, status, now);
      if (shown_page == 4) screen.update_graphs(pic.history);
      if (shown_page == 7) screen.update_flap(pic.flap);
      if (shown_page == 6) screen.update_lights(pic.lights);
      if (shown_page == 5) {
        // The service may not be told the car's networks: the screen asks then.
        if (!pic.bridge.net[0][0] && !pic.bridge.net[1][0]) {
          if (wifi.available() && (!wifi_asked || now - wifi_asked >= 15000)) {
            wifi_asked = now;
            ask_nets(&wifi, nets);
          }
          memcpy(pic.bridge.net, nets, sizeof(nets));
        }
        screen.update_bridge(pic.bridge);
      }
      if (shown_page == 2) screen.update_drive(pic.drive);
      if (shown_page == 3) {
        const int count = pic.row_count < 0 ? 0 : pic.row_count > 200 ? 200 : pic.row_count;
        screen.update_laps(pic.rows, count, pic.best_ms);
      }
      if (shown_page == 1) screen.update_test(pic.test, now);
    }
    bool changed = false;
    lifecycle.tick(now, have ? pic.status_line : "Pret", &changed);
    (void)lifecycle.consume_show_requested();
    window.show(surface);
    if (shot && !shot_done && have && now - began >= shot_after) {
      write_shot(window.frame(), shot);
      shot_done = true;
      nbt::app::log_info("picture written");
    }
    window.wait(50);
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  /* 1. The bridge. */
  nbt::app::log_init("track");
  nbt::app::Lifecycle lifecycle;
  const int started = lifecycle.init(argc, argv);
  if (started != 0) return started;
  nbt::app::log_install_crash_handlers();
  Options options;
  apply_settings(lifecycle, &options);

  /* 2. The window on a user launch; a health check draws off screen. */
  nbt::ui::Window window;
  const nbt::ui::WindowConfig look = {"Circuit", 0, 0, false, NULL, 0};
  /* The service (capability `service`) has neither: it goes on when iDrive
   * takes the screen, and the screen process draws what it sends (link.hpp). */
  const bool service = lifecycle.is_service();
  if (!service && !window.open(lifecycle, look)) return 1;

  /* 3. The screen and the sources, also in a health check. */
  static nbt::ui::Surface surface;
  static track::Screen screen;
  static track::Store store;
  static track::Lap lap;
  static track::CarSource car;
  static track::DiagSource diag(&store);
  static track::TyreListener tyres;
  static track::Demo demo;

  bool rebound = false;
  if (!service) {
    if (!surface.bind(window.frame(), false, &rebound)) return 1;
    screen.build(surface.screen(), window.width(), window.height());
  }

  const bool user = lifecycle.is_user_mode();
  /* With a service granted, this process only draws; the car is the service's. */
  bool viewer = !service && user && lifecycle.has_cap("service");
  static track::ServiceLink server;
  static track::Picture pic;
  if (service && !server.start(lifecycle.data_dir())) nbt::app::log_info("service: the screen cannot join");

  nbt::app::log_info("ready, %dx%d, caps %s%s%s", service ? 0 : window.width(), service ? 0 : window.height(),
                     lifecycle.bridge_caps(), options.demo ? ", demo" : "",
                     service ? ", service" : viewer ? ", screen of a service" : "");
  if (!lifecycle.send_ready()) return 1;
  if (viewer) {
    if (run_viewer(lifecycle, window, surface, screen) == 0) {
      surface.release();
      window.close();
      lifecycle.close_fds();
      return 0;
    }
    viewer = false;  // no service after all: alone, as without one
  }

  lap.set_dir(lifecycle.data_dir());
  if (user && !options.demo) {
    if (!car.init()) nbt::app::log_info("no car data: not granted");
    diag.set_scan(options.scan, lifecycle.data_dir());
    diag.set_tyres(options.tyres);
    if (!diag.start()) nbt::app::log_info("no diagnostics: not granted");
    tyres.init();
  }

  /* 4. The loop, twenty times a second. */
  track::Fix fix;
  memset(&fix, 0, sizeof(fix));
  Confirm confirm = kConfirmNone;
  uint64_t confirm_until = 0, notice_until = 0, lap_shown_until = 0;
  const char* notice = NULL;
  uint32_t shown_lap = 0;
  int laps_seen = 0;
  unsigned fixes_window = 0, fixes_rate = 0;
  uint64_t rate_since = nbt::app::monotonic_ms();
  unsigned demo_fixes = 0;
  bool demo_line = false;
  const char* shot = getenv("TRACK_SHOT");
  const char* shot_after_text = getenv("TRACK_SHOT_AFTER_MS");
  const uint64_t shot_after = shot_after_text ? strtoull(shot_after_text, NULL, 10) : 3000;
  const uint64_t began = nbt::app::monotonic_ms();
  bool shot_done = false;
  char source[64];
  source[0] = 0;
  static const char* const kPages[9] = {"circuit", "engine", "driving", "laps", "graphs", "racechrono", "lights", "flap", "dash"};
  int flap_chosen = 0;
  int light_pattern = 0;
  if (getenv("TRACK_LIGHT_PATTERN")) light_pattern = atoi(getenv("TRACK_LIGHT_PATTERN")) % track::kLightPatterns;
  /* The tyres' targets: the screen's own where they were set, else the settings'. */
  bool own_targets = load_targets(lifecycle.data_dir(), options.limits.tyre_target);
  if (!own_targets) {
    options.limits.tyre_target[0] = options.limits.tyre_target[1] = options.limits.tyre_front;
    options.limits.tyre_target[2] = options.limits.tyre_target[3] = options.limits.tyre_rear;
  }
  int tyre_edit = -1;
  /* The rev limit, set on the dash: kept in the data folder. */
  options.limits.rev_limit = 7000.0f;
  {
    char path[300];
    snprintf(path, sizeof(path), "%s/rev_limit", lifecycle.data_dir());
    FILE* f = fopen(path, "r");
    float v = 0;
    if (f) {
      if (fscanf(f, "%f", &v) == 1 && v >= 3000.0f && v <= 8000.0f) options.limits.rev_limit = v;
      fclose(f);
    }
  }
  bool rev_edit = false, rev_done = false;
  uint64_t rev_edit_ms = 0;
  uint64_t tyre_edit_ms = 0;
  Taps taps;
  Favourites favourites;
  if (!service) window.observe(&favourites);
  /* What the screen process sent, kept until the loop takes it. */
  track::Event remote_tap;
  memset(&remote_tap, 0, sizeof(remote_tap));
  bool has_remote_tap = false, remote_fav3 = false, remote_fav4 = false, had_screen = false;
  const char* tap_env = getenv("TRACK_TAP");  // "x,y,ms": a finger, for the tests
  int tap_x = 0, tap_y = 0, tap_after = 0;
  bool tap_planned = tap_env && sscanf(tap_env, "%d,%d,%d", &tap_x, &tap_y, &tap_after) == 3;
  const uint64_t tap_began = nbt::app::monotonic_ms();
  /* The graphs' quarter of an hour. */
  static track::History history;
  memset(&history, 0, sizeof(history));
  uint64_t history_ms = 0;
  const char* every_env = getenv("TRACK_HISTORY_MS");  // for the tests: quicker
  const uint64_t history_every = every_env && atoi(every_env) >= 20 ? static_cast<uint64_t>(atoi(every_env)) : 5000;
  /* The RaceChrono bridge: with the setting on, the manager's diagnostics
   * and its port opened for this application (NBT_NET). */
  track::ObdBridge bridge(&diag, &store);
  const char* port_env = getenv("TRACK_OBD_PORT");
  const int obd_port = port_env && *port_env ? atoi(port_env) : 35000;
  const char* net_env = getenv("NBT_NET");
  const bool net_open = (net_env && *net_env) || (port_env && *port_env);
  bool bridge_failed = false;
  /* And RaceChrono's own DIY device: two $RC3 streams on the next two ports. */
  track::RcStream stream_a(&store, 0), stream_b(&store, 1);
  bool stream_failed = false;
  nbt::app::Wifi wifi;
  wifi.init();
  track::BridgeView bridge_view;
  memset(&bridge_view, 0, sizeof(bridge_view));
  uint64_t wifi_asked = 0;
  const char* page_env = getenv("TRACK_PAGE");
  int page = page_env && *page_env >= '0' && *page_env <= '8' ? *page_env - '0'
                                                               : static_cast<int>(track::Screen::kDashPage);
  if (!track::kControls && (page == 6 || page == 7)) page = track::Screen::kDashPage;  // not in this edition
  if (!service) screen.show_page(page);
  if (user && !options.demo) {
    diag.set_probes(!service && page == 1);
    diag.set_wheels(!service && page == 2);
  }
  /* Each wheel's own measure against the car's speed (the tyres' sizes),
   * learnt going straight at a steady pace. */
  float wheel_gain[4] = {0, 0, 0, 0};
  uint64_t wheel_seen = 0;
  static track::LapRow rows[200];
  int row_count = 0;
  float fuel_ref = -1;  // the tank at the end of the first lap
  int fuel_ref_laps = 0;
  track::Sprint sprint;
  LapStats lap_stats, session_stats;
  lap_stats.clear();
  session_stats.clear();

  while (!lifecycle.stopping()) {
    const uint64_t now = nbt::app::monotonic_ms();
    if (!service) window.poll(now);
    /* The driver's moves: the window's, or those the screen process sent. */
    struct Moves {
      static bool next(bool service, nbt::ui::Window* window, track::ServiceLink* server, uint64_t now,
                       nbt::ui::NavEvent* event, track::Event* tap, bool* has_tap, bool* fav3, bool* fav4) {
        if (!service) return window->next(now, event);
        track::Event e;
        while (server->next(&e)) {
          if (e.kind == track::Event::kKey) {
            event->key = static_cast<nbt::ui::NavKey>(e.key);
            event->x = event->y = 0;
            if (event->key == nbt::ui::kNavQuit || event->key == nbt::ui::kNavTap) continue;
            return true;
          }
          if (e.kind == track::Event::kTap) {
            *tap = e;
            *has_tap = true;
          } else if (e.kind == track::Event::kFavourite) {
            if (e.key == 3) *fav3 = true;
            if (e.key == 4) *fav4 = true;
          }
        }
        return false;
      }
    };
    for (nbt::ui::NavEvent event;
         Moves::next(service, &window, &server, now, &event, &remote_tap, &has_remote_tap, &remote_fav3, &remote_fav4);) {
      switch (event.key) {
        case nbt::ui::kNavQuit:
          nbt::app::log_info("BACK held: closing");
          lifecycle.request_stop();
          break;
        case nbt::ui::kNavTap:
          taps.put(event.x, event.y);
          break;
        case nbt::ui::kNavPrev:
        case nbt::ui::kNavNext:
          if (rev_edit) {
            // The rev limit being set: the knob moves it, 50 rpm a notch.
            float* limit = &options.limits.rev_limit;
            *limit += event.key == nbt::ui::kNavNext ? 50.0f : -50.0f;
            if (*limit < 3000.0f) *limit = 3000.0f;
            if (*limit > 8000.0f) *limit = 8000.0f;
            rev_edit_ms = now;
            break;
          }
          if (tyre_edit >= 0) {
            // A target being set: the knob moves it, 0.05 bar a notch.
            float* target = &options.limits.tyre_target[tyre_edit];
            *target += event.key == nbt::ui::kNavNext ? 0.05f : -0.05f;
            *target = floorf(*target * 20.0f + 0.5f) / 20.0f;
            if (*target < 1.5f) *target = 1.5f;
            if (*target > 3.5f) *target = 3.5f;
            tyre_edit_ms = now;
            break;
          }
          // The knob turned: the next page, or the one before.
          page = track::Screen::page_step(page, event.key == nbt::ui::kNavNext ? 1 : -1);
          if (page != 6 && !diag.lights_safety()) diag.lights_stop();
          confirm = kConfirmNone;
          if (!service) screen.show_page(page);
          if (user && !options.demo) {
            diag.set_probes(page == 1);
            diag.set_wheels(page == 2);
          }
          nbt::app::log_info("page: %s", kPages[page]);
          break;
        case nbt::ui::kNavSelect:
          if (rev_edit) {
            rev_done = true;  // kept below
            break;
          }
          if (page == 7 && user && !options.demo && diag.available() && !diag.flap_busy()) {
            diag.flap_set(flap_chosen);  // the exhaust flap: the knob sends the one chosen
          }
          if (page == 6 && user && !options.demo && diag.available()) {
            // The lamps: the knob starts the pattern chosen, or stops the one playing.
            if (diag.lights_busy()) {
              diag.lights_stop();
            } else {
              diag.lights_start(light_pattern);
            }
          }
          if (page != 0) break;
          if (tyre_edit >= 0) {  // the target is set
            tyre_edit = -1;
            own_targets = true;
            save_targets(lifecycle.data_dir(), options.limits.tyre_target);
            break;
          }
          if (confirm == kConfirmLine && now < confirm_until) {
            confirm = kConfirmNone;
            notice = lap.set_line_here(now) ? "Ligne de chrono pos\xC3\xA9""e" : "Pas de position GPS";
            notice_until = now + 2500;
          } else if (!lap.has_fix()) {
            notice = "Pas de position GPS";
            notice_until = now + 2500;
          } else {
            confirm = kConfirmLine;
            confirm_until = now + 5000;
          }
          break;
        case nbt::ui::kNavOption:
          if (page == 7) flap_chosen = (flap_chosen + 1) % 3;
          if (page == 6 && !diag.lights_busy()) light_pattern = (light_pattern + 1) % track::kLightPatterns;
          if (page != 0) break;
          if (tyre_edit >= 0) {  // the pressure it has now becomes its target
            float bar = 0;
            if (store.get(static_cast<track::Channel>(track::kTyreFL + tyre_edit), now, 30000, &bar) &&
                bar >= 1.5f && bar <= 3.5f) {
              options.limits.tyre_target[tyre_edit] = floorf(bar * 20.0f + 0.5f) / 20.0f;
            }
            tyre_edit_ms = now;
            break;
          }
          if (confirm == kConfirmReset && now < confirm_until) {
            confirm = kConfirmNone;
            lap.reset_session();
            laps_seen = 0;
            row_count = 0;
            fuel_ref = -1;
            shown_lap = 0;
            notice = "Session remise \xC3\xA0 z\xC3\xA9ro";
            notice_until = now + 2500;
          } else {
            confirm = kConfirmReset;
            confirm_until = now + 5000;
          }
          break;
        case nbt::ui::kNavBack:
          confirm = kConfirmNone;
          notice = NULL;
          break;
        default:
          break;
      }
    }
    if (confirm != kConfirmNone && now >= confirm_until) confirm = kConfirmNone;

    /* A finger on a tyre: that wheel's target is set with the knob; a finger
     * on it again, the knob pushed or a while without a move ends it. */
    if (tap_planned && now - tap_began >= static_cast<uint64_t>(tap_after)) {
      tap_planned = false;
      taps.put(tap_x, tap_y);
    }
    {
      int x = 0, y = 0;
      bool tapped = false;
      track::Event where;
      memset(&where, 0, sizeof(where));
      if (service) {
        tapped = has_remote_tap;
        where = remote_tap;
        has_remote_tap = false;
      } else if (taps.take(&x, &y)) {
        tapped = true;
        where = where_is(screen, x, y);
      }
      const int tab = tapped ? where.tab : -1;
      if (tapped && tab < 0 && page == 7) {
        const int row = where.flap_row;
        if (row >= 0 && row < 3) flap_chosen = row;
      }
      if (tapped && tab < 0 && page == 6 && !diag.lights_busy()) {
        const int row = where.light_row;
        if (row >= 0 && row < track::kLightPatterns) light_pattern = row;
      }
      if (tab >= 0 && tab <= 8 && tab != page) {  // a finger on a page's name
        page = tab;
        if (page != 6 && !diag.lights_safety()) diag.lights_stop();
        confirm = kConfirmNone;
        if (!service) screen.show_page(page);
        if (user && !options.demo) {
          diag.set_probes(page == 1);
          diag.set_wheels(page == 2);
        }
        nbt::app::log_info("page: %s", kPages[page]);
      } else if (tapped && tab < 0 && page == track::Screen::kDashPage && where.rev) {
        if (rev_edit) {
          rev_done = true;  // a finger on it again: kept below
        } else {
          rev_edit = true;
          rev_edit_ms = now;
          nbt::app::log_info("rev limit: being set");
        }
      } else if (tapped && tab < 0 && page == 0) {
        const int wheel = where.wheel >= 0 && where.wheel < 4 ? where.wheel : -1;
        if (wheel >= 0 || tyre_edit >= 0) {
          if (tyre_edit >= 0) {
            own_targets = true;
            save_targets(lifecycle.data_dir(), options.limits.tyre_target);
          }
          tyre_edit = wheel == tyre_edit ? -1 : wheel;
          tyre_edit_ms = now;
          confirm = kConfirmNone;
          if (tyre_edit >= 0) nbt::app::log_info("tyre target: wheel %d", tyre_edit);
        }
      }
      if (rev_edit && (rev_done || page != track::Screen::kDashPage || now - rev_edit_ms >= 12000)) {
        rev_edit = false;
        rev_done = false;
        char path[300], tmp[310];
        snprintf(path, sizeof(path), "%s/rev_limit", lifecycle.data_dir());
        snprintf(tmp, sizeof(tmp), "%s.new", path);
        FILE* f = fopen(tmp, "w");
        if (f) {
          fprintf(f, "%.0f\n", static_cast<double>(options.limits.rev_limit));
          fclose(f);
          rename(tmp, path);
        }
        nbt::app::log_info("rev limit: %.0f", static_cast<double>(options.limits.rev_limit));
      }
      if (tyre_edit >= 0 && (page != 0 || now - tyre_edit_ms >= 12000)) {
        tyre_edit = -1;
        own_targets = true;
        save_targets(lifecycle.data_dir(), options.limits.tyre_target);
      }
    }

    /* Favourite key 3, on any page: the lamps' strobe, or the end of the
     * pattern playing. The same checks as from the lamps' page. */
    if ((service ? remote_fav3 : favourites.take(3)) && track::kControls && user && !options.demo &&
        diag.available()) {
      if (diag.lights_busy()) {
        diag.lights_stop();
      } else {
        nbt::app::log_info("favourite 3: strobe");
        diag.lights_start(4);  // the strobe
      }
    }

    /* Favourite key 4, on any page: the safety car's flashing, on and off. */
    if ((service ? remote_fav4 : favourites.take(4)) && track::kControls && user && !options.demo &&
        diag.available()) {
      if (diag.lights_busy()) {
        diag.lights_stop();
      } else {
        nbt::app::log_info("favourite 4: safety car");
        diag.lights_start(track::kSafetyDirect);
      }
    }
    remote_fav3 = remote_fav4 = false;
    /* The screen process gone (iDrive took the screen, or it was closed): the
     * standing patterns end, what was being set is kept; the safety car, the
     * timing and RaceChrono go on. */
    const bool watched = !service || server.connected();
    if (service && had_screen && !watched) {
      if (!diag.lights_safety()) diag.lights_stop();
      if (tyre_edit >= 0) {
        tyre_edit = -1;
        own_targets = true;
        save_targets(lifecycle.data_dir(), options.limits.tyre_target);
      }
      if (rev_edit) rev_done = true;
      confirm = kConfirmNone;
    }
    had_screen = service && watched;
    if (service && user && !options.demo) diag.set_probes(watched && page == 1);
    if (service) {
      pic.safety = diag.lights_safety();
    } else {
      screen.safety(diag.lights_safety(), (nbt::app::monotonic_ms() / 300) % 2 == 0);
    }

    /* The graphs: a reading every five seconds, whatever page is shown. */
    if (!history_ms || now - history_ms >= history_every) {
      history_ms = now;
      static const track::Channel kSeries[track::History::kSeries] = {
          track::kOil, track::kCoolant, track::kGearbox, track::kTyreFL,
          track::kTyreFR, track::kTyreRL, track::kTyreRR};
      for (int s = 0; s < track::History::kSeries; ++s) {
        float v = 0;
        history.v[s][history.head] = store.get(kSeries[s], now, 30000, &v) ? v : track::History::none();
      }
      history.head = (history.head + 1) % track::History::kPoints;
      if (history.count < track::History::kPoints) ++history.count;
      ++history.generation;
    }
    if (notice && now >= notice_until) notice = NULL;

    /* The values. */
    bool new_fix = false;
    if (options.demo) {
      demo.poll(&store, now, &fix, &new_fix);
      if (new_fix && ++demo_fixes == 8 && !demo_line && !lap.has_line()) {
        demo_line = lap.set_line_here(now);
      }
    } else {
      new_fix = car.poll(&store, now, &fix);
      tyres.poll(&store, diag.tyres_read() == 0);
    }
    if (new_fix) {
      lap.sample(fix.t_ms, fix.lat, fix.lon, fix.speed);
      ++fixes_window;
    }
    if (now - rate_since >= 4000) {
      fixes_rate = (fixes_window * 1000 + 2000) / static_cast<unsigned>(now - rate_since);
      fixes_window = 0;
      rate_since = now;
    }

    /* Acceleration times, and what the lap asks of the car. */
    {
      float kph = 0;
      const bool known = store.get(track::kSpeed, now, 2000, &kph);
      if (sprint.sample(now, kph, known)) {
        nbt::app::log_info("sprint: 0-100 %u ms, 100-200 %u ms", sprint.t100_ms(), sprint.t200_ms());
      }
    }
    lap_stats.sample(store, now);
    session_stats.sample(store, now);

    /* A lap just ended: its time stays for a moment. */
    if (lap.laps() != laps_seen) {
      laps_seen = lap.laps();
      if (laps_seen > 0) {
        char what[16];
        snprintf(what, sizeof(what), "tour %d", laps_seen);
        log_lap(what, lap.last_ms(), lap_stats, store, now);
        if (row_count < static_cast<int>(sizeof(rows) / sizeof(rows[0]))) {
          track::LapRow* row = &rows[row_count++];
          row->ms = lap.last_ms();
          row->vmax = lap_stats.speed;
          row->oil = lap_stats.oil;
          row->gearbox = lap_stats.gearbox;
          row->lat = lap_stats.lat;
          for (int w = 0; w < 4; ++w) {
            float bar = 0;
            row->tyre[w] = store.get(static_cast<track::Channel>(track::kTyreFL + w), now, 30000, &bar) ? bar : -1000.0f;
          }
        }
        float tank = 0;
        if (fuel_ref < 0 && store.get(track::kFuel, now, 60000, &tank)) {
          fuel_ref = tank;
          fuel_ref_laps = laps_seen;
        }
        lap_stats.clear();
        shown_lap = lap.last_ms();
        lap_shown_until = now + 6000;
      }
    }
    if (shown_lap && now >= lap_shown_until) shown_lap = 0;

    /* The line under the map: where the values come from. */
    const bool gps_live = fix.valid && now - fix.seen_ms < 3000;
    if (options.demo) {
      snprintf(source, sizeof(source), "DEMO");
    } else {
      char gps[24];
      if (gps_live && fixes_rate > 0) {
        snprintf(gps, sizeof(gps), "GPS %u/s", fixes_rate);
      } else {
        snprintf(gps, sizeof(gps), "%s", gps_live ? "GPS OK" : "GPS --");
      }
      const int d = diag.state();
      if (diag.scan_progress() >= 0) {
        snprintf(source, sizeof(source), "%s   RECHERCHE %s %d %%", gps,
                 options.scan == 0x29 ? "PNEUS" : "BOITE", diag.scan_progress());
      } else {
        snprintf(source, sizeof(source), "%s   MOTEUR %s   PNEUS %d/4", gps,
                 !diag.available() ? "--" : d == 1 ? "OK" : d == 2 ? "?" : "...", diag.tyres_read());
      }
    }

    track::Status status;
    status.circuit = fix.valid ? venue_at(fix.lat, fix.lon) : NULL;
    /* The laps left in the tank, at what the laps since the first took: once
     * three of them and two litres make it a rate worth showing. */
    status.fuel_laps = -1;
    {
      float tank = 0;
      const int done = laps_seen - fuel_ref_laps;
      if (fuel_ref >= 0 && done >= 3 && store.get(track::kFuel, now, 60000, &tank) &&
          fuel_ref - tank >= 2.0f) {
        status.fuel_laps = static_cast<int>(tank * static_cast<float>(done) / (fuel_ref - tank));
      }
    }
    status.source = source;
    status.shown_lap_ms = shown_lap;
    status.tyre_edit = tyre_edit;
    status.rev_edit = rev_edit;
    {  // the rev limit reached: the whole screen red, three times a second
      float rpm = 0;
      const bool over = !rev_edit && store.get(track::kRpm, now, 1000, &rpm) && rpm >= options.limits.rev_limit;
      const bool flash = over && (now / 166) % 2 == 0;
      if (service) {
        pic.flash = flash;
      } else {
        screen.flash(flash);
      }
    }
    status.banner = tyre_edit >= 0
                        ? "Molette : cible du pneu\nOPTION : prendre l'actuelle"
                        : confirm == kConfirmLine
                        ? "Appuyer encore :\nligne de chrono ICI"
                        : confirm == kConfirmReset ? "OPTION encore :\nremettre la session \xC3\xA0 z\xC3\xA9ro"
                                                   : notice;
    if (service) {
      store.image(&pic.store);
      pic.lap = lap;
      pic.limits = options.limits;
      pic.tyre_edit = status.tyre_edit;
      pic.rev_edit = status.rev_edit;
      pic.fuel_laps = status.fuel_laps;
      pic.shown_lap_ms = status.shown_lap_ms;
      pic.has_circuit = status.circuit != NULL;
      snprintf(pic.circuit, sizeof(pic.circuit), "%s", status.circuit ? status.circuit : "");
      snprintf(pic.source, sizeof(pic.source), "%s", status.source ? status.source : "");
      pic.has_banner = status.banner != NULL;
      snprintf(pic.banner, sizeof(pic.banner), "%s", status.banner ? status.banner : "");
    } else {
      screen.update(store, lap, options.limits, status, now);
      if (page == track::Screen::kDashPage) screen.update_dash(store, lap, options.limits, status, now);
    }
    /* The bridge follows its setting. */
    {
      const bool want = options.racechrono && user && !options.demo && diag.available();
      if (want && !bridge.running() && !bridge_failed) {
        bridge_failed = !net_open || !bridge.start(obd_port);
        if (!net_open) nbt::app::log_info("racechrono: the network port is not granted");
      } else if (!want && bridge.running()) {
        bridge.stop();
      }
      if (!want) bridge_failed = false;
      // The streams send what the application knows: no diagnostics needed.
      const bool stream = options.racechrono && user && net_open;
      if (stream && !stream_a.running() && !stream_failed) {
        stream_failed = !stream_a.start(obd_port + 1);
        stream_b.start(obd_port + 2);
      } else if (!stream && (stream_a.running() || stream_b.running())) {
        stream_a.stop();
        stream_b.stop();
      }
      if (!stream) stream_failed = false;
      // RaceChrono reading: the wheels' speeds and the brake pressure are asked whatever the page.
      diag.set_wheels((watched && page == 2) || stream_a.connected() || stream_b.connected() || bridge.connected());
    }
    if (service) {
      pic.history = history;
    } else if (page == 4) {
      screen.update_graphs(history);
    }
    if (page == 7) {
      track::FlapView flap;
      flap.state = diag.flap_state();
      flap.confirmed = diag.flap_mode();
      flap.nrc = diag.flap_nrc();
      flap.chosen = flap_chosen;
      flap.possible = user && !options.demo && diag.available();
      if (service) {
        pic.flap = flap;
      } else {
        screen.update_flap(flap);
      }
    }
    if (page == 6) {
      track::LightsView lights;
      lights.state = diag.lights_state();
      lights.lit = diag.lights_lit();
      lights.pattern = light_pattern;
      lights.safety = diag.lights_safety();
      lights.code = diag.lights_code();
      lights.taken = diag.lights_taken();
      lights.possible = user && !options.demo && diag.available();
      if (service) {
        pic.lights = lights;
      } else {
        screen.update_lights(lights);
      }
    }
    if (page == 5) {
      bridge_view.state = !options.racechrono ? 0 : !bridge.running() ? 1 : bridge.connected() ? 3 : 2;
      bridge_view.port = obd_port;
      bridge_view.stream[0] = !stream_a.running() ? 0 : stream_a.connected() ? 2 : 1;
      bridge_view.stream[1] = !stream_b.running() ? 0 : stream_b.connected() ? 2 : 1;
      bridge_view.lines = stream_a.sent() + stream_b.sent();
      bridge_view.asked = bridge.asked();
      bridge_view.answered = bridge.answered();
      // The car's two networks, asked now and then (an answer takes a moment).
      if (wifi.available() && (!wifi_asked || now - wifi_asked >= 15000)) {
        wifi_asked = now;
        ask_nets(&wifi, bridge_view.net);
      }
      if (service) {
        pic.bridge = bridge_view;
      } else {
        screen.update_bridge(bridge_view);
      }
    }
    if (page == 2) {
      track::DriveView view;
      memset(&view, 0, sizeof(view));
      float v = 0;
      view.has_pedal = store.get(track::kPedal, now, 600000, &v);
      if (view.has_pedal) view.pedal = v / 100.0f;
      /* The brake: its pressure where the DSC gives it (100 bar fills the
       * bar), else what the car signals: a foot on the pedal or not (its
       * numbers are states, 16 and up a firm foot, not a measure). */
      view.brake_bar = -1;
      if (store.get(track::kBrakeBar, now, 2000, &v)) {
        view.has_brake = true;
        view.brake_bar = v;
        view.brake = v >= 100 ? 1.0f : v / 100.0f;
      } else if (store.get(track::kBrake, now, 600000, &v)) {
        view.has_brake = true;
        view.brake = v >= 16 ? 1.0f : v > 0 ? 0.3f : 0.0f;
      }
      view.has_steer = store.get(track::kSteer, now, 600000, &view.steer);
      view.has_gear = store.get(track::kGear, now, 600000, &view.gear);
      view.has_rpm = store.get(track::kRpm, now, 5000, &view.rpm);
      view.has_torque = store.get(track::kTorque, now, 600000, &view.torque);
      view.has_consumption = store.get(track::kFuelRate, now, 5000, &view.consumption);
      float ref = 0, lat = 0, lon = 0;
      const bool has_ref = store.get(track::kWheelRef, now, 3000, &ref);
      const bool steady = has_ref && ref > 30 && view.brake <= 0.01f &&
                          store.get(track::kAccLat, now, 2000, &lat) && lat > -0.08f && lat < 0.08f &&
                          store.get(track::kAccLong, now, 2000, &lon) && lon > -0.05f && lon < 0.05f;
      const bool fresh = now - wheel_seen >= 150;  // a new reading, about
      if (fresh) wheel_seen = now;
      for (int w = 0; w < 4; ++w) {
        view.has_wheel[w] = store.get(static_cast<track::Channel>(track::kWheelFL + w), now, 3000, &view.wheel[w]);
        if (!view.has_wheel[w] || !has_ref) continue;
        if (steady && fresh && view.wheel[w] > 1) {
          const float gain = ref / view.wheel[w];
          if (gain > 0.9f && gain < 1.1f) {
            wheel_gain[w] = wheel_gain[w] > 0 ? wheel_gain[w] + 0.05f * (gain - wheel_gain[w]) : gain;
          }
        }
        if (wheel_gain[w] > 0 && ref > 10) {
          view.has_slip[w] = true;
          view.slip[w] = (view.wheel[w] * wheel_gain[w] - ref) * 100.0f / ref;
        }
      }
      if (service) {
        pic.drive = view;
      } else {
        screen.update_drive(view);
      }
    } else if (page == 3) {
      if (service) {
        memcpy(pic.rows, rows, sizeof(pic.rows));
        pic.row_count = row_count;
        pic.best_ms = lap.best_ms();
      } else {
        screen.update_laps(rows, row_count, lap.best_ms());
      }
    }
    if (page == 1) {
      track::TestView view;
      memset(&view, 0, sizeof(view));
      view.live = user && !options.demo && diag.available();
      if (view.live) {
        diag.probes(view.probes);
      }
      view.has_gearbox = store.get(track::kGearbox, now, 8000, &view.gearbox);
      view.has_brake = store.get(track::kBrakeBar, now, 3000, &view.brake);
      view.sprint = sprint.state();
      view.t100_ms = sprint.t100_ms();
      view.t200_ms = sprint.t200_ms();
      if (service) {
        pic.test = view;
      } else {
        screen.update_test(view, now);
      }
    }

    bool changed = false;
    lifecycle.tick(now, lap.timing() ? "Chrono" : "Pret", &changed);
    if (changed) {
      apply_settings(lifecycle, &options);
      if (!own_targets) {
        options.limits.tyre_target[0] = options.limits.tyre_target[1] = options.limits.tyre_front;
        options.limits.tyre_target[2] = options.limits.tyre_target[3] = options.limits.tyre_rear;
      }
      if (user && !options.demo) {
        diag.set_scan(options.scan, lifecycle.data_dir());
        diag.set_tyres(options.tyres);
      }
    }
    (void)lifecycle.consume_show_requested();

    if (service) {
      pic.magic = track::Picture::kMagic;
      pic.version = track::Picture::kVersion;
      pic.size = sizeof(pic);
      ++pic.sequence;
      pic.page = page;
      snprintf(pic.status_line, sizeof(pic.status_line), "%s", lap.timing() ? "Chrono" : "Pret");
      server.send(pic);
      server.wait(50);
      continue;
    }
    window.show(surface);
    if (shot && !shot_done && now - began >= shot_after) {
      write_shot(window.frame(), shot);
      shot_done = true;
      nbt::app::log_info("picture written");
    }
    window.wait(50);
  }
  server.stop();

  /* 5. A clean end. */
  bridge.stop();
  stream_a.stop();
  stream_b.stop();
  if (lap.laps() > 0) {
    char what[48];
    snprintf(what, sizeof(what), "session %d tours, meilleur", lap.laps());
    log_lap(what, lap.best_ms(), session_stats, store, nbt::app::monotonic_ms());
  }
  diag.stop();
  if (!service) {
    surface.release();
    window.close();
  }
  lifecycle.close_fds();
  return 0;
}
