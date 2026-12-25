<!-- SPDX-License-Identifier: MPL-2.0 -->
# RaceChrono

**English** · [Français](racechrono.fr.md)

Circuit can feed RaceChrono over the car's Wi-Fi, with RaceChrono's own
channel names. Set the application's "Pont RaceChrono" setting to `on` and
keep Circuit on screen.

## How it works

The application pretends to be an ELM327 Wi-Fi OBD-II adapter on TCP port
35000. RaceChrono asks one question, the PID `0x22C100`, and the application
answers at once with 33 values from its own memory; that question is not
passed to the car. Every RaceChrono channel is a custom OBD-II channel on
that same PID with an equation that says where its two bytes are, so one
answer feeds them all.

Other OBD-II requests are passed to the car, read-only, for the engine,
gearbox, DSC and steering units only.

## Setup

1. Join the car's Wi-Fi with the phone.
2. In RaceChrono, add an OBD-II reader of type ELM327 Wi-Fi: the IP address
   shown on the R.CHRONO page, port 35000.
3. Import the ready-made vehicle profile:
   [racechrono/vehicle_bmw_m2_f87_circuit.rcz](../racechrono). Or create the
   channels by hand from the table below (PID `0x22C100`, OBD-II header empty).
4. Check on the R.CHRONO page that the state reads "CONNECTÉ".

## Channels

| Data | RaceChrono channel | Unit sent | Equation |
| --- | --- | --- | --- |
| Check value: must read 1234 | — | | `bytesToInt(raw, 1, 2)` |
| Speed | Speed | m/s | `bytesToInt(raw, 9, 2) / 36` |
| Steering angle | Steering angle | ° | `bytesToInt(raw, 3, 2) / 10` |
| Accelerator pedal | Accelerator pedal position | % | `bytesToInt(raw, 5, 2) / 10` |
| Brake pressure | Brake pressure | kPa | `bytesToInt(raw, 7, 2) * 10` |
| Brake contact | Brake pedal position | 0 / 100 % | `bytesToInt(raw, 65, 2) * 100` |
| Engine speed | Engine RPM | rpm | `bytesToInt(raw, 11, 2)` |
| Gear (raw code) | Gear |  | `bytesToInt(raw, 13, 2)` |
| Lateral g | Lateral acceleration | g | `bytesToInt(raw, 15, 2) / 1000` |
| Longitudinal g | Longitudinal acceleration | g | `bytesToInt(raw, 17, 2) / 1000` |
| Tyre pressure FL | Tyre pressure, LF | kPa | `bytesToInt(raw, 19, 2)` |
| Tyre pressure FR | Tyre pressure, RF | kPa | `bytesToInt(raw, 21, 2)` |
| Tyre pressure RL | Tyre pressure, LR | kPa | `bytesToInt(raw, 23, 2)` |
| Tyre pressure RR | Tyre pressure, RR | kPa | `bytesToInt(raw, 25, 2)` |
| Tyre temperature FL | Tyre temperature, LF | °C | `bytesToInt(raw, 27, 2) / 10` |
| Tyre temperature FR | Tyre temperature, RF | °C | `bytesToInt(raw, 29, 2) / 10` |
| Tyre temperature RL | Tyre temperature, LR | °C | `bytesToInt(raw, 31, 2) / 10` |
| Tyre temperature RR | Tyre temperature, RR | °C | `bytesToInt(raw, 33, 2) / 10` |
| Oil | Engine oil temperature | °C | `bytesToInt(raw, 35, 2) / 10` |
| Coolant | Engine coolant temperature | °C | `bytesToInt(raw, 37, 2) / 10` |
| Gearbox | Gearbox temperature | °C | `bytesToInt(raw, 39, 2) / 10` |
| Intake air | Intake air temperature | °C | `bytesToInt(raw, 41, 2) / 10` |
| Outside air | Ambient air temperature | °C | `bytesToInt(raw, 43, 2) / 10` |
| Fuel | Fuel level (volume) | L | `bytesToInt(raw, 45, 2) / 10` |
| Battery | Battery voltage | V | `bytesToInt(raw, 47, 2) / 100` |
| Wheel speed FL | Wheel speed, LF | m/s | `bytesToInt(raw, 49, 2) / 36` |
| Wheel speed FR | Wheel speed, RF | m/s | `bytesToInt(raw, 51, 2) / 36` |
| Wheel speed RL | Wheel speed, LR | m/s | `bytesToInt(raw, 53, 2) / 36` |
| Wheel speed RR | Wheel speed, RR | m/s | `bytesToInt(raw, 55, 2) / 36` |
| Engine torque | Engine torque | Nm | `bytesToInt(raw, 59, 2)` |
| Fuel rate | Engine fuel rate | l/h | `bytesToInt(raw, 63, 2) / 10` |

RaceChrono's "raw" starts at the last byte of the PID echo, which is why the
offsets are odd numbers. Units: RaceChrono converts from its base units
(speed in m/s, pressure in kPa) to the ones you display.

A value of 0 means the car has not given it lately (sleeping tyre sensors
when standing, for instance).

## What is verified

- Verified on the car: RaceChrono connects and reads the live answer; the
  offsets above match a captured answer.
- Not verified: the import of the profile file, the units RaceChrono expects
  for fuel level and fuel rate, the real update rate. The channel ids of the
  profile follow a
  [forum thread on the file format](https://racechrono.com/forum/d/2659-2659),
  not official documentation. Compare speed and pressures with the dash
  after importing.

## The other way: RaceChrono DIY ($RC3)

Ports 35001 and 35002 send RaceChrono's `$RC3` lines 20 times a second
("RaceChrono DIY" device over TCP/IP). It needs no channel setup, but the
channels keep the names "Analog 1…15" and RaceChrono takes one DIY device at
a time. The R.CHRONO page lists which value is on which analogue channel.
