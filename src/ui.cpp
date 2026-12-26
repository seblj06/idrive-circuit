// SPDX-License-Identifier: MPL-2.0
#include "ui.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "nbt/ui/draw.hpp"

extern "C" {
extern const lv_font_t track_fonts_latin_18;
extern const lv_font_t track_fonts_latin_24;
extern const lv_font_t track_fonts_latin_28;
extern const lv_font_t track_fonts_latin_36;
extern const lv_font_t track_fonts_latin_48;
extern const lv_font_t track_fonts_numbers_64;
extern const lv_font_t track_fonts_numbers_104;
extern const lv_font_t track_fonts_numbers_112;
extern const lv_font_t track_fonts_gear_200;
}

namespace track {

namespace {

/* A race dash: black, flat panels with a hairline edge, one red for the
 * frame; colour otherwise only says something (state, best, gap). */
const uint32_t kBack = 0x000000, kTile = 0x0D1014, kEdge = 0x262E38, kHead = 0x08090C;
const uint32_t kMuted = 0x8C98A8, kText = 0xFFFFFF;
const uint32_t kRed = 0xE10600;      // the frame's accent
const uint32_t kAccent = 0x2F8CFF;   // the car, the steering
const uint32_t kWarn = 0xB86100, kAlert = 0xC0271E;
const uint32_t kGood = 0x2FD06A, kBad = 0xFF5A4D, kTrackLine = 0xE6EBF0;
const uint32_t kBest = 0xC77DFF;     // the best lap, as timing screens show it
const uint32_t kFine = 0x116B38, kEdit = 0x1E5FB8;  // a tile in its target; one being set
const uint32_t kGrid = 0x1A2028;
const uint32_t kSeriesColor[History::kSeries] = {0xFF9F1C, 0x2F8CFF, 0x2FD06A,
                                                 0x2F8CFF, 0xFF9F1C, 0x2FD06A, 0xE05CFF};

/* A flat panel: a hairline edge, corners barely eased. */
lv_obj_t* panel(lv_obj_t* parent, int x, int y, int w, int h, int radius) {
  lv_obj_t* box = nbt::ui::draw::box(parent, x, y, w, h, kTile, LV_OPA_COVER, radius);
  if (box) {
    lv_obj_set_style_border_width(box, 1, 0);
    lv_obj_set_style_border_color(box, lv_color_hex(kEdge), 0);
    lv_obj_set_style_border_opa(box, LV_OPA_COVER, 0);
  }
  return box;
}

lv_obj_t* text(lv_obj_t* parent, const lv_font_t* font, uint32_t color, int x, int y, int w,
               lv_text_align_t align, const char* initial) {
  lv_obj_t* label = lv_label_create(parent);
  if (!label) return NULL;
  lv_obj_remove_style_all(label);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
  lv_obj_set_style_text_align(label, align, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_CLIP);
  lv_obj_set_pos(label, x, y);
  lv_obj_set_size(label, w, lv_font_get_line_height(font));
  lv_label_set_text(label, initial);
  return label;
}

/* A panel's caption: a red tick, then its name. */
lv_obj_t* caption(lv_obj_t* parent, const lv_font_t* font, int x, int y, int w, int tick, const char* name) {
  const int lh = lv_font_get_line_height(font);
  nbt::ui::draw::box(parent, x, y + lh / 6, tick, lh - lh / 3, kRed, LV_OPA_COVER, 0);
  return text(parent, font, kMuted, x + 3 * tick, y, w - 3 * tick, LV_TEXT_ALIGN_LEFT, name);
}

void set_text(lv_obj_t* label, const char* value) {
  if (label && strcmp(lv_label_get_text(label), value) != 0) lv_label_set_text(label, value);
}

void set_color(lv_obj_t* label, uint32_t color) {
  if (!label) return;
  const lv_color_t c = lv_color_hex(color);
  if (!lv_color_eq(lv_obj_get_style_text_color(label, LV_PART_MAIN), c)) {
    lv_obj_set_style_text_color(label, c, 0);
  }
}

void move(lv_obj_t* obj, int x, int y) {
  if (obj && (lv_obj_get_x_aligned(obj) != x || lv_obj_get_y_aligned(obj) != y)) {
    lv_obj_set_pos(obj, x, y);
  }
}

void show(lv_obj_t* obj, bool on) {
  if (!obj) return;
  if (lv_obj_is_hidden(obj) == on) lv_obj_set_hidden(obj, !on);
}

/* 83456 -> "1:23.45" (hundredths) or "1:23.4" (tenths). */
void lap_text(char* out, size_t size, uint32_t ms, bool hundredths) {
  const unsigned minutes = ms / 60000, seconds = (ms / 1000) % 60;
  if (hundredths) {
    snprintf(out, size, "%u:%02u.%02u", minutes, seconds, (ms % 1000) / 10);
  } else {
    snprintf(out, size, "%u:%02u.%u", minutes, seconds, (ms % 1000) / 100);
  }
}

/* 0 fine, 1 orange, 2 red: `value` against a maximum, orange `margin` below. */
int over(float value, float max, float margin) {
  return value >= max ? 2 : value >= max - margin ? 1 : 0;
}

}  // namespace

Screen::Screen()
    : w_(0), h_(0), map_box_(NULL), map_line_(NULL), car_(NULL), start_(NULL), map_title_(NULL),
      map_status_(NULL), record_(NULL), g_dot_(NULL), g_lat_(NULL), g_long_(NULL), g_max_(NULL),
      lap_title_(NULL), lap_time_(NULL), delta_(NULL), banner_box_(NULL), banner_(NULL),
      test_box_(NULL), sprint_state_(NULL), sprint_100_(NULL), sprint_200_(NULL), brake_(NULL),
      drive_box_(NULL), laps_box_(NULL), bar_full_(0), laps_head_(NULL),
      rc_box_(NULL), rc_state_(NULL), rc_count_(NULL), rc_port_(NULL), rc_stream_(NULL),
      graph_box_(NULL), graph_generation_(0), plot_w_(0), plot_h_(0),
      tyre_x_(0), tyre_y_(0), tyre_dx_(0), tyre_dy_(0), tyre_w_(0), tyre_h_(0),
      tab_mark_(NULL), tab_w_(0), head_h_(0), lights_box_(NULL), lights_status_(NULL),
      row_x_(0), row_y_(0), row_dy_(0), row_w_(0), row_h_(0), lamps_lit_(0),
      flap_box_(NULL), flap_status_(NULL), flap_now_(NULL), frow_x_(0), frow_y_(0), frow_dy_(0), frow_w_(0),
      frow_h_(0), dash_box_(NULL), dash_gear_(NULL), dash_gear_box_(NULL), dash_rev_(NULL), rev_edit_shown_(-1), rpm_shown_(0), rpm_ms_(0), flash_box_(NULL), flash_on_(false), safety_on_(false), safety_bright_(false), safety_plate_(NULL), page_shown_(0),
      map_generation_(0), map_count_(0), map_scale_(1), map_ox_(0), map_oy_(0), map_x_(0),
      map_y_(0), map_w_(0), map_h_(0), g_cx_(0), g_cy_(0), g_r_(0), g_peak_(0) {
  memset(probes_, 0, sizeof(probes_));
  memset(safety_frame_, 0, sizeof(safety_frame_));
  memset(&gearbox_, 0, sizeof(gearbox_));
  memset(bar_fill_, 0, sizeof(bar_fill_));
  memset(bar_value_, 0, sizeof(bar_value_));
  memset(bar_x_, 0, sizeof(bar_x_));
  memset(bar_w_, 0, sizeof(bar_w_));
  memset(drive_, 0, sizeof(drive_));
  memset(wheels_, 0, sizeof(wheels_));
  memset(laps_cell_, 0, sizeof(laps_cell_));
  memset(rc_net_, 0, sizeof(rc_net_));
  memset(tabs_, 0, sizeof(tabs_));
  memset(light_row_, 0, sizeof(light_row_));
  memset(turn_, 0, sizeof(turn_));
  memset(flap_row_, 0, sizeof(flap_row_));
  memset(led_, 0, sizeof(led_));
  memset(led_color_, 0, sizeof(led_color_));
  memset(dash_p_, 0, sizeof(dash_p_));
  memset(dash_t_, 0, sizeof(dash_t_));
  memset(dash_low_, 0, sizeof(dash_low_));
  memset(lamp_, 0, sizeof(lamp_));
  memset(graph_line_, 0, sizeof(graph_line_));
  memset(graph_now_, 0, sizeof(graph_now_));
  memset(graph_top_, 0, sizeof(graph_top_));
  memset(graph_low_, 0, sizeof(graph_low_));
  memset(graph_points_, 0, sizeof(graph_points_));
  memset(&last_, 0, sizeof(last_));
  memset(&best_, 0, sizeof(best_));
  memset(tyres_, 0, sizeof(tyres_));
  memset(temps_, 0, sizeof(temps_));
  memset(small_, 0, sizeof(small_));
  memset(points_, 0, sizeof(points_));
}

/* The layout is laid out for 1280 x 480 and scaled to the panel. */
int Screen::p(int v) const { return (v * w_ + 640) / 1280; }

Screen::Tile Screen::tile(lv_obj_t* parent, int x, int y, int w, int h, const char* name,
                          const char* unit, const lv_font_t* value_font,
                          const lv_font_t* name_font) {
  Tile t;
  t.level = 0;
  t.box = panel(parent, p(x), p(y), p(w), p(h), p(3));
  const int edge = p(5);
  t.stripe = nbt::ui::draw::box(t.box, 0, 0, edge, p(h), kEdge, LV_OPA_COVER, 0);
  const int pad = p(12);
  const int name_h = lv_font_get_line_height(name_font);
  const int value_h = lv_font_get_line_height(value_font);
  t.name = text(t.box, name_font, kMuted, edge + pad, p(7), p(w) - edge - 2 * pad, LV_TEXT_ALIGN_LEFT, name);
  t.unit = text(t.box, name_font, kMuted, edge + pad, p(7), p(w) - edge - 2 * pad, LV_TEXT_ALIGN_RIGHT, unit);
  const int value_y = p(7) + name_h + (p(h) - p(7) - name_h - value_h) / 2;
  t.value = text(t.box, value_font, kText, edge, value_y, p(w) - edge, LV_TEXT_ALIGN_CENTER, "--");
  return t;
}

/* 0 as it is, 1 orange, 2 red, 3 green (in its target), 4 blue (being set). */
void Screen::level(Tile* t, int level) {
  if (!t->box || t->level == level) return;
  t->level = level;
  static const uint32_t fills[5] = {kTile, kWarn, kAlert, kFine, kEdit};
  static const uint32_t edges[5] = {kEdge, 0xFFB020, 0xFF6A5C, kGood, 0x7DB8FF};
  lv_obj_set_style_bg_color(t->box, lv_color_hex(fills[level]), 0);
  lv_obj_set_style_border_color(t->box, lv_color_hex(level ? edges[level] : kEdge), 0);
  if (t->stripe) lv_obj_set_style_bg_color(t->stripe, lv_color_hex(edges[level]), 0);
  const uint32_t label = level ? kText : kMuted;
  set_color(t->name, label);
  set_color(t->unit, label);
}

void Screen::build(lv_obj_t* screen, int width, int height) {
  w_ = width;
  h_ = height;
  lv_obj_clean(screen);
  lv_obj_remove_style_all(screen);
  lv_obj_set_style_bg_color(screen, lv_color_hex(kBack), 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_set_scrollable(screen, false);

  const lv_font_t* f18 = &track_fonts_latin_18;
  const lv_font_t* f24 = &track_fonts_latin_24;
  const lv_font_t* f28 = &track_fonts_latin_28;
  const lv_font_t* f36 = &track_fonts_latin_36;
  const lv_font_t* f48 = &track_fonts_latin_48;
  const lv_font_t* n64 = &track_fonts_numbers_64;
  const lv_font_t* n112 = &track_fonts_numbers_112;
  const lv_font_t* n200 = &track_fonts_gear_200;
  const lv_font_t* n104 = &track_fonts_numbers_104;
  const int rad = p(3), tick = p(4);
  // Under the header (36): the pages from 44 to 472, 8 from the sides.
  const int lx0 = 8, lw0 = 396;

  // --- Left: the map ---
  map_box_ = panel(screen, p(lx0), p(44), p(lw0), p(288), rad);
  map_title_ = caption(map_box_, f18, p(12), p(8), p(250), tick, "CIRCUIT");
  record_ = text(map_box_, f18, kMuted, p(184), p(8), p(200), LV_TEXT_ALIGN_RIGHT, "");
  map_status_ = text(map_box_, f18, kMuted, p(12), p(288) - p(8) - lv_font_get_line_height(f18),
                     p(372), LV_TEXT_ALIGN_LEFT, "");
  map_x_ = p(20);
  map_y_ = p(40);
  map_w_ = p(lw0) - 2 * p(20);
  map_h_ = p(288) - p(40) - p(40);
  map_line_ = lv_line_create(map_box_);
  if (map_line_) {
    lv_obj_remove_style_all(map_line_);
    lv_obj_set_pos(map_line_, 0, 0);
    lv_obj_set_size(map_line_, p(lw0), p(288));
    lv_obj_set_style_line_width(map_line_, p(4), 0);
    lv_obj_set_style_line_color(map_line_, lv_color_hex(kTrackLine), 0);
    lv_obj_set_style_line_rounded(map_line_, true, 0);
    lv_line_set_points(map_line_, points_, 0);
  }
  start_ = nbt::ui::draw::box(map_box_, 0, 0, p(12), p(12), kRed, LV_OPA_COVER, 0);
  car_ = nbt::ui::draw::box(map_box_, 0, 0, p(18), p(18), kAccent, LV_OPA_COVER, p(9));
  if (car_) {
    lv_obj_set_style_border_width(car_, 2, 0);
    lv_obj_set_style_border_color(car_, lv_color_hex(kText), 0);
    lv_obj_set_style_border_opa(car_, LV_OPA_COVER, 0);
  }
  show(start_, false);
  show(car_, false);

  // --- Left: the g meter ---
  const int gh = 134;
  lv_obj_t* g_box = panel(screen, p(lx0), p(338), p(lw0), p(gh), rad);
  g_r_ = p(54);
  g_cx_ = p(14) + g_r_;
  g_cy_ = p(gh) / 2;
  lv_obj_t* ring = nbt::ui::draw::box(g_box, g_cx_ - g_r_, g_cy_ - g_r_, 2 * g_r_, 2 * g_r_,
                                      kBack, LV_OPA_COVER, g_r_);
  if (ring) {
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(0x55606E), 0);
    lv_obj_set_style_border_opa(ring, LV_OPA_COVER, 0);
  }
  lv_obj_t* half = nbt::ui::draw::box(g_box, g_cx_ - g_r_ / 2, g_cy_ - g_r_ / 2, g_r_, g_r_, kBack,
                                      LV_OPA_TRANSP, g_r_ / 2);
  if (half) {
    lv_obj_set_style_radius(half, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(half, 1, 0);
    lv_obj_set_style_border_color(half, lv_color_hex(kEdge), 0);
    lv_obj_set_style_border_opa(half, LV_OPA_COVER, 0);
  }
  nbt::ui::draw::box(g_box, g_cx_ - g_r_, g_cy_, 2 * g_r_, 1, kEdge, LV_OPA_COVER, 0);
  nbt::ui::draw::box(g_box, g_cx_, g_cy_ - g_r_, 1, 2 * g_r_, kEdge, LV_OPA_COVER, 0);
  g_dot_ = nbt::ui::draw::box(g_box, g_cx_ - p(8), g_cy_ - p(8), p(16), p(16), kRed,
                              LV_OPA_COVER, p(8));
  const int gx = p(140), gw = p(lw0) - gx - p(14);
  text(g_box, f18, kMuted, gx, p(14), p(70), LV_TEXT_ALIGN_LEFT, "G LAT");
  text(g_box, f18, kMuted, gx, p(56), p(80), LV_TEXT_ALIGN_LEFT, "G LONG");
  text(g_box, f18, kMuted, gx, p(100), p(70), LV_TEXT_ALIGN_LEFT, "MAX");
  g_lat_ = text(g_box, f36, kText, gx + p(80), p(4), gw - p(80), LV_TEXT_ALIGN_RIGHT, "--");
  g_long_ = text(g_box, f36, kText, gx + p(80), p(46), gw - p(80), LV_TEXT_ALIGN_RIGHT, "--");
  g_max_ = text(g_box, f28, kMuted, gx + p(80), p(92), gw - p(80), LV_TEXT_ALIGN_RIGHT, "--");

  // --- Middle: the lap ---
  const int cx = 412, cw = 456;
  lap_title_ = text(screen, f24, kMuted, p(cx), p(42), p(cw), LV_TEXT_ALIGN_CENTER, "TOUR");
  lap_time_ = text(screen, n112, kText, p(cx), p(66), p(cw), LV_TEXT_ALIGN_CENTER, "0:00.0");
  delta_ = text(screen, n64, kMuted, p(cx), p(188), p(cw), LV_TEXT_ALIGN_CENTER, "");
  last_ = tile(screen, cx, 268, 225, 96, "DERNIER", "", f48, f18);
  best_ = tile(screen, cx + 231, 268, 225, 96, "MEILLEUR", "", f48, f18);
  set_color(best_.value, kBest);
  if (best_.stripe) lv_obj_set_style_bg_color(best_.stripe, lv_color_hex(kBest), 0);
  small_[0] = tile(screen, cx, 370, 148, 102, "CARBU.", "L", f36, f18);
  small_[1] = tile(screen, cx + 154, 370, 148, 102, "BATT.", "V", f36, f18);
  small_[2] = tile(screen, cx + 308, 370, 148, 102, "EXT.", "\xC2\xB0""C", f36, f18);

  // --- Right: tyres, then temperatures ---
  const int rx = 876;
  static const char* const tyre_names[kTyres] = {"AV G", "AV D", "AR G", "AR D"};
  tyre_x_ = p(rx);
  tyre_y_ = p(44);
  tyre_dx_ = p(201);
  tyre_dy_ = p(90);
  tyre_w_ = p(195);
  tyre_h_ = p(84);
  for (int i = 0; i < kTyres; ++i) {
    tyres_[i] = tile(screen, rx + (i % 2) * 201, 44 + (i / 2) * 90, 195, 84, tyre_names[i], "bar",
                     f48, f18);
  }
  static const char* const temp_names[kTemps] = {"HUILE", "EAU", "BOITE", "ADMISSION"};
  for (int i = 0; i < kTemps; ++i) {
    temps_[i] = tile(screen, rx + (i % 2) * 201, 226 + (i / 2) * 126, 195, 120, temp_names[i],
                     "\xC2\xB0""C", n64, f18);
  }

  // --- A notice over the times ---
  banner_box_ = nbt::ui::draw::box(screen, p(cx), p(164), p(cw), p(96), 0x14181E, LV_OPA_COVER, rad);
  if (banner_box_) {
    lv_obj_set_style_border_width(banner_box_, 2, 0);
    lv_obj_set_style_border_color(banner_box_, lv_color_hex(kRed), 0);
    lv_obj_set_style_border_opa(banner_box_, LV_OPA_COVER, 0);
    banner_ = lv_label_create(banner_box_);
    if (banner_) {
      lv_obj_remove_style_all(banner_);
      lv_obj_set_style_text_font(banner_, f28, 0);
      lv_obj_set_style_text_color(banner_, lv_color_hex(kText), 0);
      lv_obj_set_style_text_align(banner_, LV_TEXT_ALIGN_CENTER, 0);
      lv_label_set_long_mode(banner_, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_width(banner_, p(cw) - p(24));
      lv_label_set_text(banner_, "");
      lv_obj_center(banner_);
    }
  }
  show(banner_box_, false);

  map_generation_ = 0;
  map_count_ = 0;

  // --- The engine page, over all of it; hidden until asked for ---
  test_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (test_box_) {
    lv_obj_t* left = panel(test_box_, p(lx0), p(44), p(lw0), p(428), rad);
    const int lx = p(16), lw = p(lw0) - 2 * p(16);
    caption(left, f18, lx, p(12), p(240), tick, "ACC\xC3\x89L\xC3\x89RATION");
    sprint_state_ = text(left, f18, kMuted, lx, p(12), lw, LV_TEXT_ALIGN_RIGHT, "");
    text(left, f24, kMuted, lx, p(66), p(170), LV_TEXT_ALIGN_LEFT, "0-100");
    sprint_100_ = text(left, f48, kText, lx + p(120), p(46), lw - p(120), LV_TEXT_ALIGN_RIGHT, "--");
    nbt::ui::draw::box(left, lx, p(112), lw, 1, kEdge, LV_OPA_COVER, 0);
    text(left, f24, kMuted, lx, p(138), p(170), LV_TEXT_ALIGN_LEFT, "100-200");
    sprint_200_ = text(left, f48, kText, lx + p(120), p(118), lw - p(120), LV_TEXT_ALIGN_RIGHT, "--");
    caption(left, f18, lx, p(212), p(240), tick, "FREINAGE");
    text(left, f24, kMuted, lx, p(266), p(170), LV_TEXT_ALIGN_LEFT, "PRESSION");
    brake_ = text(left, f48, kText, lx + p(120), p(246), lw - p(120), LV_TEXT_ALIGN_RIGHT, "--");
    text(left, f18, kMuted, lx, p(372), lw, LV_TEXT_ALIGN_LEFT, "Suralim., p\xC3\xA9""dale, sens du volant :");
    text(left, f18, kMuted, lx, p(396), lw, LV_TEXT_ALIGN_LEFT, "\xC3\xA0 confirmer");
    gearbox_ = tile(test_box_, 412, 44, 282, 138, "BOITE \xC2\xB0\x43", "", f48, f18);
    static const char* const names[kProbes] = {"HUILE bar", "SURALIM. bar", "REGIME tr/min",
                                               "PEDALE %",  "VOLANT \xC2\xB0", "LAMBDA",
                                               "AVANCE \xC2\xB0", "RAMPE bar"};
    for (int i = 0; i < kProbes; ++i) {
      const int k = i + 1;
      probes_[i] = tile(test_box_, 412 + (k % 3) * 288, 44 + (k / 3) * 144, 282, 138, names[i], "...",
                        f48, f18);
    }
    show(test_box_, false);
  }

  // --- The driving page ---
  drive_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (drive_box_) {
    lv_obj_t* left = panel(drive_box_, p(lx0), p(44), p(lw0), p(428), rad);
    const int lx = p(16), lw = p(lw0) - 2 * p(16);
    bar_full_ = lw;
    caption(left, f18, lx, p(12), p(240), tick, "COMMANDES");
    static const char* const bars[3] = {"GAZ", "FREIN", "VOLANT"};
    static const uint32_t colors[3] = {kGood, kRed, kAccent};
    for (int i = 0; i < 3; ++i) {
      const int y = 58 + i * 108;
      text(left, f24, kMuted, lx, p(y), p(170), LV_TEXT_ALIGN_LEFT, bars[i]);
      bar_value_[i] = text(left, f24, kText, lx + p(150), p(y), lw - p(150), LV_TEXT_ALIGN_RIGHT, "--");
      lv_obj_t* back = nbt::ui::draw::box(left, lx, p(y + 36), lw, p(34), kBack, LV_OPA_COVER, 0);
      if (back) {
        lv_obj_set_style_border_width(back, 1, 0);
        lv_obj_set_style_border_color(back, lv_color_hex(kEdge), 0);
        lv_obj_set_style_border_opa(back, LV_OPA_COVER, 0);
      }
      bar_fill_[i] = nbt::ui::draw::box(back, 0, 0, 1, p(34), colors[i], LV_OPA_COVER, 0);
      // Quarter marks; the steering's middle.
      for (int q = 1; q < 4; ++q) {
        nbt::ui::draw::box(left, lx + lw * q / 4, p(y + 72), 1, p(i == 2 && q == 2 ? 10 : 5), 0x55606E,
                           LV_OPA_COVER, 0);
      }
      bar_x_[i] = 0;
      bar_w_[i] = 1;
      show(bar_fill_[i], false);
    }
    text(left, f18, kMuted, lx, p(396), lw, LV_TEXT_ALIGN_LEFT, "\xC3\x89""chelles \xC3\xA0 confirmer");
    static const char* const values[4] = {"RAPPORT", "REGIME tr/min", "COUPLE Nm", "CONSO l/h"};
    for (int i = 0; i < 4; ++i) {
      drive_[i] = tile(drive_box_, 412 + (i % 2) * 218, 44 + (i / 2) * 217, 212, 211, values[i], "",
                       i == 0 ? n64 : f48, f18);
    }
    static const char* const corners[4] = {"AV G km/h", "AV D km/h", "AR G km/h", "AR D km/h"};
    for (int i = 0; i < 4; ++i) {
      wheels_[i] = tile(drive_box_, 852 + (i % 2) * 212, 44 + (i / 2) * 217, 206, 211, corners[i], "", f48, f18);
    }
    show(drive_box_, false);
  }

  // --- The laps page ---
  laps_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (laps_box_) {
    lv_obj_t* table = panel(laps_box_, p(8), p(44), p(1264), p(428), rad);
    (void)table;
    laps_head_ = text(laps_box_, f18, kMuted, p(330), p(52), p(926), LV_TEXT_ALIGN_RIGHT, "");
    nbt::ui::draw::box(laps_box_, p(24), p(56), tick, p(14), kRed, LV_OPA_COVER, 0);
    text(laps_box_, f18, kMuted, p(24) + 3 * tick, p(52), p(280), LV_TEXT_ALIGN_LEFT, "SESSION");
    static const int xs[kLapCols] = {24, 110, 290, 440, 560, 680, 800, 930};
    static const int ws[kLapCols] = {70, 170, 130, 110, 110, 110, 110, 326};
    static const char* const heads[kLapCols] = {"N\xC2\xB0", "TEMPS", "\xC3\x89\x43\x41RT", "VMAX", "HUILE",
                                                "BOITE", "G LAT", "PNEUS FIN DE TOUR"};
    nbt::ui::draw::box(laps_box_, p(9), p(108), p(1262), 1, kEdge, LV_OPA_COVER, 0);
    for (int r = 1; r < kLapRows; r += 2) {
      nbt::ui::draw::box(laps_box_, p(9), p(112 + r * 36), p(1262), p(36), 0x13171D, LV_OPA_COVER, 0);
    }
    for (int k = 0; k < kLapCols; ++k) {
      text(laps_box_, f18, kMuted, p(xs[k]), p(82), p(ws[k]), k == 0 ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT,
           heads[k]);
      for (int r = 0; r < kLapRows; ++r) {
        laps_cell_[r][k] = text(laps_box_, f24, kText, p(xs[k]), p(115 + r * 36), p(ws[k]),
                                k == 0 ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_RIGHT, "");
      }
    }
    show(laps_box_, false);
  }

  // --- The graphs page: the temperatures, the tyres, a quarter of an hour ---
  graph_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (graph_box_) {
    static const char* const titles[kGraphs] = {"TEMP\xC3\x89RATURES \xC2\xB0\x43", "PNEUS bar"};
    static const char* const names[History::kSeries] = {"HUILE", "EAU", "BOITE", "AV G", "AV D", "AR G", "AR D"};
    plot_w_ = p(530);
    plot_h_ = p(296);
    for (int g = 0; g < kGraphs; ++g) {
      lv_obj_t* box = panel(graph_box_, p(8 + g * 634), p(44), p(630), p(428), rad);
      caption(box, f18, p(14), p(10), p(360), tick, titles[g]);
      text(box, f18, kMuted, p(390), p(10), p(226), LV_TEXT_ALIGN_RIGHT, "15 min");
      lv_obj_t* plot = nbt::ui::draw::box(box, p(80), p(80), plot_w_, plot_h_, kBack, LV_OPA_COVER, 0);
      if (plot) {
        lv_obj_set_style_border_width(plot, 1, 0);
        lv_obj_set_style_border_color(plot, lv_color_hex(kEdge), 0);
        lv_obj_set_style_border_opa(plot, LV_OPA_COVER, 0);
        for (int q = 1; q < 4; ++q) {
          nbt::ui::draw::box(plot, 0, plot_h_ * q / 4, plot_w_, 1, kGrid, LV_OPA_COVER, 0);
        }
        for (int q = 1; q < 3; ++q) {  // every five minutes
          nbt::ui::draw::box(plot, plot_w_ * q / 3, 0, 1, plot_h_, kGrid, LV_OPA_COVER, 0);
        }
      }
      graph_top_[g] = text(box, f18, kMuted, p(4), p(74), p(68), LV_TEXT_ALIGN_RIGHT, "");
      graph_low_[g] = text(box, f18, kMuted, p(4), p(80 + 296 - 18), p(68), LV_TEXT_ALIGN_RIGHT, "");
      text(box, f18, kMuted, p(80), p(384), p(120), LV_TEXT_ALIGN_LEFT, "-15 min");
      text(box, f18, kMuted, p(80 + 530) / 3 + p(54), p(384), p(100), LV_TEXT_ALIGN_LEFT, "-10");
      text(box, f18, kMuted, p(80) + plot_w_ * 2 / 3 - p(20), p(384), p(100), LV_TEXT_ALIGN_LEFT, "-5");
      text(box, f18, kMuted, p(80 + 530 - 160), p(384), p(160), LV_TEXT_ALIGN_RIGHT, "maintenant");
      const int first = g == 0 ? 0 : 3, last = g == 0 ? 3 : 7;
      const int each = g == 0 ? 190 : 148;
      for (int s = first; s < last; ++s) {
        graph_now_[s] = text(box, f24, kText, p(14 + (s - first) * each), p(40), p(each), LV_TEXT_ALIGN_LEFT, names[s]);
        set_color(graph_now_[s], kSeriesColor[s]);
        graph_line_[s] = lv_line_create(plot);
        if (graph_line_[s]) {
          lv_obj_remove_style_all(graph_line_[s]);
          lv_obj_set_pos(graph_line_[s], 0, 0);
          lv_obj_set_size(graph_line_[s], plot_w_, plot_h_);
          lv_obj_set_style_line_width(graph_line_[s], p(3), 0);
          lv_obj_set_style_line_color(graph_line_[s], lv_color_hex(kSeriesColor[s]), 0);
          lv_obj_set_style_line_rounded(graph_line_[s], true, 0);
          lv_line_set_points(graph_line_[s], graph_points_[s], 0);
        }
      }
    }
    show(graph_box_, false);
  }

  // --- The RaceChrono page ---
  rc_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (rc_box_) {
    panel(rc_box_, p(8), p(44), p(1264), p(428), rad);
    const int x = p(28), w = w_ - 2 * p(28);
    caption(rc_box_, f18, x, p(56), p(700), tick, "RACECHRONO DIY \xC2\xB7 FLUX $RC3 EN WI-FI \xC2\xB7 LECTURE SEULE");
    rc_state_ = text(rc_box_, f28, kMuted, x + p(420), p(50), w - p(420), LV_TEXT_ALIGN_RIGHT, "");
    nbt::ui::draw::box(rc_box_, p(9), p(92), p(1262), 1, kEdge, LV_OPA_COVER, 0);
    rc_net_[0] = text(rc_box_, f24, kMuted, x, p(100), w, LV_TEXT_ALIGN_LEFT, "");
    rc_net_[1] = text(rc_box_, f24, kMuted, x, p(128), w, LV_TEXT_ALIGN_LEFT, "");
    text(rc_box_, f24, kText, x, p(162), w, LV_TEXT_ALIGN_LEFT,
         "RaceChrono : Ajouter autre appareil > RaceChrono DIY > TCP/IP, cocher RC2/RC3");
    rc_port_ = text(rc_box_, f24, kMuted, x, p(190), w, LV_TEXT_ALIGN_LEFT, "");
    nbt::ui::draw::box(rc_box_, p(9), p(224), p(1262), 1, kEdge, LV_OPA_COVER, 0);
    static const char* const map[6] = {
        "FLUX 1   Acc X lat\xC3\xA9ral, Y longi.   R\xC3\xA9gime   Digital 2 rapport",
        "A1 volant \xC2\xB0   A2 gaz %   A3 frein bar   A4 vitesse   A5-A8 pressions AVG AVD ARG ARD",
        "A9-A12 temp. pneus AVG AVD ARG ARD   A13 huile   A14 eau   A15 bo\xC3\xAEte",
        "FLUX 2   Digital 2 contact frein   A1 admission   A2 ext.   A3 carburant L   A4 batterie V",
        "A5-A8 vitesses roues AVG AVD ARG ARD   A9 vitesse DSC   A10 couple   A12 l/h",
        "VRAIS NOMS : appareil OBD-II ELM327 Wi-Fi, premier port, PID 0x22C100 (voir le tableau fourni)"};
    for (int i = 0; i < 6; ++i) {
      text(rc_box_, f18, i == 0 || i == 3 ? kText : kMuted, x, p(232 + i * 26 + (i >= 3 ? 8 : 0) + (i == 5 ? 8 : 0)), w,
           LV_TEXT_ALIGN_LEFT, map[i]);
    }
    nbt::ui::draw::box(rc_box_, p(9), p(408), p(1262), 1, kEdge, LV_OPA_COVER, 0);
    rc_stream_ = text(rc_box_, f24, kMuted, x, p(414), w, LV_TEXT_ALIGN_LEFT, "");
    rc_count_ = text(rc_box_, f18, kMuted, x, p(444), w, LV_TEXT_ALIGN_LEFT, "");
    show(rc_box_, false);
  }

  // --- The lamps' page ---
  lights_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (lights_box_) {
    lv_obj_t* left = panel(lights_box_, p(8), p(44), p(520), p(428), rad);
    caption(left, f18, p(16), p(12), p(300), tick, "S\xC3\x89QUENCE");
    static const char* const names[7] = {"AVANT", "ARRI\xC3\x88RE", "CROIS\xC3\x89", "SHOW", "STROBO", "SAFETY CAR", "SAFETY CAR 2"};
    static const char* const what[7] = {"antibrouillards + phares", "position + recul",
                                        "avant et arri\xC3\xA8re", "tout, 8 s", "avant, 6 flashs/s, 5 s",
                                        "warnings, rapide", "avant / arri\xC3\xA8re, touche 4"};
    row_x_ = p(24);
    row_y_ = p(88);
    row_dy_ = p(54);
    row_w_ = p(488);
    row_h_ = p(50);
    for (int i = 0; i < 7; ++i) {
      light_row_[i] = tile(lights_box_, 24, 88 + i * 54, 488, 50, names[i], what[i], f18, f28);
      set_text(light_row_[i].value, "");
      set_color(light_row_[i].name, kText);
    }
    lv_obj_t* right = panel(lights_box_, p(536), p(44), p(736), p(428), rad);
    caption(right, f18, p(16), p(12), p(300), tick, "FEUX");
    // The car from above, its nose up: fog and high beams in front, position and reverse behind.
    const int bx = 70, by = 84, bw = 150, bh = 280;
    lv_obj_t* body = nbt::ui::draw::box(right, p(bx), p(by), p(bw), p(bh), kBack, LV_OPA_COVER, p(26));
    if (body) {
      lv_obj_set_style_border_width(body, 2, 0);
      lv_obj_set_style_border_color(body, lv_color_hex(0x55606E), 0);
      lv_obj_set_style_border_opa(body, LV_OPA_COVER, 0);
    }
    nbt::ui::draw::box(right, p(bx + 22), p(by + 70), p(bw - 44), p(120), kTile, LV_OPA_COVER, p(10));
    static const int ly[4] = {by - 16, by - 34, by + bh + 4, by + bh + 22};  // fog, high, position, reverse
    static const int lw[4] = {30, 44, 44, 30};
    for (int k = 0; k < 4; ++k) {
      for (int side = 0; side < 2; ++side) {
        const int x = side == 0 ? bx + 4 : bx + bw - 4 - lw[k];
        lamp_[k][side] = nbt::ui::draw::box(right, p(x), p(ly[k]), p(lw[k]), p(12), kEdge, LV_OPA_COVER, p(2));
      }
    }
    // The indicators, at the four corners.
    for (int k = 0; k < 4; ++k) {
      turn_[k] = nbt::ui::draw::box(right, p(k % 2 == 0 ? bx - 16 : bx + bw + 4), p(k < 2 ? by + 6 : by + bh - 30),
                                    p(12), p(24), kEdge, LV_OPA_COVER, p(2));
    }
    text(right, f18, kMuted, p(bx - 60), p(by - 60), p(bw + 120), LV_TEXT_ALIGN_CENTER, "AVANT");
    const int tx = p(300), tw = p(736) - tx - p(20);
    lights_status_ = lv_label_create(right);
    if (lights_status_) {
      lv_obj_remove_style_all(lights_status_);
      lv_obj_set_style_text_font(lights_status_, f28, 0);
      lv_obj_set_style_text_color(lights_status_, lv_color_hex(kText), 0);
      lv_label_set_long_mode(lights_status_, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_pos(lights_status_, tx, p(70));
      lv_obj_set_width(lights_status_, tw);
      lv_label_set_text(lights_status_, "");
    }
    nbt::ui::draw::box(right, tx, p(270), tw, 1, kEdge, LV_OPA_COVER, 0);
    text(right, f18, kMuted, tx, p(286), tw, LV_TEXT_ALIGN_LEFT, "Appui molette : lancer / arr\xC3\xAAter");
    text(right, f18, kMuted, tx, p(314), tw, LV_TEXT_ALIGN_LEFT, "OPTION ou toucher : choisir la s\xC3\xA9quence");
    text(right, f18, kMuted, tx, p(358), tw, LV_TEXT_ALIGN_LEFT, "\xC3\x80 l'arr\xC3\xAAt uniquement, sauf SAFETY CAR.");
    text(right, f18, kMuted, tx, p(386), tw, LV_TEXT_ALIGN_LEFT, "Pas sur la voie publique.");
    show(lights_box_, false);
  }

  // --- The exhaust flap's page ---
  flap_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (flap_box_) {
    lv_obj_t* left = panel(flap_box_, p(8), p(44), p(520), p(428), rad);
    caption(left, f18, p(16), p(12), p(300), tick, "CLAPET D'\xC3\x89\x43HAPPEMENT");
    static const char* const names[3] = {"AUTO", "OUVERT", "FERM\xC3\x89"};
    static const char* const what[3] = {"g\xC3\xA9r\xC3\xA9 par le moteur", "maintenu ouvert", "maintenu ferm\xC3\xA9"};
    frow_x_ = p(24);
    frow_y_ = p(92);
    frow_dy_ = p(122);
    frow_w_ = p(488);
    frow_h_ = p(112);
    for (int i = 0; i < 3; ++i) {
      flap_row_[i] = tile(flap_box_, 24, 92 + i * 122, 488, 112, names[i], "", f24, f36);
      set_text(flap_row_[i].value, what[i]);
      lv_obj_set_style_text_align(flap_row_[i].value, LV_TEXT_ALIGN_LEFT, 0);
      lv_obj_set_x(flap_row_[i].value, p(17));
      set_color(flap_row_[i].value, kMuted);
      set_color(flap_row_[i].name, kText);
    }
    lv_obj_t* right = panel(flap_box_, p(536), p(44), p(736), p(428), rad);
    caption(right, f18, p(16), p(12), p(300), tick, "\xC3\x89TAT");
    const int tx = p(28), tw = p(736) - 2 * p(28);
    text(right, f18, kMuted, tx, p(56), tw, LV_TEXT_ALIGN_LEFT, "Derni\xC3\xA8re commande accept\xC3\xA9""e par le moteur");
    flap_now_ = text(right, f48, kText, tx, p(84), tw, LV_TEXT_ALIGN_LEFT, "--");
    flap_status_ = lv_label_create(right);
    if (flap_status_) {
      lv_obj_remove_style_all(flap_status_);
      lv_obj_set_style_text_font(flap_status_, f28, 0);
      lv_obj_set_style_text_color(flap_status_, lv_color_hex(kText), 0);
      lv_label_set_long_mode(flap_status_, LV_LABEL_LONG_MODE_WRAP);
      lv_obj_set_pos(flap_status_, tx, p(168));
      lv_obj_set_width(flap_status_, tw);
      lv_label_set_text(flap_status_, "");
    }
    nbt::ui::draw::box(right, tx, p(270), tw, 1, kEdge, LV_OPA_COVER, 0);
    text(right, f18, kMuted, tx, p(286), tw, LV_TEXT_ALIGN_LEFT,
         "OPTION ou toucher : choisir  \xC2\xB7  Appui molette : envoyer");
    text(right, f18, kMuted, tx, p(330), tw, LV_TEXT_ALIGN_LEFT,
         "Utilisable en roulant. AUTO rend la main au moteur.");
    text(right, f18, kMuted, tx, p(358), tw, LV_TEXT_ALIGN_LEFT,
         "Respecter les limites de bruit (circuit, voie publique).");
    show(flap_box_, false);
  }

  // --- The dash, read at a glance on the track: rev lights from both ends to
  // the middle, the gear between the tyres' pressures and temperatures, the
  // car's temperatures and its fuel below. No timing here. ---
  dash_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, kBack, LV_OPA_COVER, 0);
  if (dash_box_) {
    for (int j = 0; j < kLeds; ++j) {
      led_[j] = nbt::ui::draw::box(dash_box_, p(12 + j * 42), p(44), p(38), p(26), kGrid, LV_OPA_COVER, p(3));
      led_color_[j] = kGrid;
    }
    static const char* const corners[4] = {"AV G", "AV D", "AR G", "AR D"};
    for (int i = 0; i < 4; ++i) {
      dash_p_[i] = tile(dash_box_, 8 + (i % 2) * 245, 78 + (i / 2) * 132, 239, 126, corners[i], "bar", n104, f24);
      dash_t_[i] = tile(dash_box_, 788 + (i % 2) * 245, 78 + (i / 2) * 132, 239, 126, corners[i], "\xC2\xB0\x43", n104, f24);
    }
    dash_gear_box_ = panel(dash_box_, p(500), p(78), p(280), p(258), rad);
    if (dash_gear_box_) {
      lv_obj_set_style_border_width(dash_gear_box_, 2, 0);
      lv_obj_set_style_border_color(dash_gear_box_, lv_color_hex(0x55606E), 0);
      dash_gear_ = text(dash_gear_box_, n200, kText, 0, p(16), p(280), LV_TEXT_ALIGN_CENTER, "-");
      // The rev limit under the gear; a finger on the panel sets it.
      dash_rev_ = text(dash_gear_box_, f28, kMuted, 0, p(258) - lv_font_get_line_height(f28) - p(12), p(280),
                       LV_TEXT_ALIGN_CENTER, "");
    }
    static const char* const low[5] = {"HUILE", "EAU", "BOITE", "ADMISSION", "CARBU."};
    static const char* const low_unit[5] = {"\xC2\xB0\x43", "\xC2\xB0\x43", "\xC2\xB0\x43", "\xC2\xB0\x43", "L"};
    for (int i = 0; i < 5; ++i) {
      dash_low_[i] = tile(dash_box_, 8 + i * 254, 342, 248, 130, low[i], low_unit[i], n104, f24);
    }
    show(dash_box_, false);
  }

  // --- The header, over every page: the pages' names, the one shown marked ---
  head_h_ = p(36);
  tab_w_ = w_ / kTabs;
  lv_obj_t* head = nbt::ui::draw::box(screen, 0, 0, w_, head_h_, kHead, LV_OPA_COVER, 0);
  if (head) {
    static const char* const pages[9] = {"DASH", "CIRCUIT", "MOTEUR", "PILOTAGE", "TOURS", "GRAPHES", "R.CHRONO", "FEUX", "CLAPET"};
    nbt::ui::draw::box(head, 0, head_h_ - 1, w_, 1, kEdge, LV_OPA_COVER, 0);
    const int lh = lv_font_get_line_height(f18);
    for (int i = 0; i < kTabs; ++i) {
      if (i) nbt::ui::draw::box(head, i * tab_w_, p(10), 1, head_h_ - p(20), kEdge, LV_OPA_COVER, 0);
      tabs_[i] = text(head, f18, kMuted, i * tab_w_, (head_h_ - lh) / 2, tab_w_, LV_TEXT_ALIGN_CENTER,
                      pages[i]);
    }
    tab_mark_ = nbt::ui::draw::box(head, 0, head_h_ - p(4), tab_w_, p(4), kRed, LV_OPA_COVER, 0);
  }

  // --- The safety car's sign, on every page: an amber frame and a plate ---
  {
    const int t = p(6);
    const int at[4][4] = {{0, 0, w_, t}, {0, h_ - t, w_, t}, {0, 0, t, h_}, {w_ - t, 0, t, h_}};
    for (int i = 0; i < 4; ++i) {
      safety_frame_[i] = nbt::ui::draw::box(screen, at[i][0], at[i][1], at[i][2], at[i][3], 0xFFA000, LV_OPA_COVER, 0);
      show(safety_frame_[i], false);
    }
    // The plate sits on the lamps' tab, where it hides no value.
    safety_plate_ = nbt::ui::draw::box(screen, w_ * 7 / 9 + p(2), p(6), w_ / 9 - p(4), p(28), 0xFFA000, LV_OPA_COVER, p(5));
    if (safety_plate_) {
      lv_obj_t* text = lv_label_create(safety_plate_);
      if (text) {
        lv_obj_remove_style_all(text);
        lv_obj_set_style_text_font(text, f18, 0);
        lv_obj_set_style_text_color(text, lv_color_hex(0x000000), 0);
        lv_label_set_text(text, "SAFETY CAR");
        lv_obj_center(text);
      }
      show(safety_plate_, false);
    }
  }

  // --- The rev limit's flash, over everything ---
  flash_box_ = nbt::ui::draw::box(screen, 0, 0, w_, h_, 0xFF1408, LV_OPA_90, 0);
  show(flash_box_, false);
  flash_on_ = false;
}

/* The path fitted into the map's box, north up; at most kMapPoints of it. */
void Screen::map(const Lap& lap) {
  if (!map_line_) return;
  const Pt* path = NULL;
  const size_t n = lap.path(&path);
  if (lap.generation() != map_generation_ || n != map_count_) {
    map_generation_ = lap.generation();
    map_count_ = n;
    const Pt pos = lap.position();
    float min_x = pos.x, max_x = pos.x, min_y = pos.y, max_y = pos.y;
    for (size_t i = 0; i < n; ++i) {
      if (path[i].x < min_x) min_x = path[i].x;
      if (path[i].x > max_x) max_x = path[i].x;
      if (path[i].y < min_y) min_y = path[i].y;
      if (path[i].y > max_y) max_y = path[i].y;
    }
    if (lap.has_line()) {
      const Pt l = lap.line();
      if (l.x < min_x) min_x = l.x;
      if (l.x > max_x) max_x = l.x;
      if (l.y < min_y) min_y = l.y;
      if (l.y > max_y) max_y = l.y;
    }
    float span_x = max_x - min_x, span_y = max_y - min_y;
    if (span_x < 60) span_x = 60;  // never closer than a 60 m view
    if (span_y < 60) span_y = 60;
    const float sx = static_cast<float>(map_w_) / span_x, sy = static_cast<float>(map_h_) / span_y;
    map_scale_ = sx < sy ? sx : sy;
    map_ox_ = (min_x + max_x) / 2;
    map_oy_ = (min_y + max_y) / 2;

    const size_t step = n / kMapPoints + 1;
    size_t count = 0;
    for (size_t i = 0; i < n && count < kMapPoints; i += step) {
      points_[count].x = map_x_ + map_w_ / 2 +
                         static_cast<int32_t>(lroundf((path[i].x - map_ox_) * map_scale_));
      points_[count].y = map_y_ + map_h_ / 2 -
                         static_cast<int32_t>(lroundf((path[i].y - map_oy_) * map_scale_));
      ++count;
    }
    if (lap.has_outline() && count >= 3) points_[count++] = points_[0];  // closed
    lv_line_set_points(map_line_, points_, static_cast<uint32_t>(count >= 2 ? count : 0));
  }
  const int half_w = map_x_ + map_w_ / 2, half_h = map_y_ + map_h_ / 2;
  if (lap.has_fix()) {
    const Pt pos = lap.position();
    int x = half_w + static_cast<int>(lroundf((pos.x - map_ox_) * map_scale_));
    int y = half_h - static_cast<int>(lroundf((pos.y - map_oy_) * map_scale_));
    // Kept in the box while the view catches up.
    if (x < map_x_) x = map_x_;
    if (x > map_x_ + map_w_) x = map_x_ + map_w_;
    if (y < map_y_) y = map_y_;
    if (y > map_y_ + map_h_) y = map_y_ + map_h_;
    move(car_, x - p(9), y - p(9));
  }
  show(car_, lap.has_fix());
  if (lap.has_line()) {
    const Pt l = lap.line();
    move(start_, half_w + static_cast<int>(lroundf((l.x - map_ox_) * map_scale_)) - p(6),
         half_h - static_cast<int>(lroundf((l.y - map_oy_) * map_scale_)) - p(6));
  }
  show(start_, lap.has_line());
}

void Screen::update(const Store& store, const Lap& lap, const Limits& limits,
                    const Status& status, uint64_t now_ms) {
  char buf[48];
  float v = 0;

  // --- The map ---
  map(lap);
  set_text(map_status_, status.source ? status.source : "");
  if (lap.record_ms()) {
    char t[16];
    lap_text(t, sizeof(t), lap.record_ms(), true);
    snprintf(buf, sizeof(buf), "RECORD %s", t);
    set_text(record_, buf);
  } else {
    set_text(record_, lap.has_line() ? "" : "SANS LIGNE");
  }

  // --- The g meter ---
  float lat = 0, lon = 0;
  const bool has_lat = store.get(kAccLat, now_ms, 2000, &lat);
  const bool has_long = store.get(kAccLong, now_ms, 2000, &lon);
  if (has_lat && has_long) {
    snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(fabsf(lat)));
    set_text(g_lat_, buf);
    snprintf(buf, sizeof(buf), "%+.2f", static_cast<double>(lon));
    set_text(g_long_, buf);
    const float total = sqrtf(lat * lat + lon * lon);
    if (total > g_peak_ && total < 4.0f) g_peak_ = total;
    snprintf(buf, sizeof(buf), "%.2f g", static_cast<double>(g_peak_));
    set_text(g_max_, buf);
    // Full scale 1.5 g; the dot moves where the driver is pushed.
    float dx = -lat / 1.5f, dy = lon / 1.5f;
    const float len = sqrtf(dx * dx + dy * dy);
    if (len > 1) {
      dx /= len;
      dy /= len;
    }
    move(g_dot_, g_cx_ + static_cast<int>(dx * static_cast<float>(g_r_)) - p(8),
         g_cy_ + static_cast<int>(dy * static_cast<float>(g_r_)) - p(8));
  } else {
    set_text(g_lat_, "--");
    set_text(g_long_, "--");
    move(g_dot_, g_cx_ - p(8), g_cy_ - p(8));
  }

  // --- The lap ---
  if (status.shown_lap_ms) {
    lap_text(buf, sizeof(buf), status.shown_lap_ms, true);
    set_text(lap_time_, buf);
    snprintf(buf, sizeof(buf), "TOUR %d", lap.laps());
    set_text(lap_title_, buf);
    const bool is_best = lap.best_ms() && status.shown_lap_ms <= lap.best_ms();
    set_color(lap_time_, is_best ? kBest : kText);
  } else if (lap.timing()) {
    lap_text(buf, sizeof(buf), lap.elapsed(now_ms), false);
    set_text(lap_time_, buf);
    snprintf(buf, sizeof(buf), "TOUR %d", lap.laps() + 1);
    set_text(lap_title_, buf);
    set_color(lap_time_, kText);
  } else {
    set_text(lap_time_, "0:00.0");
    set_text(lap_title_, lap.has_line() ? "EN ATTENTE DE LA LIGNE" : "MOLETTE : POSER LA LIGNE");
    set_color(lap_time_, kMuted);
  }
  float gap = 0;
  if (lap.timing() && !status.shown_lap_ms && lap.delta(&gap)) {
    if (gap > 99.9f) gap = 99.9f;
    if (gap < -99.9f) gap = -99.9f;
    snprintf(buf, sizeof(buf), "%+.2f", static_cast<double>(gap));
    set_text(delta_, buf);
    set_color(delta_, gap < 0.005f ? kGood : kBad);
  } else if (status.shown_lap_ms && lap.laps() >= 2 && lap.best_ms()) {
    // The lap that just ended against the best one before it.
    set_text(delta_, "");
  } else {
    set_text(delta_, "");
  }
  if (lap.last_ms()) {
    lap_text(buf, sizeof(buf), lap.last_ms(), true);
    set_text(last_.value, buf);
  } else {
    set_text(last_.value, "--");
  }
  if (lap.best_ms()) {
    lap_text(buf, sizeof(buf), lap.best_ms(), true);
    set_text(best_.value, buf);
  } else {
    set_text(best_.value, "--");
  }

  // --- Fuel, battery, outside ---
  set_text(map_title_, status.circuit ? status.circuit : "CIRCUIT");
  if (status.fuel_laps >= 0) {
    snprintf(buf, sizeof(buf), "%d T", status.fuel_laps);
    set_text(small_[0].unit, buf);
  } else {
    set_text(small_[0].unit, "L");
  }
  if (store.get(kFuel, now_ms, 60000, &v)) {
    snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(v));
    set_text(small_[0].value, buf);
    level(&small_[0], v < limits.fuel_min ? 2 : v < limits.fuel_min + 5 ? 1 : 0);
  } else {
    set_text(small_[0].value, "--");
    level(&small_[0], 0);
  }
  if (store.get(kVoltage, now_ms, 10000, &v)) {
    snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(v));
    set_text(small_[1].value, buf);
    level(&small_[1], v < limits.volt_min ? 2 : v < limits.volt_min + 0.3f ? 1 : 0);
  } else {
    set_text(small_[1].value, "--");
    level(&small_[1], 0);
  }
  if (store.get(kAmbient, now_ms, 120000, &v)) {
    snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(v));
    set_text(small_[2].value, buf);
  } else {
    set_text(small_[2].value, "--");
  }

  // --- Tyres: green within 0.15 bar of the wheel's target, orange beyond, red
  // from 0.30; the one whose target is being set shows that target ---
  for (int i = 0; i < kTyres; ++i) {
    if (i == status.tyre_edit) {
      snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(limits.tyre_target[i]));
      set_text(tyres_[i].value, buf);
      set_text(tyres_[i].unit, "CIBLE");
      level(&tyres_[i], 4);
      continue;
    }
    bool live = false;
    if (store.get(static_cast<Channel>(kTyreFL + i), now_ms, 30000, &v)) {
      snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
      set_text(tyres_[i].value, buf);
      const float off = fabsf(v - limits.tyre_target[i]);
      // (a hair of room: 2.45 against 2.30 is within, as shown)
      level(&tyres_[i], off >= 0.30f ? 2 : off > 0.1501f ? 1 : 3);
      live = true;
    } else {
      set_text(tyres_[i].value, "--");
      level(&tyres_[i], 0);
    }
    // The air's temperature in the tyre, where the unit stood; REF with the
    // pressure of the last reset, the sensor not heard yet.
    if (store.get(static_cast<Channel>(kTyreTempFL + i), now_ms, 30000, &v)) {
      if (v <= kTyreNoTemp + 1) {
        set_text(tyres_[i].unit, "REF");
        level(&tyres_[i], 0);
      } else {
        snprintf(buf, sizeof(buf), "%.0f\xC2\xB0\x43", static_cast<double>(v));
        set_text(tyres_[i].unit, buf);
      }
    } else {
      set_text(tyres_[i].unit, live ? "bar" : "bar");
    }
  }

  // --- Temperatures ---
  static const Channel channels[kTemps] = {kOil, kCoolant, kGearbox, kIntake};
  const float maxima[kTemps] = {limits.oil, limits.coolant, limits.gearbox, limits.intake};
  static const float margins[kTemps] = {10, 5, 10, 10};
  for (int i = 0; i < kTemps; ++i) {
    if (store.get(channels[i], now_ms, 8000, &v)) {
      snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(v));
      set_text(temps_[i].value, buf);
      level(&temps_[i], over(v, maxima[i], margins[i]));
    } else {
      set_text(temps_[i].value, "--");
      level(&temps_[i], 0);
    }
  }

  // --- The notice ---
  if (status.banner && *status.banner) {
    set_text(banner_, status.banner);
    show(banner_box_, true);
  } else {
    show(banner_box_, false);
  }
}

