# SPDX-License-Identifier: MPL-2.0
"""A drive with the car's data as NBT Manager gives it: positions once a
second in the car-data folder, the knob pushed twice to set the line, laps
timed against the oval's known lap time."""

import math
import os
from pathlib import Path
import re
import socket
import struct
import tempfile
import threading
import time
import unittest

from test_track import App, xvfb

PUSH = 1 << 0
STRAIGHT, RADIUS, SPEED = 300.0, 60.0, 45.0
LENGTH = 2 * STRAIGHT + 2 * math.pi * RADIUS
LAT0, LON0 = 43.364, 6.329


def oval(s):
    s %= LENGTH
    if s < STRAIGHT:
        return s, 0.0
    s -= STRAIGHT
    if s < math.pi * RADIUS:
        a = s / RADIUS
        return STRAIGHT + RADIUS * math.sin(a), RADIUS - RADIUS * math.cos(a)
    s -= math.pi * RADIUS
    if s < STRAIGHT:
        return STRAIGHT - s, 2 * RADIUS
    s -= STRAIGHT
    a = s / RADIUS
    return -RADIUS * math.sin(a), RADIUS + RADIUS * math.cos(a)


class Car(threading.Thread):
    """Writes the car-data files as the manager does: "<sequence> <text>\\n"."""

    def __init__(self, folder, period=1.0):
        super().__init__(daemon=True)
        self.folder, self.period, self.seq, self.running = Path(folder), period, 0, True

    def put(self, name, text):
        self.seq += 1
        tmp = self.folder / ("." + name)
        tmp.write_text(f"{self.seq} {text}\n")
        tmp.rename(self.folder / ("nbt-bridge1-cds-" + name))

    def run(self):
        start = time.monotonic()
        n = 0
        while self.running:
            t = time.monotonic() - start
            x, y = oval(50 + SPEED * t)
            lat = LAT0 + y / 110540.0
            lon = LON0 + x / (111320.0 * math.cos(math.radians(LAT0)))
            self.put("navigation.GPSRawData",
                     '{"GPSRawData":{"latitude":%f,"longitude":%f,"height":80,"heading":%f,"speed":%f,"fix":3}}'
                     % (lat, lon, 90.0, SPEED * 3.6))
            if n % 2 == 0:
                self.put("engine.temperature", '{"temperature":{"engine":92,"oil":118}}')
                self.put("sensors.fuel", '{"fuel":{"range":210,"reserve":0,"tanklevel":31}}')
                self.put("sensors.temperatureExterior", '{"temperatureExterior":14.5}')
                self.put("driving.acceleration", '{"acceleration":{"lateral":8.40,"longitudinal":-2.10}}')
            n += 1
            time.sleep(max(0.0, start + n * self.period - time.monotonic()))


class DriveTest(unittest.TestCase):
    def test_laps_are_timed_from_the_cars_positions(self):
        display_proc, display = xvfb()
        tmp = tempfile.TemporaryDirectory()
        cds = Path(tmp.name) / "cds"
        data = Path(tmp.name) / "data"
        cds.mkdir()
        data.mkdir()
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        car = Car(cds)
        shot = os.environ.get("TRACK_TEST_SHOT", "")
        env = {
            "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1",
            "NBT_NO_AUDIO": "1", "NBT_DATA_DIR": str(data), "NBT_CDS_DIR": str(cds),
            "NBT_BRIDGE_CAPS": "show,controller,car-data",
            "NBT_CONTROLLER_FD": str(theirs.fileno()),
        }
        if shot:
            env.update({"TRACK_SHOT": shot, "TRACK_SHOT_AFTER_MS": "52000"})
        app = App(env, pass_fds=(theirs.fileno(),))
        try:
            app.wait(r"ready, \d+x\d+")
            car.start()
            app.wait(r"car data navigation\.GPSRawData")
            time.sleep(4.5)  # moving, with a few positions read
            seq = 1
            ours.send(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, 0, 0))  # keys count once seen up
            time.sleep(0.2)
            for _ in range(2):  # the knob, twice
                for keys in (PUSH, 0):
                    seq += 1
                    ours.send(struct.pack("<BBBBIIi", 0x43, 1, 1, 0, seq, keys, 0))
                    time.sleep(0.15)
                time.sleep(0.4)
            app.wait(r"line set at .* \(moving\)")
            expected = LENGTH / SPEED
            for lap in (1, 2):
                line = app.wait(r"lap %d: [\d.]+ s" % lap, timeout=expected + 15)
                seconds = float(re.search(r": ([\d.]+) s", line).group(1))
                # The first lap starts at a position already read (up to a second old).
                self.assertAlmostEqual(seconds, expected, delta=0.6 if lap == 1 else 0.15, msg=line)
            self.assertTrue((data / "track0.txt").exists())
            if shot:
                app.wait(r"picture written", timeout=30)
        finally:
            car.running = False
            app.stop()
            display_proc.terminate()
            display_proc.wait()
            ours.close()
            theirs.close()
            tmp.cleanup()


if __name__ == "__main__":
    unittest.main()
