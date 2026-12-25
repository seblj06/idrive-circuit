// SPDX-License-Identifier: MPL-2.0
/* Lap timing against a path whose lap time is known: an oval driven at a
 * steady speed, positions once a second (as a slow receiver gives them) and
 * five times a second, each read a little late. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lap.hpp"

#include "nbt/app/log.hpp"
namespace nbt { namespace app {
void log_info(const char*, ...) {}
} }

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { ++failures; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const double kLat0 = 43.364, kLon0 = 6.329;
/* An oval of 2 x 600 m straights and two half circles of radius 80 m. */
static const double kStraight = 600, kRadius = 80;
static double lap_length() { return 2 * kStraight + 2 * M_PI * kRadius; }
static void oval(double s, double* x, double* y) {
  const double L = lap_length();
  s = fmod(s, L);
  if (s < kStraight) { *x = s; *y = 0; return; }
  s -= kStraight;
  if (s < M_PI * kRadius) { const double a = s / kRadius; *x = kStraight + kRadius * sin(a); *y = kRadius - kRadius * cos(a); return; }
  s -= M_PI * kRadius;
  if (s < kStraight) { *x = kStraight - s; *y = 2 * kRadius; return; }
  s -= kStraight;
  const double a = s / kRadius; *x = -kRadius * sin(a); *y = kRadius + kRadius * cos(a);
}
static void to_geo(double x, double y, double* lat, double* lon) {
  *lat = kLat0 + y / 110540.0;
  *lon = kLon0 + x / (111320.0 * cos(kLat0 * M_PI / 180.0));
}

/* Drives `laps` laps at `speed` m/s (lap `fast_lap`, from 1, 5 % faster),
 * positions every `period_ms`; the line is set at s = 250 m while moving.
 * Returns the worst error of a lap time, ms. */
static double drive(track::Lap* lap, int period_ms, double speed, int laps, int fast_lap,
                    unsigned seed, float* gap_at_end) {
  srand(seed);
  const double L = lap_length();
  double s = 100, t = 1000;  // ms
  bool line = false;
  double worst = 0;
  int seen = 0;
  double expected_ms = 0;
  while (seen < laps) {
    const int lap_no = static_cast<int>((s - 250) / L) + 1;  // the lap being driven
    const double v = (line && lap_no == fast_lap) ? speed * 1.05 : speed;
    const double dt = period_ms / 1000.0;
    s += v * dt;
    t += period_ms;
    double x, y, la, lo;
    oval(s, &x, &y);
    to_geo(x, y, &la, &lo);
    const uint64_t read_at = static_cast<uint64_t>(t) + static_cast<unsigned>(rand() % 30);  // read late
    lap->sample(read_at, la, lo, static_cast<float>(v * 3.6));
    if (!line && s >= 250) {
      CHECK(lap->set_line_here(read_at), "line not set");
      line = true;
    }
    if (lap->laps() != seen) {
      seen = lap->laps();
      expected_ms = L / ((seen == fast_lap) ? speed * 1.05 : speed) * 1000.0;
      const double err = fabs(static_cast<double>(lap->last_ms()) - expected_ms);
      if (err > worst) worst = err;
    }
    if (t > 3600e3) { CHECK(false, "no laps after an hour"); break; }
  }
  float gap = 0;
  if (gap_at_end) *gap_at_end = lap->delta(&gap) ? gap : 999.0f;
  return worst;
}

int main() {
  char dir[] = "/tmp/laptestXXXXXX";
  if (!mkdtemp(dir)) return 2;

  {  // One position a second, 40 m/s.
    track::Lap lap;
    lap.set_dir(dir);
    float gap = 0;
    const double worst = drive(&lap, 1000, 40, 4, 3, 1, &gap);
    printf("1 Hz: worst lap error %.0f ms, record %u ms, best %u ms\n", worst, lap.record_ms(), lap.best_ms());
    CHECK(worst < 120, "1 Hz lap error %.0f ms", worst);
    CHECK(lap.has_outline(), "no outline");
    const double fast = lap_length() / (40 * 1.05) * 1000;
    CHECK(fabs(lap.best_ms() - fast) < 120, "best %u, expected %.0f", lap.best_ms(), fast);
    CHECK(fabs(lap.record_ms() - fast) < 120, "record %u", lap.record_ms());
  }
  {  // The track is found again, with its record; a slower lap shows a positive gap.
    track::Lap lap;
    lap.set_dir(dir);
    double la, lo, x, y;
    oval(100, &x, &y);
    to_geo(x, y, &la, &lo);
    lap.sample(500, la, lo, 0);
    CHECK(lap.has_line() && lap.has_outline(), "track not found again");
    CHECK(lap.record_ms() > 0, "record not kept");
    // Drive at 40 m/s: 5 % slower than the record lap.
    const double L = lap_length();
    double s = 100, t = 1000;
    float gap = 0, last_gap = 0;
    bool had_gap = false;
    while (lap.laps() < 2 && t < 600e3) {
      s += 40 * 0.2;
      t += 200;
      oval(s, &x, &y);
      to_geo(x, y, &la, &lo);
      lap.sample(static_cast<uint64_t>(t), la, lo, 144);
      if (lap.laps() == 1 && lap.delta(&gap)) {
        had_gap = true;
        last_gap = gap;
      }
    }
    const double expected_gap = L / 40 - L / 42;  // at the end of the lap
    printf("5 Hz: gap near the end of a slower lap %.2f s (expected about %.2f)\n", last_gap, expected_gap);
    CHECK(had_gap, "no gap shown");
    CHECK(fabs(last_gap - expected_gap) < 0.25, "gap %.2f", last_gap);
    CHECK(fabs(lap.last_ms() - L / 40 * 1000) < 60, "5 Hz lap %u", lap.last_ms());
  }
  {  // Five positions a second, 55 m/s, another place: a new track beside the first.
    track::Lap lap;
    lap.set_dir(dir);
    const double worst = drive(&lap, 200, 55, 3, 0, 7, NULL);
    printf("5 Hz: worst lap error %.0f ms\n", worst);
    CHECK(worst < 60, "5 Hz lap error %.0f ms", worst);
  }
  printf(failures ? "FAILED (%d)\n" : "OK\n", failures);
  return failures ? 1 : 0;
}
