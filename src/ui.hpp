// SPDX-License-Identifier: MPL-2.0
/* The one screen: the map and the g meter at the left, the lap times in the
 * middle, tyres and temperatures at the right. Its LVGL objects are made
 * once and changed in place. */
#ifndef TRACK_UI_HPP
#define TRACK_UI_HPP

#include <stdint.h>

#include "data.hpp"
#include "lap.hpp"
#include "lvgl.h"
#include "sprint.hpp"

namespace track {

/* Where a value turns orange, then red. */
struct Limits {
  float oil, coolant, gearbox, intake;  // red at and above; orange a little below
  float tyre_front, tyre_rear;          // the target, bar (the settings')
  float rev_limit;                      // rpm: from there the whole screen flashes red
  float tyre_target[4];                 // each wheel's own: green within 0.15 bar of it
  float fuel_min;                       // litres: red below
  float volt_min;                       // volts: red below
};

struct Status {
  const char* circuit;  // its name where known, or NULL
  int tyre_edit;        // the wheel whose target is being set, or -1
  bool rev_edit;        // the rev limit is being set (the dash's rev tile)
  int fuel_laps;        // laps the fuel is good for at this session's rate; -1: not known
  const char* source;  // "DEMO", "GPS 5/s", ...
  const char* banner;  // a notice over the times, or NULL
  uint32_t shown_lap_ms;  // a lap just ended: its time instead of the running one; 0: none
};

/* The engine page. */
struct TestView {
  ProbeResult probes[kProbes];
  float gearbox;  // degrees
  bool has_gearbox;
  float brake;  // bar
  bool has_brake;
  Sprint::State sprint;
  uint32_t t100_ms, t200_ms;
  bool live;  // false: no diagnostics (the demo)
};

/* The driving page. */
struct DriveView {
  bool has_pedal, has_brake, has_steer, has_gear, has_rpm, has_torque, has_consumption;
  float pedal;  // 0..1
  float brake;  // 0..1
  float brake_bar;  // bar; below 0: only the car's brake signal is known
  float steer;  // degrees, as the car gives it
  float gear, rpm, torque, consumption;
  bool has_wheel[4];
  float wheel[4];  // km/h
  bool has_slip[4];
  float slip[4];   // percent faster (+) or slower (-) than the car
};

/* A lap of the session, for the laps page. */
struct LapRow {
  uint32_t ms;
  float vmax, oil, gearbox, lat;  // the lap's highest; -1000: none
  float tyre[4];                  // bar at its end; -1000: none
};

/* The RaceChrono page: the bridge's state and what to type into the phone. */
struct BridgeView {
  int state;  // 0: switched off, 1: not possible here, 2: waiting, 3: an application is connected
  int port;
  unsigned asked, answered;
  int stream[2];   // the $RC3 streams: 0 closed, 1 waiting, 2 read by an application
  unsigned lines;  // sent on them
  char net[2][96];  // a line for each of the car's networks, "" when it is down
};

/* The exhaust flap's page. */
struct FlapView {
  int state;      // a FlapState
  int confirmed;  // the mode the engine computer last took, or -1
  unsigned nrc;
  int chosen;     // 0 auto, 1 open, 2 closed
  bool possible;
};

/* The lamps' page. */
struct LightsView {
  int state;     // a LightState
  unsigned lit;  // kLamp* lit now
  int pattern;   // the one chosen
  bool safety;   // the safety car's flashing is the one on
  int code;      // the scan: the function being tried, or -1
  unsigned taken; // the scan: those the module took
  bool possible; // diagnostics are there
};

/* The last quarter of an hour, a reading every five seconds: the graphs. */
struct History {
  enum { kPoints = 180, kSeries = 7 };  // oil, coolant, gearbox, the four tyres
  float v[kSeries][kPoints];            // kNone: no reading then
  int count, head;                      // readings kept; where the next goes
  unsigned generation;                  // goes up with each reading
  static float none() { return -1000.0f; }
  float at(int series, int i) const {   // i: 0 the oldest
    return v[series][(head - count + i + 2 * kPoints) % kPoints];
  }
};

class Screen {
 public:
  Screen();
  void build(lv_obj_t* screen, int width, int height);
  void update(const Store& store, const Lap& lap, const Limits& limits, const Status& status,
              uint64_t now_ms);
  /* The engine page over the screen, or back to it. */
  /* 0: the circuit, 1: the engine, 2: driving, 3: the laps, 4: the graphs,
   * 5: RaceChrono, 6: the lamps,
   * 7: the exhaust flap, 8: the dash (shown first). */
  void show_page(int page);
  void update_drive(const DriveView& view);
  void update_laps(const LapRow* rows, int count, uint32_t best_ms);
  void update_bridge(const BridgeView& view);
  void update_graphs(const History& history);
  void update_lights(const LightsView& view);
  void update_flap(const FlapView& view);
  /* The dash: the rev lights, the gear, tyres, temperatures, the lap. Asked
   * every frame while shown: the lights glide. */
  void update_dash(const Store& store, const Lap& lap, const Limits& limits, const Status& status,
                   uint64_t now_ms);
  /* The pages in the order the header and the knob go through them. */
  enum { kPageCount = 9, kDashPage = 8 };
  static int page_step(int page, int step);
  /* The dash's rev tile at this place? A finger there sets the rev limit. */
  bool rev_tile_at(int x, int y) const;
  /* The whole screen red, over every page: the rev limit reached. */
  void flash(bool on);
  /* The safety car's flashing is on: an amber frame and a plate on every
   * page (`bright`: the frame's beat), and the lamps' tab renamed. */
  void safety(bool on, bool bright);
  int flap_row_at(int x, int y) const;
  /* The pattern's row at this place of the lamps' page, or -1. */
  int light_row_at(int x, int y) const;
  /* The tyre's tile at this place of the screen, or -1. */
  int tyre_at(int x, int y) const;
  /* The header's page name at this place, or -1. */
  int tab_at(int x, int y) const;
  void update_test(const TestView& view, uint64_t now_ms);

