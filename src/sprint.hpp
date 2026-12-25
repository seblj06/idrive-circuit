// SPDX-License-Identifier: MPL-2.0
/* Acceleration times from the car's speed: 0 to 100 km/h from a standing
 * start, and 100 to 200. As fine as the speed's own steps and rhythm allow:
 * a time between two readings is placed by where the speed passes the mark. */
#ifndef TRACK_SPRINT_HPP
#define TRACK_SPRINT_HPP

#include <stdint.h>

namespace track {

class Sprint {
 public:
  enum State { kWait, kReady, kRunning };

  Sprint()
      : has_prev_(false), prev_(0), prev_t_(0), still_since_(0), ready_(false), run0_(false),
        run1_(false), start0_(0), start1_(0), t100_(0), t200_(0), count_(0) {}

  /* The speed at `now_ms`; `known` false when the car gives none. True when
   * a time was just taken. */
  bool sample(uint64_t now_ms, float kph, bool known) {
    if (!known) {
      has_prev_ = ready_ = run0_ = run1_ = false;
      still_since_ = 0;
      return false;
    }
    bool taken = false;
    if (kph < 0.5f) {
      if (!still_since_) still_since_ = now_ms;
      if (now_ms - still_since_ >= 1000) ready_ = true;
      run0_ = run1_ = false;
    } else {
      still_since_ = 0;
      if (ready_ && has_prev_ && prev_ < 0.5f) {
        run0_ = true;
        start0_ = now_ms;
      }
      ready_ = false;
    }
    if (has_prev_ && kph != prev_) {
      if (prev_ < 100 && kph >= 100) {
        const uint64_t at = cross(100, kph, now_ms);
        if (run0_) {
          run0_ = false;
          // No car does it in less: a jump in the speed, not a run.
          if (at - start0_ >= 1500) {
            t100_ = static_cast<uint32_t>(at - start0_);
            taken = true;
            ++count_;
          }
        }
        run1_ = true;
        start1_ = at;
      } else if (run1_ && prev_ < 200 && kph >= 200) {
        const uint64_t took = cross(200, kph, now_ms) - start1_;
        run1_ = false;
        if (took >= 2000) {
          t200_ = static_cast<uint32_t>(took);
          taken = true;
          ++count_;
        }
      }
      // Lifting ends a run.
      if (run0_ && (kph < prev_ - 3 || now_ms - start0_ > 60000)) run0_ = false;
      if (run1_ && (kph < 97 || now_ms - start1_ > 90000)) run1_ = false;
    }
    if (!has_prev_ || kph != prev_) {
      prev_ = kph;
      prev_t_ = now_ms;
      has_prev_ = true;
    }
    return taken;
  }

  State state() const { return run0_ || run1_ ? kRunning : ready_ ? kReady : kWait; }
  uint32_t t100_ms() const { return t100_; }  // the last one; 0: none
  uint32_t t200_ms() const { return t200_; }
  unsigned count() const { return count_; }

 private:
  uint64_t cross(float mark, float kph, uint64_t now_ms) const {
    const float f = (mark - prev_) / (kph - prev_);
    return prev_t_ + static_cast<uint64_t>(static_cast<float>(now_ms - prev_t_) * f);
  }

  bool has_prev_;
  float prev_;
  uint64_t prev_t_, still_since_;
  bool ready_, run0_, run1_;
  uint64_t start0_, start1_;
  uint32_t t100_, t200_;
  unsigned count_;
};

}  // namespace track

#endif