void Screen::safety(bool on, bool bright) {
  if (on != safety_on_) {
    safety_on_ = on;
    safety_bright_ = !bright;  // styled below
    for (int i = 0; i < 4; ++i) show(safety_frame_[i], on);
    show(safety_plate_, on);
    show_page(page_shown_);
  }
  if (on && bright != safety_bright_) {
    safety_bright_ = bright;
    for (int i = 0; i < 4; ++i) {
      if (safety_frame_[i]) lv_obj_set_style_bg_opa(safety_frame_[i], bright ? LV_OPA_COVER : LV_OPA_30, 0);
    }
    if (safety_plate_) lv_obj_set_style_bg_opa(safety_plate_, bright ? LV_OPA_COVER : LV_OPA_60, 0);
  }
}

void Screen::flash(bool on) {
  if (on == flash_on_) return;
  flash_on_ = on;
  show(flash_box_, on);
}

bool Screen::rev_tile_at(int x, int y) const {
  return x >= p(500) && x < p(500 + 280) && y >= p(78) && y < p(78 + 258);
}

int Screen::page_step(int page, int step) {
  const int tab = page == kDashPage ? 0 : page + 1;
  const int next = (tab + (step > 0 ? 1 : kTabs - 1)) % kTabs;
  return next == 0 ? static_cast<int>(kDashPage) : next - 1;
}

