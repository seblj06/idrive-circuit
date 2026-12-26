<!-- SPDX-License-Identifier: MPL-2.0 -->
# Guide, A to Z

**English** · [Français](guide.fr.md)

Everything from an untouched car to a track dash feeding RaceChrono. Read
[DISCLAIMER.md](../DISCLAIMER.md) first.

## 1. What you need

**The car**

- A BMW with iDrive **NBT Evo (ID6)**. Tested on an M2 F87 N55 DCT.
- The head unit must be **coded for apps**: in the HU_NBT module,
  `REMOTE_HMI`, `A4A` and `A4A_REMOTE_APPS` set to `aktiv`. Without it iDrive
  refuses the plugin without a message and the app menu never appears. A BMW
  without the Apps option has them off: code them with BimmerCode (expert
  mode) or E-Sys, then restart the head unit.
- iDrive's Wi-Fi access point on (for the phone).

**The hardware**

- An **ENET cable** (the car's OBD socket to Ethernet) and a Windows, macOS
  or Linux computer that is on the internet over Wi-Fi at the same time.
- Or, without a computer: a Wi-Fi ENET adapter, or the ENET cable on a USB
  Ethernet adapter plugged into the phone (Android, Ethernet tethering on).
- A phone with Android 10 or later, or an iPhone with iOS 16.4 or later.
- For RaceChrono: RaceChrono Pro and, ideally, an external GPS.

Advice: install with the ignition on and a healthy or charging battery, and
do not switch anything off during a write.

This chapter and the next two sum up NBTFoundry's documentation as it was on
25 December 2026. Where they differ, **their documentation is right**:
[installer](https://github.com/NBTFoundry/installer),
[mobile-app](https://github.com/NBTFoundry/mobile-app),
[manager](https://github.com/NBTFoundry/manager).

## 2. Install NBT Manager on the car

NBT Manager is what runs applications on iDrive. It is not part of this
repository. Circuit was developed against NBT Manager 0.32.4, and its author
runs it on the latest release (0.57.0 on 25 December 2026).

### With a computer (the reference way)

1. Download the installer for your system from
   [NBTFoundry/installer Releases](https://github.com/NBTFoundry/installer/releases).
   The program is not signed by a publisher: Windows and macOS ask you to
   confirm the first start.
2. Plug the ENET cable between the OBD socket and the computer. Ignition on.
   Keep the computer's Wi-Fi on the internet: the installer downloads the
   newest NBT Manager release itself.
3. Start the installer. Leave **Head unit** on **NBT EVO**.
4. Click **Connect**. The head unit's default address and credentials are
   already filled in.
5. If the connection is refused, the installer offers to **enable SSH** on
   the head unit, and only does so after you agree. The normal way goes
   through an online service that sends diagnostic commands to the car. If
   that fails, an offline method is offered: it is a persistent write to the
   head unit's flash, fits only some software versions, and an interrupted
   write can leave the unit unable to boot. Read
   [Enabling SSH](https://github.com/NBTFoundry/installer#enabling-ssh)
   before accepting it.
6. Once connected, the installer says whether the head unit is coded for
   apps. If it is not, do the coding (chapter 1) before going on.
7. Click **Install**. The installer verifies the signed release, sends it
   and installs it. Unplug nothing.
8. Restart the head unit when asked. NBT Manager's app menu then appears in iDrive.

The same program later updates (**Update**), collects diagnostics and removes
NBT Manager.

### With the phone alone

In the phone app (chapter 3): **Car** tab › **Install NBT Manager on a car**.
A five-step wizard (Prepare, Connection, Connect, Install, Finish) does the
same over a Wi-Fi ENET adapter, or the ENET cable on a USB Ethernet adapter
with Ethernet tethering on. Keep mobile data on.

## 3. Install the phone app and pair it

1. Install **NBT Manager** on the phone. It is in open beta:
   - Android: [Google Play](https://play.google.com/store/apps/details?id=org.nbtfoundry.manager),
     or the [nbt-manager.apk](https://github.com/NBTFoundry/mobile-app/releases/latest/download/nbt-manager.apk) file;
   - iPhone: [TestFlight](https://testflight.apple.com/join/qFBAC9W4);
   - how to join the beta: [nbtfoundry.github.io/beta.html](https://nbtfoundry.github.io/beta.html).
2. In the car, open NBT Manager from iDrive, then **Settings › Pairing › Add
   phone**. A Wi-Fi QR code is shown for 60 seconds.
3. On the phone, **Car** tab › **Pair a car**, and scan the code. The phone
   joins the car's Wi-Fi.
4. The phone and the car's screen show **six digits**. If they are the same,
   confirm on the car.

Pairing is done once per car. The phone never approves anything for you:
every install is confirmed on the car's screen.

## 4. Install Circuit

Circuit is not in NBTFoundry's catalog. It is installed in two moves: have
the developer's key accepted, then send the package.

**Get the two files onto the phone**

- the public key: [release/developer-public.pem](../release/developer-public.pem);
- the package: `track-0.18.1.nbt`, in [prebuilt](../prebuilt) or in this
  repository's [Releases](../../../releases).

**Add the developer key**

1. Phone app, **Car** tab › **Developer keys** › **Add a key**.
2. **Pick a key file**: choose `developer-public.pem`. Give it a name, for
   example `Circuit`.
3. Check the fingerprint shown: **`e019 de70 4392 3cc6`**.
4. **Send to the car**. The car shows the same fingerprint: confirm on the
   car only if it matches.

An application signed with a developer key can do everything NBTFoundry's own
applications can: add only keys you trust.

**Send the package**

1. Phone app, **More** › **Downloads** › **Add a file**: choose `track-0.18.1.nbt`.
2. Start the install from the app. The car's screen shows "Developer key:"
   with the name you gave, and what the application asks for (car data,
   diagnostics, network).
3. Confirm on the car. **Circuit** appears in the app menu.

Only the `.nbt` is installed. The rest of the repository is source code. For
an update, send the new `.nbt`: the key stays.

## 5. Settings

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

## 6. Controls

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

## 7. Running in the background

From version 0.17.0, Circuit runs in two parts: a service without a screen,
which reads the car, and the screen, which draws.

- When you leave Circuit's screen (back to iDrive, navigation, music), the
  **lap timer, the graphs, the RaceChrono bridge and the safety car go on**.
- The standing lamp patterns (AVANT, ARRIÈRE, CROISÉ, SHOW, STROBO) end when
  the screen is left. The safety car goes on.
- Back on Circuit you find the same page and the session in progress.
- To **stop everything**, the service included: in NBT Manager's app menu,
  hold the knob's push on Circuit.
- With "Start with the car" on for Circuit in NBT Manager, the service starts
  with the car.

If NBT Manager does not grant the service, Circuit works as before, in one
part that stops with the screen.

## 8. First session on track

1. Open Circuit before leaving: the tyre sensors wake up once the car moves.
2. On the CIRCUIT page, cross the line and push the knob twice (or do it
   standing on the line: timing starts at the first pass).
3. The first whole lap becomes the reference outline. Up to 8 tracks are
   kept and found again within 3 km of their line.
4. Drive on the DASH page. The whole screen flashes red at your rev limit.

## 9. Lamps and exhaust flap

- **AVANT, ARRIÈRE, CROISÉ, SHOW, STROBO**: standing only (3 km/h at most).
- *This chapter is for the full edition (`track-full-…nbt`). The catalogue edition has neither page and sends no command.*
- **SAFETY CAR**: the front module's hazard function, in short flashes.
- **SAFETY CAR 2**: direct control of the front then the rear indicators, 3
  flashes each, looping, at any speed, for as long as you want.
- While a safety car runs, every page shows an amber frame and a "SAFETY CAR" plate.
- **CLAPET**: auto / open / closed, also while moving.

These go through the car's diagnostics. At the end the application switches
the outputs off and gives control back to the modules. Closed track only,
at your own risk.

## 10. RaceChrono

See [racechrono.md](racechrono.md): ready-made vehicle profile and channel table.

## 11. Troubleshooting

- **The app menu does not appear in iDrive**: the head unit is not coded for
  apps (chapter 1), or it was not restarted after the installation.
- **It will not install**: the developer key is missing, or NBT Manager is
  too old (bridge 1.21 needed).
- **Pairing fails**: iDrive's Wi-Fi access point is off, or the QR code's 60
  seconds are over. Start "Add phone" again.
- **No tyre values when standing**: normal, the sensors sleep. Drive a few minutes.
- **Lamps "not allowed"**: the diagnostics permission was not accepted at installation.
- **Anything else**: set "Debug log" to on, reproduce, fetch the
  application's log with the phone app and open an issue with it.

## 12. Known limits

- Tested on one car.
- Refresh rates depend on how fast the car answers.
- Direct lamp control lights one corner after the other, not all four exactly together.
- Running in the background (0.17.0) and the two editions (0.18.0) have been tried on a PC only, not on the car yet.
- Favourite keys are seen only while Circuit is on screen.
