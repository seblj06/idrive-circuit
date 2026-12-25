// SPDX-License-Identifier: MPL-2.0
#include "lap.hpp"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "nbt/app/log.hpp"

namespace track {

namespace {

const float kLineRadius = 25.0f;   // a pass closer than this is a crossing
const float kRearm = 60.0f;        // ...once the car has been this far away
const uint32_t kMinLapMs = 15000;  // nothing shorter is a lap
const float kSpacing = 8.0f;       // metres between outline points
const float kNearTrack = 3000.0f;  // a kept track this near the car is this one
const float kOffLine = 40.0f;      // further from the outline: no gap shown

float dist(Pt a, Pt b) {
  const float dx = a.x - b.x, dy = a.y - b.y;
  return sqrtf(dx * dx + dy * dy);
}

/* The point of a-b nearest to p: its place along it (0-1) and its distance. */
float nearest(Pt a, Pt b, Pt p, float* u) {
  const float dx = b.x - a.x, dy = b.y - a.y;
  const float len2 = dx * dx + dy * dy;
  float t = len2 > 1e-6f ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0.0f;
  if (t < 0) t = 0;
  if (t > 1) t = 1;
  *u = t;
  const Pt q = {a.x + t * dx, a.y + t * dy};
  return dist(q, p);
}

}  // namespace

Lap::Lap()
    : slot_(-1), has_fix_(false), has_line_(false), has_outline_(false), has_dir_(false),
      armed_(false), learning_(false), delta_ok_(false), lat0_(0), lon0_(0), cos0_(1),
      prev_t_(0), lap_start_ms_(0), step_ms_(0), laps_(0), last_ms_(0), best_ms_(0), record_ms_(0),
      delta_s_(0), generation_(1), tried_load_(false), outline_n_(0), idx_(0), progress_(0),
      progress_t_(0), trail_n_(0) {
  dir_[0] = 0;
  pos_.x = pos_.y = prev_.x = prev_.y = line_.x = line_.y = dir_v_.x = dir_v_.y = 0;
}

void Lap::set_dir(const char* dir) {
  snprintf(dir_, sizeof(dir_), "%s", dir ? dir : "");
}

Pt Lap::local(double lat, double lon) const {
  Pt p;
  p.x = static_cast<float>((lon - lon0_) * cos0_ * 111320.0);
  p.y = static_cast<float>((lat - lat0_) * 110540.0);
  return p;
}

uint32_t Lap::elapsed(uint64_t now_ms) const {
  if (!lap_start_ms_ || now_ms < lap_start_ms_) return 0;
  return static_cast<uint32_t>(now_ms - lap_start_ms_);
}

bool Lap::delta(float* seconds) const {
  if (!delta_ok_) return false;
  *seconds = delta_s_;
  return true;
}

size_t Lap::path(const Pt** points) const {
  if (has_outline_) {
    *points = outline_;
    return outline_n_;
  }
  if (learning_ && outline_n_ >= 2) {
    *points = outline_;
    return outline_n_;
  }
  *points = trail_;
  return trail_n_;
}

void Lap::reset_session() {
  laps_ = 0;
  last_ms_ = best_ms_ = 0;
  lap_start_ms_ = 0;
  delta_ok_ = false;
  armed_ = false;
  if (learning_) {
    learning_ = false;
    outline_n_ = 0;
  }
  ++generation_;
}

bool Lap::set_line_here(uint64_t now_ms) {
  if (!has_fix_) return false;
  line_ = pos_;
  has_line_ = true;
  has_outline_ = false;
  learning_ = false;
  outline_n_ = 0;
  record_ms_ = 0;
  laps_ = 0;
  last_ms_ = best_ms_ = 0;
  delta_ok_ = false;
  has_dir_ = false;
  armed_ = false;
  lap_start_ms_ = 0;
  // Moving: the lap starts here, when this position was read, in this direction.
  const float moved = dist(pos_, prev_);
  if (prev_t_ && step_ms_ && now_ms - prev_t_ < 3000 && moved > 1.0f &&
      moved * 1000.0f / static_cast<float>(step_ms_) > 5.5f) {
    dir_v_.x = (pos_.x - prev_.x) / moved;
    dir_v_.y = (pos_.y - prev_.y) / moved;
    has_dir_ = true;
    lap_start_ms_ = prev_t_;
    learning_ = true;
    outline_[0] = pos_;
    cur_t_[0] = 0;
    outline_n_ = 1;
  }
  if (slot_ < 0) {
    // The first free place, else the first one.
    slot_ = 0;
    for (int i = 0; i < kTracks && dir_[0]; ++i) {
      char path[320];
      snprintf(path, sizeof(path), "%s/track%d.txt", dir_, i);
      FILE* f = fopen(path, "r");
      if (!f) {
        slot_ = i;
        break;
      }
      fclose(f);
    }
  }
  save();
  ++generation_;
  nbt::app::log_info("line set at %.1f %.1f (%s)", static_cast<double>(line_.x),
                     static_cast<double>(line_.y), has_dir_ ? "moving" : "standing");
  return true;
}

void Lap::sample(uint64_t t_ms, double lat, double lon, float speed_kph) {
  (void)speed_kph;
  if (!has_fix_) {
    lat0_ = lat;
    lon0_ = lon;
    cos0_ = cos(lat * M_PI / 180.0);
    has_fix_ = true;
    pos_.x = pos_.y = 0;
    prev_ = pos_;
    prev_t_ = t_ms;
    if (!tried_load_) try_load();
    pos_ = prev_ = local(lat, lon);
    trail_[0] = pos_;
    trail_n_ = 1;
    return;
  }
  const Pt now = local(lat, lon);
  /* A jump (the receiver finding itself again) is not a path. */
  if (dist(now, pos_) > 400.0f) {
    pos_ = prev_ = now;
    prev_t_ = t_ms;
    return;
  }
  prev_ = pos_;
  const uint64_t prev_t = prev_t_;
  pos_ = now;
  step_ms_ = static_cast<uint32_t>(t_ms - prev_t_);
  prev_t_ = t_ms;

  // Where the car has been, until an outline is known.
  if (!has_outline_ && !learning_ && dist(pos_, trail_[trail_n_ - 1]) >= kSpacing) {
    if (trail_n_ == kTrailMax) {
      memmove(trail_, trail_ + 1, (kTrailMax - 1) * sizeof(Pt));
      --trail_n_;
    }
    trail_[trail_n_++] = pos_;
  }

  if (has_line_) {
    const float away = dist(pos_, line_);
    if (!armed_ && away > kRearm) armed_ = true;
    if (armed_) {
      float u = 0;
      const float d = nearest(prev_, pos_, line_, &u);
      const float seg = dist(prev_, pos_);
      // Passed: the closest point lies inside this step, not at its end.
      if (d < kLineRadius && seg > 0.5f && u < 0.999f) {
        Pt dir = {(pos_.x - prev_.x) / seg, (pos_.y - prev_.y) / seg};
        const bool right_way = !has_dir_ || dir.x * dir_v_.x + dir.y * dir_v_.y > 0.3f;
        const uint64_t t_cross =
            prev_t + static_cast<uint64_t>(static_cast<float>(t_ms - prev_t) * u + 0.5f);
        if (right_way && (!lap_start_ms_ || t_cross - lap_start_ms_ >= kMinLapMs)) {
          if (!has_dir_) {
            dir_v_ = dir;
            has_dir_ = true;
          }
          armed_ = false;
          crossing(t_cross);
        }
      }
    }
  }

  if (lap_start_ms_ && t_ms >= lap_start_ms_) follow(t_ms);
}

/* The lap's place on the outline: learning it, or the gap to the record. */
void Lap::follow(uint64_t t_ms) {
  const uint32_t t = static_cast<uint32_t>(t_ms - lap_start_ms_);
  if (learning_) {
    if (outline_n_ < kOutlineMax && dist(pos_, outline_[outline_n_ - 1]) >= kSpacing) {
      outline_[outline_n_] = pos_;
      cur_t_[outline_n_] = t;
      ++outline_n_;
    }
    return;
  }
  if (!has_outline_ || outline_n_ < 3) return;
  // The nearest outline point ahead of the last one (never backwards).
  size_t best = idx_;
  float best_d = 1e9f;
  for (size_t k = 0; k < 40 && idx_ + k < outline_n_; ++k) {
    const float d = dist(pos_, outline_[idx_ + k]);
    if (d < best_d) {
      best_d = d;
      best = idx_ + k;
    }
  }
  // Its place between that point and a neighbour.
  float frac = static_cast<float>(best);
  float off = best_d;
  if (best + 1 < outline_n_) {
    float u = 0;
    const float d = nearest(outline_[best], outline_[best + 1], pos_, &u);
    if (d <= off) {
      off = d;
      frac = static_cast<float>(best) + u;
    }
  }
  if (best > 0) {
    float u = 0;
    const float d = nearest(outline_[best - 1], outline_[best], pos_, &u);
    if (d < off) {
      off = d;
      frac = static_cast<float>(best - 1) + u;
    }
  }
  // Past the last point: the stretch back to the line closes the lap.
  if (best + 1 == outline_n_) {
    float u = 0;
    const float d = nearest(outline_[best], outline_[0], pos_, &u);
    if (d <= off) {
      off = d;
      frac = static_cast<float>(best) + (u < 0.999f ? u : 0.999f);
    }
  }
  if (frac < progress_) frac = progress_;
  // This lap's time at each outline point passed since the last position.
  const size_t from = static_cast<size_t>(progress_) + 1, to = static_cast<size_t>(frac);
  for (size_t k = from; k <= to && k < outline_n_; ++k) {
    const float span = frac - progress_;
    const float part = span > 1e-3f ? (static_cast<float>(k) - progress_) / span : 1.0f;
    cur_t_[k] = progress_t_ + static_cast<uint32_t>(static_cast<float>(t - progress_t_) * part);
  }
  progress_ = frac;
  progress_t_ = t;
  idx_ = best;

  if (record_ms_ && off < kOffLine) {
    const size_t i = static_cast<size_t>(frac);
    const float part = frac - static_cast<float>(i);
    const uint32_t a = ref_t_[i];
    const uint32_t b = i + 1 < outline_n_ ? ref_t_[i + 1] : record_ms_;
    const float ref = static_cast<float>(a) + (static_cast<float>(b) - static_cast<float>(a)) * part;
    delta_s_ = (static_cast<float>(t) - ref) / 1000.0f;
    delta_ok_ = true;
  } else {
    delta_ok_ = false;
  }
}

void Lap::crossing(uint64_t t_cross) {
  if (lap_start_ms_) {
    const uint32_t lap = static_cast<uint32_t>(t_cross - lap_start_ms_);
    ++laps_;
    last_ms_ = lap;
    if (!best_ms_ || lap < best_ms_) best_ms_ = lap;
    bool changed = false;
    if (learning_ && outline_n_ >= 8) {
      // The first whole lap: its outline, and its times as the record's.
      learning_ = false;
      has_outline_ = true;
      memcpy(ref_t_, cur_t_, outline_n_ * sizeof(uint32_t));
      record_ms_ = lap;
      changed = true;
      nbt::app::log_info("outline learned: %u points", static_cast<unsigned>(outline_n_));
    } else if (has_outline_ && (!record_ms_ || lap < record_ms_)) {
      // Points this lap did not time (a position far from the outline) take
      // their place between their neighbours.
      const size_t reached = static_cast<size_t>(progress_);
      for (size_t k = reached + 1; k < outline_n_; ++k) {
        cur_t_[k] = progress_t_ + static_cast<uint32_t>(
                                      static_cast<float>(lap - progress_t_) *
                                      static_cast<float>(k - reached) /
                                      static_cast<float>(outline_n_ - reached));
      }
      memcpy(ref_t_, cur_t_, outline_n_ * sizeof(uint32_t));
      record_ms_ = lap;
      changed = true;
    }
    nbt::app::log_info("lap %d: %u.%03u s", laps_, lap / 1000, lap % 1000);
    if (changed) save();
    if (learning_) outline_n_ = 0;  // too short to be an outline: learn again
  } else if (!has_outline_) {
    // The first pass of a line set while standing: learn from here.
    learning_ = true;
    outline_n_ = 0;
  }
  lap_start_ms_ = t_cross;
  if (learning_ && outline_n_ == 0) {
    outline_[0] = line_;
    cur_t_[0] = 0;
    outline_n_ = 1;
  }
  idx_ = 0;
  progress_ = 0;
  progress_t_ = 0;
  cur_t_[0] = 0;
  delta_ok_ = false;
  ++generation_;
}

// --- Kept tracks: track<n>.txt in the data folder ---
//   TRACK 1
//   <lat0> <lon0> <line x> <line y> <dir x> <dir y> <has dir> <record ms> <points>
//   <x> <y> <ms>   (one line a point)

void Lap::save() const {
  if (!dir_[0] || slot_ < 0 || !has_line_) return;
  char path[320], tmp[330];
  snprintf(path, sizeof(path), "%s/track%d.txt", dir_, slot_);
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  FILE* f = fopen(tmp, "w");
  if (!f) {
    nbt::app::log_info("track not kept: %s", tmp);
    return;
  }
  const size_t n = has_outline_ ? outline_n_ : 0;
  fprintf(f, "TRACK 1\n%.7f %.7f %.2f %.2f %.4f %.4f %d %u %u\n", lat0_, lon0_,
          static_cast<double>(line_.x), static_cast<double>(line_.y),
          static_cast<double>(dir_v_.x), static_cast<double>(dir_v_.y), has_dir_ ? 1 : 0,
          record_ms_, static_cast<unsigned>(n));
  for (size_t i = 0; i < n; ++i) {
    fprintf(f, "%.2f %.2f %u\n", static_cast<double>(outline_[i].x),
            static_cast<double>(outline_[i].y), ref_t_[i]);
  }
  const bool ok = fclose(f) == 0;
  if (ok) rename(tmp, path);
}

bool Lap::load(int slot) {
  char path[320];
  snprintf(path, sizeof(path), "%s/track%d.txt", dir_, slot);
  FILE* f = fopen(path, "r");
  if (!f) return false;
  int version = 0, has_dir = 0;
  double lat0 = 0, lon0 = 0;
  float lx = 0, ly = 0, dx = 0, dy = 0;
  unsigned record = 0, n = 0;
  bool ok = fscanf(f, "TRACK %d", &version) == 1 && version == 1 &&
            fscanf(f, "%lf %lf %f %f %f %f %d %u %u", &lat0, &lon0, &lx, &ly, &dx, &dy, &has_dir,
                   &record, &n) == 9 &&
            n <= kOutlineMax;
  if (ok) {
    // Near the car? The line, in this session's frame.
    const double cos_t = cos(lat0 * M_PI / 180.0);
    const double line_lat = lat0 + ly / 110540.0;
    const double line_lon = lon0 + lx / (111320.0 * cos_t);
    const Pt here = local(line_lat, line_lon);
    const Pt zero = {0, 0};
    ok = dist(here, zero) < kNearTrack;
  }
  if (ok) {
    for (unsigned i = 0; i < n && ok; ++i) {
      float x = 0, y = 0;
      unsigned t = 0;
      ok = fscanf(f, "%f %f %u", &x, &y, &t) == 3;
      outline_[i].x = x;
      outline_[i].y = y;
      ref_t_[i] = t;
    }
  }
  fclose(f);
  if (!ok) {
    outline_n_ = 0;
    return false;
  }
  // The track's own frame becomes this session's.
  lat0_ = lat0;
  lon0_ = lon0;
  cos0_ = cos(lat0 * M_PI / 180.0);
  line_.x = lx;
  line_.y = ly;
  dir_v_.x = dx;
  dir_v_.y = dy;
  has_dir_ = has_dir != 0;
  has_line_ = true;
  outline_n_ = n;
  has_outline_ = n >= 8;
  record_ms_ = has_outline_ ? record : 0;
  slot_ = slot;
  nbt::app::log_info("track %d: %u points, record %u ms", slot, n, record_ms_);
  return true;
}

void Lap::try_load() {
  tried_load_ = true;
  if (!dir_[0]) return;
  for (int i = 0; i < kTracks; ++i) {
    if (load(i)) {
      ++generation_;
      return;
    }
  }
}

}  // namespace track