namespace {
const float kRevLow = 500.0f, kRevHigh = 8000.0f;

/* Two colours mixed, `t` of the second in sixteenths. */
uint32_t mix(uint32_t a, uint32_t b, int t) {
  uint32_t out = 0;
  for (int shift = 0; shift < 24; shift += 8) {
    const int ca = static_cast<int>((a >> shift) & 0xFF), cb = static_cast<int>((b >> shift) & 0xFF);
    out |= static_cast<uint32_t>(ca + (cb - ca) * t / 16) << shift;
  }
  return out;
}
}  // namespace

void Screen::update_dash(const Store& store, const Lap&, const Limits& limits, const Status& status,
                         uint64_t now_ms) {
  if (!dash_box_) return;
  char buf[48];
  float v = 0;

  // --- The rev lights: 500 to 8000 from both ends to the middle, the one at
  // the front lit by degrees and the reading eased between the car's values,
  // so they glide; all of them flashing from the shift point ---
  float rpm = 0;
  const bool has_rpm = store.get(kRpm, now_ms, 2000, &rpm);
  if (!has_rpm) rpm = 0;
  const float dt = rpm_ms_ && now_ms > rpm_ms_ ? static_cast<float>(now_ms - rpm_ms_) : 0;
  rpm_ms_ = now_ms;
  if (dt <= 0 || dt > 500) {
    rpm_shown_ = rpm;
  } else {
    rpm_shown_ += (rpm - rpm_shown_) * (1.0f - expf(-dt / 70.0f));
  }
  float lit = (rpm_shown_ - kRevLow) / (kRevHigh - kRevLow) * static_cast<float>(kLeds / 2);
  if (lit < 0) lit = 0;
  // The lights flash 500 below the rev limit (the shift point), the screen at it.
  const bool flash = has_rpm && rpm_shown_ >= limits.rev_limit - 500.0f;
  const bool flash_on = (now_ms / 70) % 2 == 0;
  for (int j = 0; j < kLeds; ++j) {
    const int i = j < kLeds / 2 ? j : kLeds - 1 - j;  // 0 at the ends, 14 in the middle
    const uint32_t full = i < 6 ? kGood : i < 9 ? 0xFFD21F : 0xFF2D20;  // red before the shift point (12 lit)
    uint32_t color;
    if (flash) {
      color = flash_on ? 0xFF2D20 : kGrid;
    } else {
      float part = lit - static_cast<float>(i);
      part = part < 0 ? 0 : part > 1 ? 1 : part;
      color = mix(kGrid, full, static_cast<int>(part * 16.0f + 0.5f));
    }
    if (color != led_color_[j] && led_[j]) {
      led_color_[j] = color;
      lv_obj_set_style_bg_color(led_[j], lv_color_hex(color), 0);
    }
  }
  snprintf(buf, sizeof(buf), status.rev_edit ? "R\xC3\x89GLAGE  %.0f" : "RUPTEUR  %.0f",
           static_cast<double>(limits.rev_limit));
  set_text(dash_rev_, buf);
  if (rev_edit_shown_ != (status.rev_edit ? 1 : 0) && dash_gear_box_) {
    rev_edit_shown_ = status.rev_edit ? 1 : 0;
    set_color(dash_rev_, status.rev_edit ? 0x7DB8FF : kMuted);
    lv_obj_set_style_border_color(dash_gear_box_, lv_color_hex(status.rev_edit ? 0x7DB8FF : 0x55606E), 0);
  }

  // --- The gear ---
  if (store.get(kGear, now_ms, 600000, &v)) {
    const int code = static_cast<int>(v);
    if (code >= 1 && code <= 4) {
      snprintf(buf, sizeof(buf), "%c", "NRPD"[code - 1]);
    } else {
      snprintf(buf, sizeof(buf), "%d", code - 4);
    }
    set_text(dash_gear_, buf);
  } else {
    set_text(dash_gear_, "-");
  }
  set_color(dash_gear_, flash ? 0xFF2D20 : kText);

  // --- Tyres: pressures against each wheel's target, temperatures ---
  for (int i = 0; i < 4; ++i) {
    float temp = 0;
    const bool has_temp = store.get(static_cast<Channel>(kTyreTempFL + i), now_ms, 30000, &temp);
    const bool reference = has_temp && temp <= kTyreNoTemp + 1;  // the last reset's, not the sensor's
    if (store.get(static_cast<Channel>(kTyreFL + i), now_ms, 30000, &v)) {
      snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
      set_text(dash_p_[i].value, buf);
      const float off = fabsf(v - limits.tyre_target[i]);
      level(&dash_p_[i], reference ? 0 : off >= 0.30f ? 2 : off > 0.1501f ? 1 : 3);
      set_text(dash_p_[i].unit, reference ? "REF" : "bar");
    } else {
      set_text(dash_p_[i].value, "--");
      level(&dash_p_[i], 0);
    }
    if (has_temp && !reference) {
      snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(temp));
      set_text(dash_t_[i].value, buf);
    } else {
      set_text(dash_t_[i].value, "--");
    }
  }

  // --- Oil, coolant, gearbox, intake; fuel ---
  static const Channel channels[4] = {kOil, kCoolant, kGearbox, kIntake};
  const float maxima[4] = {limits.oil, limits.coolant, limits.gearbox, limits.intake};
  static const float margins[4] = {10, 5, 10, 10};
  for (int i = 0; i < 4; ++i) {
    if (store.get(channels[i], now_ms, 8000, &v)) {
      snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(v));
      set_text(dash_low_[i].value, buf);
      level(&dash_low_[i], over(v, maxima[i], margins[i]));
    } else {
      set_text(dash_low_[i].value, "--");
      level(&dash_low_[i], 0);
    }
  }
  if (store.get(kFuel, now_ms, 60000, &v)) {
    snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(v));
    set_text(dash_low_[4].value, buf);
    level(&dash_low_[4], v < limits.fuel_min ? 2 : v < limits.fuel_min + 5 ? 1 : 0);
  } else {
    set_text(dash_low_[4].value, "--");
    level(&dash_low_[4], 0);
  }
}

