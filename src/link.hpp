// SPDX-License-Identifier: MPL-2.0
#ifndef TRACK_LINK_HPP_
#define TRACK_LINK_HPP_

#include <stddef.h>
#include <stdint.h>

#include "data.hpp"
#include "lap.hpp"
#include "ui.hpp"

/* The application in two processes (capability `service`, NBT Manager's
 * docs/service-bridge.md). The service has no screen: it reads the car,
 * times the laps, serves RaceChrono and plays the lamps, and goes on when
 * iDrive takes the screen. The screen process then only draws: it sends
 * what the driver does (an Event) and is sent what to show (a Picture),
 * over a local socket in the data folder both share. Without the grant
 * there is one process, as before. */

namespace track {

/* What the screen is to show: the arguments of the Screen's calls. */
struct Picture {
  enum { kMagic = 0x54524B31, kVersion = 1 };  // "TRK1"
  uint32_t magic, version, size, sequence;
  int page;
  bool flash, safety;
  StoreImage store;
  Lap lap;
  Limits limits;
  // The Status, its texts held here.
  int tyre_edit, fuel_laps;
  bool rev_edit, has_circuit, has_banner;
  uint32_t shown_lap_ms;
  char circuit[64], source[64], banner[128];
  char status_line[16];  // the manager's status line
  // The pages' own; read for the page shown.
  History history;
  FlapView flap;
  LightsView lights;
  BridgeView bridge;
  DriveView drive;
  TestView test;
  LapRow rows[200];
  int row_count;
  uint32_t best_ms;
};

/* What the driver did, as the screen process saw it. */
struct Event {
  enum Kind { kKey = 1, kTap = 2, kFavourite = 3 };
  uint32_t magic;
  int kind;
  int key;        // kKey: a NavKey; kFavourite: its number, 1-8
  int tab, flap_row, light_row, wheel;  // kTap: where the finger was, -1 each when not there
  int rev;        // kTap: on the dash's gear panel
};

/* The service's end: one screen process at a time. */
class ServiceLink {
 public:
  ServiceLink();
  ~ServiceLink();
  bool start(const char* data_dir);
  void stop();
  bool connected() const { return client_ >= 0; }
  /* Takes a new screen process, reads what it sent; true with an event. */
  bool next(Event* event);
  /* Sends the picture, or drops it while the last one is still on its way. */
  void send(const Picture& picture);
  /* Sleeps until an event arrives or the time is up. */
  void wait(int ms);

 private:
  ServiceLink(const ServiceLink&);
  ServiceLink& operator=(const ServiceLink&);
  void drop();
  int listen_fd_, client_;
  char path_[300];
  uint8_t* out_;  // a picture on its way
  size_t out_size_, out_done_;
  uint8_t in_[sizeof(Event)];
  size_t in_n_;
};

/* The screen process's end. */
class ViewerLink {
 public:
  ViewerLink();
  ~ViewerLink();
  void set_dir(const char* data_dir);
  bool connect_now();
  bool connected() const { return fd_ >= 0; }
  void send(const Event& event);
  /* Reads what arrived; true when `picture` is a newer whole one. */
  bool latest(Picture* picture);
  void close_now();

 private:
  ViewerLink(const ViewerLink&);
  ViewerLink& operator=(const ViewerLink&);
  int fd_;
  char path_[300];
  uint8_t* in_;
  size_t in_n_;
};

}  // namespace track

#endif
