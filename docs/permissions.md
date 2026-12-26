<!-- SPDX-License-Identifier: MPL-2.0 -->
# Editions, permissions and data sharing

## The catalogue edition only reads

`make native` builds it; `release/package.args` describes its package.

| Permission | What for | What is sent to the car |
| --- | --- | --- |
| `car-data` | GPS position, speed, rpm, gear, pedal, steering, temperatures, fuel | nothing (iDrive's own data) |
| `most`, receive only | the tyre messages iDrive already receives | nothing |
| `diag` `12:read` (engine) | oil, boost, rail pressure, lambda, speed | `01 <pid>`, `22 <id>` |
| `diag` `18:read` (gearbox) | gearbox oil temperature | `22 DE 31` |
| `diag` `29:read` (DSC) | tyre pressures and temperatures, wheel speeds, brake pressure | `22 DC 98..9B`, `22 DB E4`, `22 DB E5` |
| `diag` `30:read` (steering) | steering angle | `22 DB 57` |
| `net` | RaceChrono, see below | nothing by itself |
| `service` | timing, graphs and RaceChrono go on off screen | nothing more |
| `status`, `live-settings`, `wifi`, `touch` | status line, settings, the Wi-Fi's name and address on the R.CHRONO page, fingers | nothing |

How "only reads" is kept, three times over:

1. The package asks for the `read` class alone, so NBT Manager refuses any
   write (`2E`), output control (`2F`), routine (`31`), session (`10`) or
   fault-code request on the head unit, whatever the program does.
2. The code that sends such requests (`src/controls.cpp`) is not compiled
   into this edition; `src/no_controls.cpp` stands in.
3. Every diagnostic request of the program goes through one function
   (`DiagSource::dreq`), which in this edition passes `01` and `22` only.

`tests/test_lights.py` (`ReadOnlyTest`) presses the keys that start a lamp
pattern in the full edition and checks a stand-in car saw reads alone.

With nothing switched on the car, there is nothing to restore when the screen
is taken, the service stops or a diagnostic exchange is cut: a read that gets
no answer is simply asked again later.

## RaceChrono: what is shared, and with whom

Off by default (setting "RaceChrono (envoi Wi-Fi)"). When on:

- Port 35000: an ELM327-style adapter. The phone's application can ask the
  engine's standard OBD values (`01`), read identifiers (`22`) of the four
  units above, and `22 C1 00`, which the application answers itself with the
  values its pages show. Anything else is refused in the application
  (`outside()` in `src/data.cpp`) and again by the `read` policy.
- Ports 35001 and 35002: `$RC3` lines, twenty a second, write-only: what the
  client sends is dropped.
- What goes out: steering, pedals, brake pressure, speed, rpm, gear,
  accelerations, tyre pressures and temperatures, oil, coolant, gearbox,
  intake and outside temperatures, fuel, voltage, wheel speeds, torque.
  **No GPS position, no identity of the car, no lap or track data.**
- Who can reach them: NBT Manager opens the three ports in its packet filter
  only on `uap0` (the CarPlay hotspot) and `wfd0` (the Wi-Fi Direct group),
  only while the application runs (signed `bridge-net` rules). The sockets
  listen on every address, since the phone's network may come up after the
  application; so the application checks each connection again and keeps it
  only when it arrived on the address of one of the interfaces named in
  `NBT_NET` (`came_in_allowed` in `src/bridge.cpp`). While none of them has an
  address it can read, it refuses every connection. One client at a time.
  No traffic leaves the car: the application never connects out.

## The full edition

`make EDITION=full native`, `release/package-full.args`, package
`track-full-<version>.nbt`. Not offered to the catalogue. It adds
`src/controls.cpp` and these requests, and nothing else:

| Unit | Requests | For |
| --- | --- | --- |
| `12` engine | `2F 60 FD 00`, `2F 60 FD 03 ..` | exhaust flap: auto, open, closed |
| `40` front body module | `10 03`, `10 01`, `2E D5 42 00 <lamp> 00 <time>` | timed lamp flashes, safety car |
| `40` front body module | `2F 45 01 03 <0D or 0E> <on/off>`, `2F 45 01 00 <output>` | safety car 2, front indicators |
| `72` rear body module | `10 03`, `10 01`, `2E 45 01 <20 or 21> <on/off>` | safety car 2, rear indicators |

NBT Manager's policy is per unit and per class, so `control` there covers the
whole class on those three units; the list above is what the program sends.
Known limits, unchanged from 0.17.0: the safety car goes on in the background,
and safety car 2 gives the indicators back in its own closing steps. What the
modules do if the service is killed between two of them has not been tried on
the car. Use it on a closed track, at your own risk.