void Screen::show_page(int page) {
  show(test_box_, page == 1);
  show(drive_box_, page == 2);
  show(laps_box_, page == 3);
  show(graph_box_, page == 4);
  show(rc_box_, page == 5);
  show(lights_box_, page == 6);
  show(flap_box_, page == 7);
  show(dash_box_, page == kDashPage);
  if (page == 4) graph_generation_ = 0;  // drawn anew
  const int tab = page == kDashPage ? 0 : page + 1;  // the dash first, then the others
  page_shown_ = page;
  for (int i = 0; i < kTabs; ++i) set_color(tabs_[i], i == tab ? kText : kMuted);
  // The lamps' name in amber while the safety car's flashing is on.
  if (kControls) {
    set_text(tabs_[7], safety_on_ ? "SAFETY CAR" : "FEUX");
    if (safety_on_) set_color(tabs_[7], 0xFFA000);
  }
  move(tab_mark_, tab * tab_w_, head_h_ - p(4));
}

/* A bar's filled part: from `x`, `w` wide, in the bar's own pixels. */
void Screen::bar(int i, int x, int w) {
  if (!bar_fill_[i]) return;
  show(bar_fill_[i], w > 0);
  if (w <= 0) return;
  if (x != bar_x_[i]) {
    bar_x_[i] = x;
    lv_obj_set_x(bar_fill_[i], x);
  }
  if (w != bar_w_[i]) {
    bar_w_[i] = w;
    lv_obj_set_width(bar_fill_[i], w);
  }
}

