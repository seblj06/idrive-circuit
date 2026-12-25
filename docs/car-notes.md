<!-- SPDX-License-Identifier: MPL-2.0 -->
# What was found on the car (F87 M2, N55, DCT, NBT Evo ID6)

Seen in this one car's logs. Use at your own risk; another car may differ.

## Read

| What | Unit | Request |
| --- | --- | --- |
| Tyre sensors, one per wheel | DSC 0x29 | `22 DC98` … `22 DC9B`: bytes 5-6 pressure in mbar (low byte first), byte 7 temperature; the sensor sleeps when the car stands |
| Gearbox oil | gearbox 0x18 | `22 DE31` on the double-clutch gearbox |
| Engine page | engine 0x12 | `22 586F` oil, `22 4205` / `22 4201` boost, `22 480B` pedal, `22 5889` lambda, `22 4A49` timing, OBD `01 23` rail pressure, `01 0C` rpm |
| Steering | steering 0x30 | `22 DB57` |
| Wheel speeds | DSC 0x29 | `22 DBE4`, 1/100 km/h |
| Brake pressure | DSC 0x29 | `22 DBE5` |

## Exhaust flap (engine 0x12)

`2F 60 FD 03 14 FE` open · `2F 60 FD 03 23 28` closed · `2F 60 FD 00` back to
automatic. Accepted while moving.

## Lamps, front body module (FEM 0x40)

Identity `22 F1 50` → `62 F1 50 0F 16 B0`. In an extended session (`10 03`),
`2E D5 42 00 <function> 00 <time/10 ms>` flashes a lamp function, then `10 01`.

Functions: 01 position, 03 low beam, 04 daytime, 05 high beam, 08 front fog,
09/0A cornering, 0C brake, 0E rear fog, 0F reverse, 10/11 parking, 12 hazard,
13 interior. 06/07 (indicators left/right) are refused by the module.

## Lamp outputs, switched directly

- Front module 0x40: `2F 45 01 03 <output> <01|00>` on/off, `2F 45 01 00 <output>`
  gives the output back. Indicators: 0D/0E front left/right, 10/11 side left/right.
- Rear module 0x72 (identity `0F 16 C0`), in an extended session:
  `2E 45 01 <output> <01|00>`. Indicators: 20/21 rear left/right.

## NBT Manager

With version 0.32.4 the manager never considered this car standing, so every
control rule of the package carries `drive`, and the application checks the
speed itself (OBD `01 0D`) before the standstill-only patterns.
