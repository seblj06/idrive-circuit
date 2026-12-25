// SPDX-License-Identifier: MPL-2.0
/* Elm: what an OBD application says to an ELM327 and what it hears back,
 * with a stand-in for the car. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "bridge.hpp"

namespace {
unsigned g_calls = 0;
uint8_t g_last_ecu = 0;
bool car(void*, uint8_t ecu, const uint8_t* uds, size_t n, uint8_t* answer, size_t capacity, size_t* size) {
  ++g_calls;
  g_last_ecu = ecu;
  (void)capacity;
  if (uds[0] == 0x01 && n == 2) {
    if (uds[1] == 0x0C) {
      const uint8_t a[] = {0x41, 0x0C, 0x1A, 0xF8};
      memcpy(answer, a, sizeof(a));
      *size = sizeof(a);
      return true;
    }
    if (uds[1] == 0x0D) {
      const uint8_t a[] = {0x41, 0x0D, 0x32};
      memcpy(answer, a, sizeof(a));
      *size = sizeof(a);
      return true;
    }
    if (uds[1] == 0x00) {
      const uint8_t a[] = {0x41, 0x00, 0xBE, 0x1F, 0xA8, 0x13};
      memcpy(answer, a, sizeof(a));
      *size = sizeof(a);
      return true;
    }
    const uint8_t no[] = {0x7F, 0x01, 0x12};
    memcpy(answer, no, sizeof(no));
    *size = sizeof(no);
    return true;
  }
  if (uds[0] == 0x22 && n == 3 && ecu == 0x18 && uds[1] == 0xDE && uds[2] == 0x31) {
    answer[0] = 0x62;
    answer[1] = 0xDE;
    answer[2] = 0x31;
    for (int i = 0; i < 10; ++i) answer[3 + i] = static_cast<uint8_t>(i);
    *size = 13;
    return true;
  }
  if (uds[0] == 0x22 && ecu == 0x12) {
    const uint8_t no[] = {0x7F, 0x22, 0x31};
    memcpy(answer, no, sizeof(no));
    *size = sizeof(no);
    return true;
  }
  return false;
}

void expect(track::Elm* elm, const char* in, const char* want) {
  char out[600];
  const size_t n = elm->line(in, out, sizeof(out));
  out[n] = 0;
  if (strcmp(out, want)) {
    fprintf(stderr, "for %s: got [", in);
    for (size_t i = 0; i < n; ++i) fprintf(stderr, out[i] == '\r' ? "\\r" : "%c", out[i]);
    fprintf(stderr, "]\n");
    assert(false);
  }
}
}  // namespace

int main() {
  track::Elm elm(&car, NULL);
  expect(&elm, "ATZ", "ATZ\r\rELM327 v1.5\r\r>");
  expect(&elm, "ate0", "ATE0\rOK\r\r>");
  expect(&elm, "ATL0", "OK\r\r>");
  expect(&elm, "AT SP 6", "OK\r\r>");
  expect(&elm, "ATDPN", "6\r\r>");
  expect(&elm, "ATXYZ", "?\r\r>");
  expect(&elm, "0100", "41 00 BE 1F A8 13 \r\r>");
  expect(&elm, "010C", "41 0C 1A F8 \r\r>");
  expect(&elm, "01 0C 1", "41 0C 1A F8 \r\r>");  // "1": one answer is enough
  expect(&elm, "ATS0", "OK\r\r>");
  expect(&elm, "010D", "410D32\r\r>");
  expect(&elm, "010C0D", "410C1AF80D32\r\r>");  // two at once: one answer
  expect(&elm, "ATS1", "OK\r\r>");
  // A value the engine computer does not have: said once to the car, then answered here.
  unsigned before = g_calls;
  expect(&elm, "0146", "NO DATA\r\r>");
  assert(g_calls == before + 1);
  expect(&elm, "0146", "NO DATA\r\r>");
  assert(g_calls == before + 1);
  // The gearbox, BMW's way: 13 bytes take two frames.
  expect(&elm, "ATSH618", "OK\r\r>");
  expect(&elm, "22DE31", "00D\r0: 62 DE 31 00 01 02 \r1: 03 04 05 06 07 08 09 \r\r>");
  assert(g_last_ecu == 0x18);
  expect(&elm, "ATH1", "OK\r\r>");
  expect(&elm, "22DE31", "7E9 10 0D 62 DE 31 00 01 02 \r7E9 21 03 04 05 06 07 08 09 \r\r>");
  expect(&elm, "ATH0", "OK\r\r>");
  // The engine's refusal comes back as it is; a unit the package does not name is not asked.
  expect(&elm, "ATSH7E0", "OK\r\r>");
  expect(&elm, "224205", "7F 22 31 \r\r>");
  before = g_calls;
  expect(&elm, "ATCEA40", "OK\r\r>");
  expect(&elm, "22F190", "NO DATA\r\r>");
  assert(g_calls == before);
  expect(&elm, "ATCEA", "OK\r\r>");
  // Nothing but reads.
  before = g_calls;
  expect(&elm, "2EF19001", "NO DATA\r\r>");
  expect(&elm, "3101FF00", "NO DATA\r\r>");
  expect(&elm, "1101", "NO DATA\r\r>");
  expect(&elm, "04", "NO DATA\r\r>");
  expect(&elm, "14FFFFFF", "NO DATA\r\r>");
  assert(g_calls == before);
  expect(&elm, "ZZ", "?\r\r>");
  expect(&elm, "", "\r\r>");
  printf("OK elm\n");
  return 0;
}