void Screen::update_drive(const DriveView& view) {
  if (!drive_box_) return;
  char buf[32];
  // The accelerator and the brake: from the left; the steering: from the middle.
  if (view.has_pedal) {
    snprintf(buf, sizeof(buf), "%.0f %%", static_cast<double>(view.pedal * 100));
    set_text(bar_value_[0], buf);
    bar(0, 0, static_cast<int>(view.pedal * static_cast<float>(bar_full_)));
  } else {
    set_text(bar_value_[0], "--");
    bar(0, 0, 0);
  }
  if (view.has_brake) {
    if (view.brake_bar >= 0) {
      snprintf(buf, sizeof(buf), "%.0f bar", static_cast<double>(view.brake_bar));
    } else {
      snprintf(buf, sizeof(buf), "%s", view.brake > 0 ? "APPUI" : "0");
    }
    set_text(bar_value_[1], buf);
    bar(1, 0, static_cast<int>(view.brake * static_cast<float>(bar_full_)));
  } else {
    set_text(bar_value_[1], "--");
    bar(1, 0, 0);
  }
  if (view.has_steer) {
    snprintf(buf, sizeof(buf), "%.0f\xC2\xB0", static_cast<double>(view.steer));
    set_text(bar_value_[2], buf);
    float part = view.steer / 180.0f;  // half a turn fills a side
    if (part > 1) part = 1;
    if (part < -1) part = -1;
    const int half = bar_full_ / 2;
    int w = static_cast<int>((part < 0 ? -part : part) * static_cast<float>(half));
    if (w < 2) w = 2;
    bar(2, part < 0 ? half - w : half, w);
  } else {
    set_text(bar_value_[2], "--");
    bar(2, 0, 0);
  }
  const bool has[4] = {view.has_gear, view.has_rpm, view.has_torque, view.has_consumption};
  const float val[4] = {view.gear, view.rpm, view.torque, view.consumption};
  for (int i = 0; i < 4; ++i) {
    if (has[i]) {
      const int code = static_cast<int>(val[i]);
      if (i == 0 && code >= 1 && code <= 4) {
        snprintf(buf, sizeof(buf), "%c", "NRPD"[code - 1]);
      } else if (i == 0) {
        snprintf(buf, sizeof(buf), "%d", code - 4);
      } else {
        snprintf(buf, sizeof(buf), i == 3 ? "%.1f" : "%.0f", static_cast<double>(val[i]));
      }
      set_text(drive_[i].value, buf);
    } else {
      set_text(drive_[i].value, "--");
    }
  }
  // The wheels: each one's speed, and how far it is from the car's own.
  for (int i = 0; i < 4; ++i) {
    if (!view.has_wheel[i]) {
      set_text(wheels_[i].value, "--");
      set_text(wheels_[i].unit, "");
      level(&wheels_[i], 0);
      continue;
    }
    snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(view.wheel[i]));
    set_text(wheels_[i].value, buf);
    if (view.has_slip[i]) {
      snprintf(buf, sizeof(buf), "%+.0f %%", static_cast<double>(view.slip[i]));
      set_text(wheels_[i].unit, buf);
      const float a = view.slip[i] < 0 ? -view.slip[i] : view.slip[i];
      level(&wheels_[i], a >= 15 ? 2 : a >= 5 ? 1 : 0);
    } else {
      set_text(wheels_[i].unit, "");
      level(&wheels_[i], 0);
    }
  }
}

