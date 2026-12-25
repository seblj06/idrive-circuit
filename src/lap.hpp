// SPDX-License-Identifier: MPL-2.0
/* Lap timing from positions: a start line set where the car is, the lap's
 * outline learned on the first lap, each lap timed at its closest pass of the
 * line (between two positions, by where the path passes it), and the gap to
 * the best lap at the same place on the outline. Tracks are kept in the
 * application's data folder and found again by where the car is. */
#ifndef TRACK_LAP_HPP
#define TRACK_LAP_HPP

#include <stddef.h>
#include <stdint.h>

namespace track {

struct Pt {
  float x, y;  // metres east and north of the origin
};

class Lap {
 public:
  enum { kOutlineMax = 1200, kTrailMax = 240, kTracks = 8 };

  Lap();
  /* Where tracks are kept; "" or NULL: nowhere. */
  void set_dir(const char* dir);
  /* A position at `t_ms`; `speed_kph` negative when unknown. */
  void sample(uint64_t t_ms, double lat, double lon, float speed_kph);
  /* The start line where the car is now. False without a position. */
  bool set_line_here(uint64_t now_ms);
  /* Forgets this session's laps; the track and its record stay. */
  void reset_session();

  bool has_fix() const { return has_fix_; }
  bool has_line() const { return has_line_; }
  bool has_outline() const { return has_outline_; }
  bool timing() const { return lap_start_ms_ != 0; }
  /* Milliseconds into the lap at `now_ms`; 0 when no lap runs. */
  uint32_t elapsed(uint64_t now_ms) const;
  int laps() const { return laps_; }
  uint32_t last_ms() const { return last_ms_; }
  uint32_t best_ms() const { return best_ms_; }      // this session
  uint32_t record_ms() const { return record_ms_; }  // this track, ever
  /* The gap to the record lap at this place, seconds; false when unknown. */
  bool delta(float* seconds) const;
  /* Counts up when a lap ends, the line or the outline changes. */
  unsigned generation() const { return generation_; }

  Pt position() const { return pos_; }
  Pt line() const { return line_; }
  /* The lap's outline once learned, else where the car has been. */
  size_t path(const Pt** points) const;

 private:
  Pt local(double lat, double lon) const;
  void crossing(uint64_t t_cross);
  void follow(uint64_t t_ms);
  void try_load();
  bool load(int slot);
  void save() const;

  char dir_[256];
  int slot_;
  bool has_fix_, has_line_, has_outline_, has_dir_, armed_, learning_, delta_ok_;
  double lat0_, lon0_, cos0_;
  Pt pos_, prev_, line_, dir_v_;
  uint64_t prev_t_, lap_start_ms_;  // prev_t_: when pos_ was read
  uint32_t step_ms_;                 // the time from prev_ to pos_
  int laps_;
  uint32_t last_ms_, best_ms_, record_ms_;
  float delta_s_;
  unsigned generation_;
  bool tried_load_;

  Pt outline_[kOutlineMax];
  uint32_t ref_t_[kOutlineMax];  // the record lap: ms at each outline point
  uint32_t cur_t_[kOutlineMax];  // this lap
  size_t outline_n_, idx_;
  float progress_;  // outline index with its fraction, this lap
  uint32_t progress_t_;

  Pt trail_[kTrailMax];
  size_t trail_n_;
};

}  // namespace track

#endif