 private:
  struct Tile {
    lv_obj_t* box;
    lv_obj_t* name;
    lv_obj_t* value;
    lv_obj_t* unit;
    lv_obj_t* stripe;  // its left edge: the state's colour
    int level;
  };
  enum { kTyres = 4, kTemps = 4, kSmall = 3, kMapPoints = 320 };

  int p(int v) const;
  Tile tile(lv_obj_t* parent, int x, int y, int w, int h, const char* name, const char* unit,
            const lv_font_t* value_font, const lv_font_t* name_font);
  void level(Tile* t, int level);
  void map(const Lap& lap);

  int w_, h_;
  lv_obj_t* map_box_;
  lv_obj_t* map_line_;
  lv_obj_t* car_;
  lv_obj_t* start_;
  lv_obj_t* map_title_;
  lv_obj_t* map_status_;
  lv_obj_t* record_;
  lv_obj_t* g_dot_;
  lv_obj_t* g_lat_;
  lv_obj_t* g_long_;
  lv_obj_t* g_max_;
  lv_obj_t* lap_title_;
  lv_obj_t* lap_time_;
  lv_obj_t* delta_;
  lv_obj_t* banner_box_;
  lv_obj_t* banner_;
  Tile last_, best_;
  Tile tyres_[kTyres];
  Tile temps_[kTemps];
  Tile small_[kSmall];
  lv_obj_t* test_box_;
  Tile probes_[kProbes];
  Tile gearbox_;
  lv_obj_t* sprint_state_;
  lv_obj_t* sprint_100_;
  lv_obj_t* sprint_200_;
  lv_obj_t* brake_;
  enum { kLapRows = 10, kLapCols = 8 };
  lv_obj_t* drive_box_;
  lv_obj_t* laps_box_;
  lv_obj_t* bar_fill_[3];
  lv_obj_t* bar_value_[3];
  int bar_x_[3], bar_w_[3], bar_full_;
  Tile drive_[4];
  Tile wheels_[4];
  lv_obj_t* laps_head_;
  lv_obj_t* rc_box_;
  lv_obj_t* rc_state_;
  lv_obj_t* rc_count_;
  lv_obj_t* rc_net_[2];
  lv_obj_t* rc_port_;
  lv_obj_t* rc_stream_;
  enum { kGraphs = 2 };
  lv_obj_t* graph_box_;
  lv_obj_t* graph_line_[History::kSeries];
  lv_obj_t* graph_now_[History::kSeries];
  lv_obj_t* graph_top_[kGraphs];
  lv_obj_t* graph_low_[kGraphs];
  lv_point_precise_t graph_points_[History::kSeries][History::kPoints];
  unsigned graph_generation_;
  int plot_w_, plot_h_;
  int tyre_x_, tyre_y_, tyre_dx_, tyre_dy_, tyre_w_, tyre_h_;
  enum { kTabs = kControls ? 9 : 7 };  // the catalogue edition has no lamps and no flap page
  lv_obj_t* tabs_[9];  // the header: the pages' names
  lv_obj_t* tab_mark_;     // under the one shown
  int tab_w_, head_h_;
  lv_obj_t* lights_box_;
  Tile light_row_[7];
  lv_obj_t* turn_[4];  // the indicators on the car's drawing
  lv_obj_t* lamp_[4][2];
  lv_obj_t* lights_status_;
  int row_x_, row_y_, row_dy_, row_w_, row_h_;
  unsigned lamps_lit_;
  lv_obj_t* flap_box_;
  Tile flap_row_[3];
  lv_obj_t* flap_status_;
  lv_obj_t* flap_now_;
  int frow_x_, frow_y_, frow_dy_, frow_w_, frow_h_;
  enum { kLeds = 30 };
  lv_obj_t* dash_box_;
  lv_obj_t* led_[kLeds];
  uint32_t led_color_[kLeds];
  lv_obj_t* dash_gear_;
  lv_obj_t* dash_gear_box_;
  lv_obj_t* dash_rev_;
  int rev_edit_shown_;
  Tile dash_p_[4], dash_t_[4], dash_low_[5];
  float rpm_shown_;
  uint64_t rpm_ms_;
  lv_obj_t* flash_box_;
  bool flash_on_;
  bool safety_on_;
  bool safety_bright_;
  lv_obj_t* safety_plate_;
  lv_obj_t* safety_frame_[4];
  int page_shown_;
  lv_obj_t* laps_cell_[kLapRows][kLapCols];
  void bar(int i, int x, int w);
  lv_point_precise_t points_[kMapPoints + 1];
  unsigned map_generation_;
  size_t map_count_;
  float map_scale_, map_ox_, map_oy_;
  int map_x_, map_y_, map_w_, map_h_;
  int g_cx_, g_cy_, g_r_;
  float g_peak_;
};

}  // namespace track

#endif