int Screen::flap_row_at(int x, int y) const {
  for (int i = 0; i < 3; ++i) {
    const int top = frow_y_ + i * frow_dy_;
    if (x >= frow_x_ && x < frow_x_ + frow_w_ && y >= top && y < top + frow_h_) return i;
  }
  return -1;
}

void Screen::update_flap(const FlapView& view) {
  if (!flap_box_) return;
  char buf[96];
  for (int i = 0; i < 3; ++i) {
    level(&flap_row_[i], i == view.chosen ? 4 : i == view.confirmed ? 3 : 0);
    set_color(flap_row_[i].name, kText);
  }
  static const char* const names[3] = {"AUTO", "OUVERT", "FERM\xC3\x89"};
  set_text(flap_now_, view.confirmed >= 0 && view.confirmed < 3 ? names[view.confirmed] : "--");
  const char* say = "";
  uint32_t color = kText;
  if (!view.possible) {
    say = "Diagnostic indisponible (d\xC3\xA9mo ou permission)";
    color = kMuted;
  } else {
    switch (view.state) {
      case kFlapWorking: say = "Envoi..."; color = kMuted; break;
      case kFlapConfirmed: say = "Confirm\xC3\xA9 par le moteur"; color = kGood; break;
      case kFlapRefused:
        snprintf(buf, sizeof(buf), "Refus\xC3\xA9 par le moteur (code %02X)", view.nrc);
        say = buf;
        color = kBad;
        break;
      case kFlapNoAnswer: say = "Pas de r\xC3\xA9ponse du moteur"; color = kBad; break;
      case kFlapMoving: say = "V\xC3\xA9hicule en mouvement : rien envoy\xC3\xA9"; color = kBad; break;
      case kFlapNoSpeed: say = "Vitesse inconnue : rien envoy\xC3\xA9"; color = kBad; break;
      case kFlapNotAllowed: say = "Permission \xC2\xAB commander la voiture \xC2\xBB non accord\xC3\xA9""e"; color = kBad; break;
      default: say = "Pr\xC3\xAAt"; break;
    }
  }
  set_text(flap_status_, say);
  set_color(flap_status_, color);
}

