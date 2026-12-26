<!-- SPDX-License-Identifier: MPL-2.0 -->
# Circuit — a track-day dash for BMW iDrive 6 (NBT Evo)

**English** · [Français](README.fr.md)

A track-day application that runs on the car's own iDrive screen, under
[NBT Manager](https://github.com/NBTFoundry/manager) (NBTFoundry). Lap timer,
big readable dash, tyres, temperatures, graphs, a RaceChrono bridge, and a few
controls (exhaust flap, lamp patterns).

![The DASH page, running](docs/img/dash.gif)

**[Watch the one-minute demo video](docs/media/circuit-demo.mp4)** (all pages, captions in French).

> **Read this first.** Installing software on a head unit can brick it
> ([DISCLAIMER.md](DISCLAIMER.md)). The **full edition** also *sends diagnostic
> commands* to the car (exhaust flap, lamps); the catalogue edition only reads. Flashing lamps or indicators on
> a public road is illegal in most countries: the lamp pages are for a closed
> track or a standing car, at your own risk. Never operate the screen while
> driving. Not affiliated with BMW AG.

## Two editions

| | Catalogue edition | Full edition |
| --- | --- | --- |
| Package | `prebuilt/track-<version>.nbt` | `prebuilt/track-full-<version>.nbt` |
| What it does to the car | **Reads only.** No command is ever sent | Reads, and on request: exhaust flap, lamp patterns, safety car |
| Diagnostic permission | `read` on engine, gearbox, DSC, steering | the same, plus `control` on engine and the two body modules |
| Pages | 7 (no FEUX, no CLAPET) | 9 |
| Build | `make native` (the default) | `make EDITION=full native` |
| For | everybody; the one submitted to the NBTFoundry catalogue | an owner who accepts the risk, on a closed track |

Both come from the same source: the full edition adds `src/controls.cpp`, the
only file that changes anything on the car. Both carry the same application
id, so only one can be installed at a time (remove one before installing the
other). Details: [docs/permissions.md](docs/permissions.md).

## What it does

| Page | Content |
| --- | --- |
| DASH | 30 shift lights (500–8000 rpm), gear, 4 tyre pressures and temperatures, oil, coolant, gearbox, intake, fuel. Whole screen flashes red at the rev limit you set |
| CIRCUIT | GPS lap timer (the track is learned on site), gap to best lap, tyres with a target pressure per wheel, temperatures, fuel, g meter |
| MOTEUR | Engine values read from the engine computer (boost, rail pressure, lambda, timing…) |
| PILOTAGE | Throttle, brake pressure, steering, four wheel speeds, torque |
| TOURS | List of laps |
| GRAPHES | 15 minutes of the main temperatures and the tyre pressures |
| R.CHRONO | RaceChrono bridge: status, address, channel list |
| FEUX (full edition) | Lamp patterns at standstill, strobe, and a "safety car" indicator pattern |
| CLAPET (full edition) | Exhaust flap: auto / open / closed |

From 0.17.0 the lap timer, the RaceChrono bridge and (full edition) the safety car go on in
the background when you leave the application's screen.

## Screenshots

Taken from the application running on a PC with made-up data (demo source):
the engine page and the lap list are empty there, as they need the real car.

| | |
| --- | --- |
| ![DASH](docs/img/dash.png) DASH | ![Rev limit: the whole screen flashes red](docs/img/dash-rupteur-flash.png) Rev limit: the whole screen flashes red |
| ![Setting the rev limit](docs/img/dash-reglage-rupteur.png) Setting the rev limit | ![CIRCUIT](docs/img/circuit.png) CIRCUIT |
| ![MOTEUR](docs/img/moteur.png) MOTEUR | ![PILOTAGE](docs/img/pilotage.png) PILOTAGE |
| ![TOURS](docs/img/tours.png) TOURS | ![GRAPHES](docs/img/graphes.png) GRAPHES |
| ![R.CHRONO](docs/img/racechrono.png) R.CHRONO | ![FEUX](docs/img/feux.png) FEUX, safety car on: amber frame on every page |
| ![CLAPET](docs/img/clapet.png) CLAPET | |


## Tested on

- BMW M2 F87 (N55, DCT), iDrive NBT Evo ID6, NBT Manager 0.32.4 during
  development, then the latest release (0.57.0 on 25 December 2026).
- Other F-series cars with NBT Evo may work for the pages that only read
  iDrive's own car data. The diagnostic parts use this car's module addresses
  and identifiers (engine 0x12, gearbox 0x18, DSC 0x29, steering 0x30, front
  body module 0x40, rear body module 0x72): **untested elsewhere**.

## Quick start

1. Install NBT Manager on the head unit and pair the phone app: follow
   [NBTFoundry](https://github.com/NBTFoundry) (manager, installer, mobile-app).
2. Add this project's developer key in the phone app (Car › Developer keys):
   [release/developer-public.pem](release/developer-public.pem), fingerprint
   `e019 de70 4392 3cc6`.
3. Send the latest package, [prebuilt/track-0.18.0.nbt](prebuilt) (or the full edition,
   `track-full-0.18.0.nbt`), to the car and approve it on the
   iDrive screen.
4. Open **Circuit** from the iDrive menu.

The complete walk-through, from an untouched car to data in RaceChrono:
**[docs/guide.md](docs/guide.md)**.

## Documentation

- [docs/guide.md](docs/guide.md) — installation and use, A to Z
- [docs/permissions.md](docs/permissions.md) — the two editions, every permission and why, what RaceChrono is sent
- [docs/racechrono.md](docs/racechrono.md) — RaceChrono setup, ready-made vehicle profile, channel table
- [docs/car-notes.md](docs/car-notes.md) — what was decoded on the F87 (identifiers, lamp functions, outputs)
- [docs/DEVLOG.md](docs/DEVLOG.md) — version-by-version developer notes
- [README.fr.md](README.fr.md), [docs/guide.fr.md](docs/guide.fr.md), [docs/racechrono.fr.md](docs/racechrono.fr.md) — en français

## Build from source

Needs the [SDK](https://github.com/NBTFoundry/sdk) and the
[manager](https://github.com/NBTFoundry/manager) checked out beside this
folder (`../sdk` with `make toolchain` done, `../manager`).

```sh
make -j"$(nproc)" host test            # desktop build and tests
TRACK_DEMO=1 ./build/nbt-track-host    # run it on a PC with made-up data
make native                            # the car's binary (QNX 6.5, ARMv7)
make APP_KEY=/path/to/your-key.pem APP_SEQ=3000 package
```

Packages are signed. To publish your own build, make your own key (this
project used RSA 3072) and give its public half to the people who install it:

```sh
openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:3072 -out my-key.pem
openssl pkey -in my-key.pem -pubout -out developer-public.pem
```

Never commit the private key (`.gitignore` refuses `*.pem` except the public one).

## Links

- [NBTFoundry](https://github.com/NBTFoundry): [manager](https://github.com/NBTFoundry/manager) · [sdk](https://github.com/NBTFoundry/sdk) · [installer](https://github.com/NBTFoundry/installer) · [mobile-app](https://github.com/NBTFoundry/mobile-app)
- [RaceChrono](https://racechrono.com) · [DIY devices tutorial](https://racechrono.com/article/2572) · [equations](https://racechrono.com/support/equations)
- [iDriveDeck](https://github.com/inotbarnacle/iDriveDeck) — notes used for the engine page
- [ediabasx-docs-sgbd](https://github.com/emdzej/ediabasx-docs-sgbd) — module references used for the lamp outputs
- [Saira](https://github.com/Omnibus-Type/Saira) — the typeface (SIL OFL 1.1)

## Credits and licence

By **Demon00GrandSport**, written with Claude (Anthropic). The projects and
authors this one relies on are named in **[CREDITS.md](CREDITS.md)**:
NBTFoundry, inotbarnacle (iDriveDeck), emdzej (ediabasx-docs-sgbd), aollin and
timurrrr (RaceChrono DIY), Omnibus-Type (Saira), LVGL, and more. MPL-2.0
([LICENSE](LICENSE)); third-party notices in [legal/NOTICE.txt](legal/NOTICE.txt).
BMW, iDrive and NBT are trademarks of BMW AG.
