<!-- SPDX-License-Identifier: MPL-2.0 -->
# Developer log

Version-by-version notes written during development, oldest first. For the user documentation see the [README](../README.md).

A track-day screen for BMW NBT Evo (iDrive 6) under
[NBT Manager](https://github.com/NBTFoundry/manager), on the
[NBT App SDK](https://github.com/NBTFoundry/sdk). One page: lap times from the
car's position with the lap's outline learned on the way, the gap to the best
lap, tyre pressures, oil, coolant, gearbox and intake temperatures, fuel,
battery, outside temperature and a g meter. Limits turn a value orange, then red.

**Status: 0.1.0, not yet run in a car.** Never interact with it while driving.

## Controls

| Control | Does |
| --- | --- |
| Knob pushed, twice within 5 s | Sets the start line where the car is. Moving: the lap starts there. Standing: at the first pass |
| OPTION, twice within 5 s | Forgets this session's laps (the track and its record stay) |
| BACK | Cancels a question; held long, closes |

The first whole lap after a line is set becomes the outline and the record.
Tracks (up to eight) are kept in the application's data folder and found
again within 3 km of their line.

## Data

| Value | From |
| --- | --- |
| Position | iDrive's car data: `navigation.GPSRawData` |
| Driving page | iDrive's car data, as given (units to be read from a first drive's log): `driving.acceleratorPedal`, `driving.brakeContact`, `driving.steeringWheel`, `driving.gear`, `engine.RPMSpeed`, `engine.torque`, `engine.consumption`. `engine.consumption` is a counter of the fuel burnt (its pace is shown, taken as microlitres), `driving.brakeContact` a set of states (16 and up: a firm foot), not a measure. The wheels' speeds: DSC `22 DBE4`, five numbers of two bytes (four wheels, the car), hundredths of a km/h. The brake pressure: DSC `22 DBE5`, two bytes, signed, tenths of a bar (0 to 90 seen standing) |
| Oil, coolant | `engine.temperature`; the engine computer (OBD 5C, 05) when silent |
| Outside, fuel, g | `sensors.temperatureExterior`, `sensors.fuel`, `driving.acceleration` |
| Intake air, voltage | The engine computer (0x12), read-only: 22 F40F and F442, or OBD mode 01 |
| Gearbox oil | The gearbox computer (0x18), 22 DA12 (raw - 48): to be confirmed on a DCT |
| RaceChrono bridge (setting, off by default) | TCP 35000 on the car's Wi-Fi (`uap0`, `wfd0`): an ELM327's side of the talk (`src/bridge.cpp`), OBD mode 01 and UDS `22` passed to the units the package names through the manager's diagnostics, in turn with the screen's own readings; anything else is answered `NO DATA` without asking the car. Not tried with RaceChrono on a car |
| Tyres | The DSC (0x29), read-only: 22 DC98..DC9B, a wheel sensor each. Bytes 5-6 the pressure in mbar (low byte first, steps of 25), byte 7 the temperature; 6300 and 127 while the sensor sleeps (a parked car), when the pressure kept at the last reset (bytes 8-9) is shown as REF. Seen on an F87, parked and on a drive. Without the DSC, the Vehicle FBlock's messages iDrive itself gets: C02 four pressures in tenths of a bar, C09 four temperatures plus 40 |
| The engine page (the knob turned) | Asked only while that page is shown, read-only, layouts from [iDriveDeck](https://github.com/inotbarnacle/iDriveDeck)'s notes set against an F87 N55's answers on a drive: oil pressure 12 `22 586F` (mbar), boost `22 4205` less `22 4201`, engine speed OBD `0C`, accelerator `22 480B` (0 to 65535), steering wheel 30 `22 DB57` (hundredths of a degree), lambda `22 5889` (4096 is 1), ignition `22 4A49` (tenths of a degree), rail OBD `23`. `22 56D7` (rail) is refused by this engine computer. Boost at full load, the pedal's end and the steering's side are not confirmed |
| Gearbox oil | 18 `22 DE31` on a double-clutch gearbox (38 bytes, degrees, signed, at 20-21), else `22 DA12` less 48 |

The first three values of each car-data name are logged, as the car gives them.

## Build

Needs `../sdk` (with `make toolchain`) and `../manager`.

```sh
make -j"$(nproc)" host test            # desktop build and tests
TRACK_DEMO=1 ./build/nbt-track-host    # a made-up circuit
make native                            # build/nbt-track-native (QNX 6.5, ARMv7)
make APP_KEY=/path/to/key.pem APP_SEQ=1000 package
```

`tests/test_drive.py` drives an oval with positions once a second, as the
manager writes them, and checks the lap times; `tests/unit/lap_test.cpp` checks
the timing alone.

## License

MPL-2.0. Third-party notices in [legal/NOTICE.txt](legal/NOTICE.txt).

## Tyre targets and graphs (0.5.0)

A finger on a tyre's tile (circuit page) sets that wheel's target: the knob
moves it by 0.05 bar, OPTION takes the pressure it has now, the knob pushed,
a finger on it again or 12 s without a move keep it (`tyre_targets` in the
data folder, before the `tyre_front`/`tyre_rear` settings). A tile is green
within 0.15 bar of its target, orange beyond, red from 0.30. The graphs page
draws oil, coolant, gearbox and the four pressures over the last 15 minutes
(a reading every 5 s, kept whatever page is shown, lost when the app closes).

## Look (0.6.0)

A race dash: black, flat panels with a hairline edge, a header with the six
pages' names (a finger on one shows it; the knob as before), state colours on
a tile's left edge and fill, the best lap in purple as timing screens show it.

## Lamps (0.7.0)

The seventh page flashes the exterior lamps: the one request of this
application that is not a read (`bridge-diag` rule `40:read+control+drive`:
NBT Manager 0.32.4 answered status 4 on the car even standing, engine off, in
P, so the standing check is the application's own). The
front electronic module (0x40) times each flash itself (`2E D5 42 00 <lamp>
00 10`, 160 ms); the page sends nothing unless the knob is pushed on it, the
module's `22 F1 50` identity is `0F 16 B0`, it answers `22 D5 42`, and the
engine computer's speed (`01 0D`, asked before every step) is at most 3 km/h.
The module's extended session is opened for the pattern and its default
session asked again whatever happened. The RaceChrono bridge still reaches
only 12, 18, 29 and 30, with reads. Not for the public road.

## Exhaust flap (0.8.0)

The eighth page asks the engine computer for the exhaust flap as a workshop
actuator test does (`bridge-diag` rule `12:read+control`): `2F 60 FD 00`
gives it back to the engine, `2F 60 FD 03 14 FE` holds it open, `2F 60 FD 03
23 28` closed (an engine computer answering 13 is asked the four-byte form).
One request, on the knob, the car standing or moving since 0.8.1 (rule
`12:read+control+drive`, the owner's choice); nothing else is ever written
to the engine computer. Whether it holds while driving and
until when is the engine computer's own and has to be seen on the car.

## Dash (0.9.0)

The page shown first: thirty rev lights filling from both ends to the middle
over 500-8000 rpm (green, yellow, red; the front one lit by degrees and the
reading eased over about 70 ms between the car's 20 values a second, so they
glide), all flashing from 6500; the gear between the tyres' pressures (their
targets' colours) and temperatures; oil, coolant, gearbox, fuel, laps of fuel
left, intake; last, current and best lap. `TRACK_PAGE=8`; the tests start on
the circuit page (`TRACK_PAGE=0`).

## Rev limit flash, strobe (0.10.0)

From the rev limit the whole screen flashes red, three times a second, on
every page; the rev lights flash 500 below it. A finger on the dash's rev
tile sets it with the knob (50 rpm a notch, 3000-8000, default 7000; kept in
`rev_limit` in the data folder). The lamps' page has a fifth pattern, the
strobe: fog and high beams, 80 ms flashes every 160 ms for about five
seconds, the car's speed asked before every third step.

Favourite key 3 of the centre console starts the strobe from any page of the
application (or ends the pattern playing), with the same checks (0.10.1).

## Safety car (0.11.0)

The lamps' sixth pattern: both direction indicators (lighting functions 06
and 07 of the front electronic module's D542 flash; the numbers are those of
the LceLampMapping coding lists, where 05, 08, 01 and 0F are the ones already
used), three 60 ms flashes 150 ms apart, 500 ms dark, again until stopped. No
speed check and no end: the owner's choice, for a car that leads others on a
circuit. It goes on on every page (the header says SAFETY CAR in amber);
the knob on the lamps' page or favourite key 4 on any page stops it, and so
does leaving the application.

On the car (0.11.0) the module took the fog, high beam, position and reverse
flashes, the strobe's 80 ms included, and refused the indicators' 06 (7F 2E
31). 0.11.1 adds a scan to the lamps' page: every function 00-1F once, the
car standing, 300 ms each, taken or refused in the log, and the module's
`22 D5 42` reply logged once.

The scan on the car: functions 00-05 and 08-13 taken, 06, 07 and 14-1F
refused; 12 is the hazard warning lights (seen by the owner). 0.11.2: the
safety car flashes function 12 (60 ms every 130 ms, three times, 500 ms dark).

## Outputs' test (0.12.0)

The lamps' seventh row no longer scans D542's functions: it tries the lamp
output request 4501 of the front (40) and rear (72, new `bridge-diag` rule)
modules on the indicators' outputs (front 0D 0E 10 11, rear 20 21), the car
standing, 400 ms each, the likely byte layouts in turn, every request and
answer in the log (`lights: out ...`). From the modules' descriptions
(EdiabasX SGBD reference, fem_20 and rem_20); nothing of it had been sent to
a car by this application before.

## Safety car 2 (0.12.1)

On the car 0.12.0's test had every request taken at once: front module
`2F 45 01 03 <0D|0E|10|11> <state>` (given back by `2F 45 01 00 <output>`),
rear module (72, identity 0F 16 C0) `2E 45 01 <20|21> <state>` in its
extended session. The lamps' seventh row is now a second safety car on those
outputs (front 0D 0E, rear 20 21): three flashes of eight requests, 500 ms
dark, until stopped, at any speed. Favourite key 4 starts whichever of the
two safety cars was started last from the page (this one at first).

## Safety car 2, faster (0.12.2)

The car answers one request at a time and a lamp's flash costs two, so four
lamps together need eight requests a flash. The ends now take turns: three
flashes of the front pair (0D 0E, four requests each), three of the rear
pair (20 21), and again, with no other pause: each end is dark while the
other flashes. Favourite key 4 always starts this mode. The log's
`lights: direct: N requests in T ms` line gives the real time of a request.

## The safety car's sign (0.12.3)

While either safety car flashes, every page shows an amber frame around the
screen (beating every 300 ms) and an amber SAFETY CAR plate on the lamps'
tab. Both go when the flashing stops.

## A dash to read at a glance (0.13.0)

The dash no longer shows any timing (lap count, gap, last, current and best
lap went; they stay on the circuit and laps pages), nor speed, revs and laps
of fuel left. What remains is larger (64 px figures): the four pressures,
the four tyre temperatures, the gear with the rev limit under it (a finger
on the gear panel sets it), and one row of oil, coolant, gearbox, intake and
fuel.

## Saira Semi Condensed (0.14.0)

Every text is now drawn in Saira Semi Condensed (SemiBold for texts, Bold
for the large figures; SIL OFL 1.1, src/fonts/OFL-Saira.txt), generated by
`python3 tools/make_track_fonts.py <sdk>` from third_party_fonts/.

## The dash's figures at their largest (0.14.1)

The dash's values are drawn at 104 px (track_fonts_numbers_104), the most a
tile takes under its name without touching its edges, and the gear at 200 px
(track_fonts_gear_200, its own characters only).

## RaceChrono's own DIY device (0.15.0)

Beside the ELM327 bridge (port 35000, kept), the head unit now sends
RaceChrono's `$RC3` lines (https://racechrono.com/article/2572) twenty times
a second to a "RaceChrono DIY" device over TCP/IP: no questions, nothing to
declare channel by channel, and nothing more asked of the car than what the
pages already read (a stream being read keeps the wheels' speeds and the
brake pressure asked whatever the page). Two streams, since a line has
fifteen analogue values: port 35001 (g, rpm, gear, steering, pedal, brake
pressure, speed, tyre pressures and temperatures, oil, coolant, gearbox) and
port 35002 (brake contact, intake, outside, fuel, voltage, wheel speeds, DSC
speed, torque, consumption, fuel rate). The page lists the channels.

## RaceChrono with its own channel names (0.16.0)

The `$RC3` channels keep RaceChrono's names (Analog 1...), and RaceChrono
takes one DIY device only. The ELM327 bridge (port 35000) therefore answers
one identifier of its own, `22 C1 00`, without asking the car: 33 signed
16-bit values (bridge.cpp, `circuit_frame`), the first being 1234 to check
the offsets. In RaceChrono's vehicle profile each custom OBD-II channel takes
PID 0x22C100 and `bytesToInt(raw, offset, 2) / scale`; one answer feeds them
all.

## 22 C1 00 on the car (0.16.1)

RaceChrono reads it (its "raw" begins at the identifier's last byte: the
equations' offsets are the frame's plus one). Two values were wrong: a
sleeping tyre's temperature was the application's own "not known" (-1000),
now 0, and the consumption was the raw fuel counter, now left out.

## A service that goes on in the background (0.17.0)

With NBT Manager's `service` capability (docs/service-bridge.md) the package's
one program runs twice. The service (`NBT_ROLE=service`, no screen) reads the
car, times the laps, keeps the graphs, serves RaceChrono and plays the lamps;
it goes on when iDrive takes the screen or the screen is closed. The screen
process only draws: it sends what the driver does (`track::Event`) and is sent
what to show twenty times a second (`track::Picture`, the Screen's arguments)
over `<data>/service.sock` (`src/link.cpp`). The screen gone, the standing lamp
patterns end; the safety car, the timing and RaceChrono go on. Without the
grant, or when no service answers within six seconds, there is one process as
before. `tests/test_service.py` runs both.

## Two editions: the catalogue's only reads (0.18.0)

After the catalogue's review (NBTFoundry/community-apps #37) the application
comes in two editions, from one source tree.

- **catalog** (the default: `make native`, `release/package.args`). It only
  reads. Everything that changes something on the car is in
  `src/controls.cpp`, which this edition does not compile
  (`src/no_controls.cpp` stands in); the lamps' and the flap's pages, their
  two favourite keys and their names in the header are gone (seven pages);
  every diagnostic request goes through `DiagSource::dreq`, which in this
  edition lets `01` and `22` through and nothing else; and the package asks
  for `12:read,18:read,29:read,30:read`: no `control`, no `drive`, no
  lighting module. `tests/test_lights.py` (`ReadOnlyTest`) presses what used
  to start a pattern and checks the stand-in car saw reads alone.
- **full** (`make EDITION=full native`, `release/package-full.args`, package
  `track-full-<version>.nbt`): as 0.17.0, with the lamps, the safety car and
  the exhaust flap. For an owner who builds, signs and installs it himself;
  not offered to the catalogue.

RaceChrono, both editions: the phone's side can only read (`outside()` refuses
anything but `01` and `22`), and each connection is kept only when it came in
on the address of an interface the signed `bridge-net` rules name (`NBT_NET`;
`came_in_allowed` in `src/bridge.cpp`, `SIOCGIFADDR`), on top of NBT Manager's
packet filter, which opens the three ports on `uap0` and `wfd0` alone. While
none of those interfaces has an address the application can read, it refuses
the connection (0.18.1; 0.18.0 kept it and logged): the phone tries again and
is let in once an address can be checked. `tests/test_bridge.py` has the three
cases: the right interface, another one, none with an address. The setting is named "RaceChrono (envoi Wi-Fi)" and the package's
description says what is sent (the values shown, no GPS position), to whom
(the phone on the car's Wi-Fi) and that it is off by default.

Not yet run on the car: 0.18.0 and 0.18.1 were built and tested on a desktop only.
