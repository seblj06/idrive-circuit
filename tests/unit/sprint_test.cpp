// SPDX-License-Identifier: MPL-2.0
/* Sprint: a standing start timed to 100 km/h by where the speed passes the
 * mark, 100 to 200 after it, and no time from a rolling start or a lift. */
#include <assert.h>
#include <stdio.h>

#include "sprint.hpp"

int main() {
  using track::Sprint;
  {
    Sprint s;
    uint64_t t = 0;
    for (; t < 2000; t += 50) s.sample(t, 0, true);
    assert(s.state() == Sprint::kReady);
    // 20 km/h a second, a reading every 100 ms: 100 km/h five seconds after the first move.
    const uint64_t t0 = t;
    bool taken = false;
    for (int i = 1; i <= 120; ++i) {
      t = t0 + static_cast<uint64_t>(i) * 100;
      taken = s.sample(t, 2.0f * static_cast<float>(i), true) || taken;
      if (i == 20) assert(s.state() == Sprint::kRunning);
    }
    assert(taken);
    // The first reading above 0 is the start (2 km/h, 100 ms in): 4.9 s to 100, 5.0 s to 200.
    assert(s.t100_ms() >= 4850 && s.t100_ms() <= 4950);
    assert(s.t200_ms() >= 4950 && s.t200_ms() <= 5050);
    assert(s.count() == 2);
  }
  {
    Sprint s;  // rolling: no 0-100, but 100-200
    uint64_t t = 0;
    for (int i = 0; i <= 80; ++i, t += 100) s.sample(t, 50.0f + 2.0f * static_cast<float>(i), true);
    assert(s.t100_ms() == 0 && s.t200_ms() > 0);
  }
  {
    Sprint s;  // a lift ends the run
    uint64_t t = 0;
    for (; t < 2000; t += 50) s.sample(t, 0, true);
    for (int i = 1; i <= 30; ++i, t += 100) s.sample(t, 2.0f * static_cast<float>(i), true);
    s.sample(t, 50, true);
    t += 100;
    for (int i = 0; i <= 40; ++i, t += 100) s.sample(t, 50.0f + 2.0f * static_cast<float>(i), true);
    assert(s.t100_ms() == 0);
  }
  {
    Sprint s;  // no speed known: nothing
    s.sample(0, 0, false);
    assert(s.state() == Sprint::kWait);
  }
  printf("OK sprint\n");
  return 0;
}