int Screen::light_row_at(int x, int y) const {
  for (int i = 0; i < 7; ++i) {
    const int top = row_y_ + i * row_dy_;
    if (x >= row_x_ && x < row_x_ + row_w_ && y >= top && y < top + row_h_) return i;
  }
  return -1;
}

void Screen::update_lights(const LightsView& view) {
  if (!lights_box_) return;
  for (int i = 0; i < 7; ++i) level(&light_row_[i], i == view.pattern ? 4 : 0);
  for (int i = 0; i < 7; ++i) set_color(light_row_[i].name, kText);
  if (view.lit != lamps_lit_) {
    lamps_lit_ = view.lit;
    static const uint32_t on[4] = {0xFFF2B0, 0xFFFFFF, 0xFF3B30, 0xFFFFFF};
    for (int k = 0; k < 4; ++k) {
      for (int side = 0; side < 2; ++side) {
        if (lamp_[k][side]) {
          lv_obj_set_style_bg_color(lamp_[k][side], lv_color_hex((view.lit >> k) & 1 ? on[k] : kEdge), 0);
        }
      }
      if (turn_[k]) lv_obj_set_style_bg_color(turn_[k], lv_color_hex(view.lit & kLampTurn ? 0xFFA000 : kEdge), 0);
    }
  }
  const char* say = "Pr\xC3\xAAt";
  char scan[64];
  uint32_t color = kText;
  if (!view.possible) {
    say = "Diagnostic indisponible\n(d\xC3\xA9mo ou permission)";
    color = kMuted;
  } else {
    switch (view.state) {
      case kLightsChecking: say = "V\xC3\xA9rification du module\net de la vitesse..."; color = kMuted; break;
      case kLightsPlaying:
        if (view.code >= 0) {
          snprintf(scan, sizeof(scan), "Sortie %02X : %s\nNote quel feu s'allume", static_cast<unsigned>(view.code),
                   (view.taken >> (view.code & 31)) & 1 ? "accept\xC3\xA9""e" : "...");
          say = scan;
          color = 0xFFA000;
          break;
        }
        say = view.safety ? "SAFETY CAR actif\nAppui molette : arr\xC3\xAAter" : "S\xC3\xA9quence en cours";
        color = view.safety ? 0xFFA000 : kGood;
        break;
      case kLightsDone: say = "Termin\xC3\xA9"; break;
      case kLightsPartly: say = "Termin\xC3\xA9\n(un feu absent, ignor\xC3\xA9)"; break;
      case kLightsStopped: say = "Arr\xC3\xAAt\xC3\xA9"; break;
      case kLightsMoving: say = "V\xC3\xA9hicule en mouvement :\nrien envoy\xC3\xA9"; color = kBad; break;
      case kLightsNoSpeed: say = "Vitesse inconnue :\nrien envoy\xC3\xA9"; color = kBad; break;
      case kLightsUnknown: say = "Module d'\xC3\xA9""clairage non\nreconnu : rien envoy\xC3\xA9"; color = kBad; break;
      case kLightsNotAllowed: say = "Permission \xC2\xAB commander\nla voiture \xC2\xBB non accord\xC3\xA9""e"; color = kBad; break;
      case kLightsNoSession: say = "Le module a refus\xC3\xA9\nla session"; color = kBad; break;
      case kLightsNoLamp: say = "Le module refuse ces feux\n(code inconnu de lui)"; color = kBad; break;
      case kLightsFailed: say = "Le module n'a pas\nconfirm\xC3\xA9 le flash"; color = kBad; break;
      default: break;
    }
  }
  set_text(lights_status_, say);
  set_color(lights_status_, color);
}

int Screen::tab_at(int x, int y) const {
  if (y < 0 || y >= head_h_ + p(8) || x < 0 || tab_w_ <= 0) return -1;  // a little under it too: a finger
  const int tab = x / tab_w_;
  return tab >= kTabs ? -1 : tab == 0 ? static_cast<int>(kDashPage) : tab - 1;
}

