<!-- SPDX-License-Identifier: MPL-2.0 -->
# Guide, A to Z

**English** · [Français](guide.fr.md)

Everything from an untouched car to a track dash feeding RaceChrono. Read
[DISCLAIMER.md](../DISCLAIMER.md) first.

## 1. What you need

- A BMW with iDrive **NBT Evo (ID6)**. Tested on an M2 F87 N55 DCT.
- A phone, and a PC for the first installation of NBT Manager.
- For RaceChrono: RaceChrono Pro and, ideally, an external GPS.

## 2. Install NBT Manager on the car

NBT Manager is what runs applications on iDrive. It is not part of this repository.

1. Follow the [NBTFoundry](https://github.com/NBTFoundry) projects:
   [installer](https://github.com/NBTFoundry/installer) to put it on the head
   unit, [mobile-app](https://github.com/NBTFoundry/mobile-app) for the phone app.
2. Pair the phone with the car as those projects describe.

Version used here: NBT Manager 0.32.4.

## 3. Install Circuit

1. Download [release/developer-public.pem](../release/developer-public.pem)
   and [prebuilt/track-0.16.1.nbt](../prebuilt).
2. In the NBTFoundry phone app, add the developer key (Developer keys) with
   the `.pem` file. The car asks you to confirm.
3. Send the `.nbt` file to the car. The iDrive screen shows what the
   application asks for (car data, diagnostics, network): approve.
4. The application appears in the iDrive menu as **Circuit**.

Only the `.nbt` is installed. The rest of the repository is source code.

## 4. Settings

In NBT Manager, the settings of Circuit:

| Setting | Purpose |
| --- | --- |
| Source | `auto` = the real car, `demo` = made-up data |
| Huile / Eau / Boite / Admission max | Oil, coolant, gearbox, intake limits: the value turns orange, then red |
| Pneus AV / AR cible | Default front / rear target pressure |
| Carburant mini, Batterie mini | Low fuel and low battery warnings |
| Pneus (lecture DSC) | Reads the tyre sensors through the DSC |
| Pont RaceChrono | `on` to send data to RaceChrono |
| Debug log | Detailed log, to look for a fault |

The interface is in French.

## 5. Controls

- **Turn the knob** or **touch a tab**: change page.
- **BACK**: cancel; held long: close the application.

| Page | Action | Effect |
| --- | --- | --- |
| CIRCUIT | Push the knob twice within 5 s | Sets the start line where the car is |
| CIRCUIT | OPTION twice within 5 s | Forgets this session's laps |
| CIRCUIT | Touch a tyre, then the knob | Sets that wheel's target pressure (green within ±0.15 bar) |
| DASH | Touch the gear, then the knob | Sets the rev limit (3000–8000 rpm, steps of 50) |
| FEUX | OPTION or touch | Chooses the pattern |
| FEUX | Push the knob | Starts / stops |
| CLAPET | Push the knob | Sends the chosen mode |
| Any | Favourite key 3 | Strobe (standing only) |
| Any | Favourite key 4 | Safety car 2 on / off |

Favourite keys reach the application only while it is on screen, and iDrive
reacts to them as well.

## 6. First session on track

1. Open Circuit before leaving: the tyre sensors wake up once the car moves.
2. On the CIRCUIT page, cross the line and push the knob twice (or do it
   standing on the line: timing starts at the first pass).
3. The first whole lap becomes the reference outline. Up to 8 tracks are
   kept and found again within 3 km of their line.
4. Drive on the DASH page. The whole screen flashes red at your rev limit.

## 7. Lamps and exhaust flap

- **AVANT, ARRIÈRE, CROISÉ, SHOW, STROBO**: standing only (3 km/h at most).
- **SAFETY CAR**: the front module's hazard function, in short flashes.
- **SAFETY CAR 2**: direct control of the front then the rear indicators, 3
  flashes each, looping, at any speed, for as long as you want.
- While a safety car runs, every page shows an amber frame and a "SAFETY CAR" plate.
- **CLAPET**: auto / open / closed, also while moving.

These go through the car's diagnostics. At the end the application switches
the outputs off and gives control back to the modules. Closed track only,
at your own risk.

## 8. RaceChrono

See [racechrono.md](racechrono.md): ready-made vehicle profile and channel table.

## 9. Troubleshooting

- **It will not install**: the developer key is missing, or NBT Manager is
  too old (bridge 1.21 needed).
- **No tyre values when standing**: normal, the sensors sleep. Drive a few minutes.
- **Lamps "not allowed"**: the diagnostics permission was not accepted at installation.
- **Anything else**: set "Debug log" to on, reproduce, fetch the
  application's log with the phone app and open an issue with it.

## 10. Known limits

- Tested on one car.
- Refresh rates depend on how fast the car answers.
- Direct lamp control lights one corner after the other, not all four exactly together.
- The application must stay on screen to work.