int Screen::tyre_at(int x, int y) const {
  for (int i = 0; i < kTyres; ++i) {
    const int left = tyre_x_ + (i % 2) * tyre_dx_, top = tyre_y_ + (i / 2) * tyre_dy_;
    if (x >= left && x < left + tyre_w_ && y >= top && y < top + tyre_h_) return i;
  }
  return -1;
}

/* Each graph on its own scale, wide enough for all its lines; a line goes
 * over the moments without a reading. */
void Screen::update_graphs(const History& history) {
  if (!graph_box_ || history.generation == graph_generation_) return;
  graph_generation_ = history.generation;
  char buf[32];
  static const char* const names[History::kSeries] = {"HUILE", "EAU", "BOITE", "AV G", "AV D", "AR G", "AR D"};
  for (int g = 0; g < kGraphs; ++g) {
    const int first = g == 0 ? 0 : 3, last = g == 0 ? 3 : 7;
    float low = 1e9f, high = -1e9f;
    for (int s = first; s < last; ++s) {
      for (int i = 0; i < history.count; ++i) {
        const float v = history.at(s, i);
        if (v <= History::none() + 1) continue;
        if (v < low) low = v;
        if (v > high) high = v;
      }
    }
    const bool any = high >= low;
    // Round figures around them: tens of degrees, tenths of a bar.
    const float step = g == 0 ? 10.0f : 0.1f;
    if (any) {
      low = floorf(low / step) * step;
      high = ceilf(high / step) * step;
      if (high - low < 2 * step) {
        high += step;
        low -= step;
      }
    }
    snprintf(buf, sizeof(buf), g == 0 ? "%.0f" : "%.1f", static_cast<double>(any ? high : 0));
    set_text(graph_top_[g], any ? buf : "");
    snprintf(buf, sizeof(buf), g == 0 ? "%.0f" : "%.1f", static_cast<double>(any ? low : 0));
    set_text(graph_low_[g], any ? buf : "");
    for (int s = first; s < last; ++s) {
      uint32_t n = 0;
      float latest = History::none();
      for (int i = 0; i < history.count; ++i) {
        const float v = history.at(s, i);
        if (v <= History::none() + 1) continue;
        latest = v;
        // The newest at the right edge, a reading every 1/179 of the width.
        const int slot = History::kPoints - history.count + i;
        graph_points_[s][n].x = static_cast<lv_value_precise_t>(slot * (plot_w_ - 1) / (History::kPoints - 1));
        graph_points_[s][n].y =
            static_cast<lv_value_precise_t>(static_cast<float>(plot_h_ - 1) * (high - v) / (high - low));
        ++n;
      }
      if (graph_line_[s]) lv_line_set_points(graph_line_[s], graph_points_[s], n >= 2 ? n : 0);
      if (latest > History::none() + 1) {
        snprintf(buf, sizeof(buf), g == 0 ? "%s %.0f" : "%s %.2f", names[s], static_cast<double>(latest));
      } else {
        snprintf(buf, sizeof(buf), "%s --", names[s]);
      }
      set_text(graph_now_[s], buf);
    }
  }
}

void Screen::update_bridge(const BridgeView& view) {
  if (!rc_box_) return;
  char buf[160];
  const bool reading = view.stream[0] == 2 || view.stream[1] == 2 || view.state == 3;
  const bool open = view.stream[0] || view.stream[1] || view.state >= 2;
  const bool off = view.state == 0 && !view.stream[0] && !view.stream[1];
  set_text(rc_state_, reading ? "CONNECT\xC3\x89" : open ? "EN ATTENTE" : off ? "ARR\xC3\x8AT\xC3\x89" : "INDISPONIBLE");
  set_color(rc_state_, reading ? kGood : open || off ? kMuted : kBad);
  for (int i = 0; i < 2; ++i) set_text(rc_net_[i], view.net[i]);
  if (!view.net[0][0] && !view.net[1][0]) {
    set_text(rc_net_[0], "R\xC3\xA9seau de la voiture non connu (autorisation ou Wi-Fi coup\xC3\xA9)");
  }
  snprintf(buf, sizeof(buf), "Adresse IP ci-dessus   Flux 1 : port %d   Flux 2 : port %d   (ELM327 : port %d)",
           view.port + 1, view.port + 2, view.port);
  set_text(rc_port_, buf);
  static const char* const states[3] = {"ferm\xC3\xA9", "en attente", "lu par RaceChrono"};
  snprintf(buf, sizeof(buf), "Flux 1 : %s     Flux 2 : %s     %u lignes envoy\xC3\xA9""es",
           states[view.stream[0] < 0 || view.stream[0] > 2 ? 0 : view.stream[0]],
           states[view.stream[1] < 0 || view.stream[1] > 2 ? 0 : view.stream[1]], view.lines);
  set_text(rc_stream_, buf);
  if (off) {
    set_text(rc_count_, "R\xC3\xA9glage \xC2\xAB Pont RaceChrono \xC2\xBB de l'app sur off : le mettre sur on");
  } else if (!open) {
    set_text(rc_count_, "Les ports r\xC3\xA9seau n'ont pas pu \xC3\xAAtre ouverts : voir le journal");
  } else {
    snprintf(buf, sizeof(buf), "ELM327 : %u demandes re\xC3\xA7ues, %u r\xC3\xA9ponses de la voiture", view.asked,
             view.answered);
    set_text(rc_count_, buf);
  }
}

void Screen::update_laps(const LapRow* rows, int count, uint32_t best_ms) {
  if (!laps_box_) return;
  char buf[64];
  if (count > 0 && best_ms) {
    char best[16];
    lap_text(best, sizeof(best), best_ms, true);
    snprintf(buf, sizeof(buf), "%d tours   meilleur %s", count, best);
    set_text(laps_head_, buf);
  } else {
    set_text(laps_head_, "Aucun tour chronom\xC3\xA9tr\xC3\xA9");
  }
  // The last ones, the latest at the bottom.
  const int first = count > kLapRows ? count - kLapRows : 0;
  for (int r = 0; r < kLapRows; ++r) {
    const int i = first + r;
    if (i >= count) {
      for (int k = 0; k < kLapCols; ++k) set_text(laps_cell_[r][k], "");
      continue;
    }
    const LapRow& row = rows[i];
    const bool is_best = row.ms == best_ms;
    snprintf(buf, sizeof(buf), "%d", i + 1);
    set_text(laps_cell_[r][0], buf);
    lap_text(buf, sizeof(buf), row.ms, true);
    set_text(laps_cell_[r][1], buf);
    set_color(laps_cell_[r][1], is_best ? kBest : kText);
    if (is_best) {
      set_text(laps_cell_[r][2], "");
    } else {
      snprintf(buf, sizeof(buf), "+%.2f", static_cast<double>(row.ms - best_ms) / 1000.0);
      set_text(laps_cell_[r][2], buf);
    }
    const float v[4] = {row.vmax, row.oil, row.gearbox, row.lat};
    for (int k = 0; k < 4; ++k) {
      if (v[k] <= -999) {
        set_text(laps_cell_[r][3 + k], "--");
      } else {
        snprintf(buf, sizeof(buf), k == 3 ? "%.2f" : "%.0f", static_cast<double>(v[k]));
        set_text(laps_cell_[r][3 + k], buf);
      }
    }
    size_t at = 0;
    for (int w = 0; w < 4; ++w) {
      if (row.tyre[w] <= -999) {
        at += static_cast<size_t>(snprintf(buf + at, sizeof(buf) - at, "%s--", w ? "  " : ""));
      } else {
        at += static_cast<size_t>(
            snprintf(buf + at, sizeof(buf) - at, "%s%.2f", w ? "  " : "", static_cast<double>(row.tyre[w])));
      }
    }
    set_text(laps_cell_[r][7], buf);
  }
}

void Screen::update_test(const TestView& view, uint64_t now_ms) {
  (void)now_ms;
  if (!test_box_) return;
  char buf[32];
  if (view.has_gearbox) {
    snprintf(buf, sizeof(buf), "%.0f", static_cast<double>(view.gearbox));
    set_text(gearbox_.value, buf);
  } else {
    set_text(gearbox_.value, "--");
  }
  static const int decimals[kProbes] = {2, 2, 0, 0, 0, 2, 1, 0};
  for (int i = 0; i < kProbes; ++i) {
    const ProbeResult& r = view.probes[i];
    Tile* t = &probes_[i];
    switch (r.state) {
      case kProbeValue:
        if (i == kProbeLambda && r.value > 2.0f) {
          set_text(t->value, "> 2");  // the fuel cut on the overrun
        } else {
          snprintf(buf, sizeof(buf), "%.*f", decimals[i], static_cast<double>(r.value));
          set_text(t->value, buf);
        }
        set_text(t->unit, "");
        level(t, 0);
        break;
      case kProbeRefused:
        set_text(t->value, "--");
        snprintf(buf, sizeof(buf), "REFUS %02X", r.nrc);
        set_text(t->unit, buf);
        level(t, 1);
        break;
      case kProbeSilent:
        set_text(t->value, "--");
        set_text(t->unit, "MUET");
        level(t, 1);
        break;
      case kProbeOdd:
        set_text(t->value, "?");
        snprintf(buf, sizeof(buf), "A VOIR (%u o)", r.len);
        set_text(t->unit, buf);
        level(t, 1);
        break;
      default:
        set_text(t->value, "--");
        set_text(t->unit, view.live ? "..." : "SANS DIAG");
        level(t, 0);
        break;
    }
  }
  // The brake: what the car tells, as it is, until its numbers are known.
  if (view.has_brake) {
    snprintf(buf, sizeof(buf), "%.0f bar", static_cast<double>(view.brake));
    set_text(brake_, buf);
    set_color(brake_, view.brake >= 1 ? kBad : kText);
  } else {
    set_text(brake_, "--");
    set_color(brake_, kText);
  }
  set_text(sprint_state_, view.sprint == Sprint::kRunning ? "MESURE" : view.sprint == Sprint::kReady
                                                                           ? "PR\xC3\x8AT"
                                                                           : "S'ARR\xC3\x8ATER");
  set_color(sprint_state_, view.sprint == Sprint::kWait ? kMuted : kGood);
  if (view.t100_ms) {
    snprintf(buf, sizeof(buf), "%u.%02u s", view.t100_ms / 1000, view.t100_ms % 1000 / 10);
    set_text(sprint_100_, buf);
  } else {
    set_text(sprint_100_, "--");
  }
  if (view.t200_ms) {
    snprintf(buf, sizeof(buf), "%u.%02u s", view.t200_ms / 1000, view.t200_ms % 1000 / 10);
    set_text(sprint_200_, buf);
  } else {
    set_text(sprint_200_, "--");
  }
}

}  // namespace track
