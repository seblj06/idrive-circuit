# SPDX-License-Identifier: MPL-2.0
"""The lamps' page against stand-ins for the control units: nothing but reads
until the knob is pushed on that page; then the lighting module's identity
and the car's speed first, the flashes in the module's extended session, its
default session again at the end; nothing written to a module that is not the
known one, or while the car moves."""

import os
from pathlib import Path
import socket
import struct
import tempfile
import threading
import time
import unittest

from test_track import App, controller_state, xvfb

PUSH = 1
# The edition under test (the Makefile's EDITION): the controls exist in the
# full one alone; the catalogue's is shown to send nothing but reads.
FULL = os.environ.get("TRACK_EDITION", "catalog") == "full"


class Car(threading.Thread):
    def __init__(self, sock, identity=bytes.fromhex("0f16b0"), kph=0, missing=()):
        super().__init__(daemon=True)
        self.sock, self.running = sock, True
        self.identity, self.kph, self.missing = identity, kph, missing
        self.fem = []  # every request to the lighting module, in order
        self.speed_asked = 0
        self.rem = []  # every request to the rear module
        self.dme = []  # every request to the engine computer that is not a read
        self.writes = []  # every request to any unit that is not a read (01, 22)

    def run(self):
        self.sock.settimeout(0.2)
        while self.running:
            try:
                data = self.sock.recv(2048)
            except (socket.timeout, OSError):
                continue
            if len(data) < 7 or data[0] != 0x01:
                continue
            ecu, ident = data[1], struct.unpack_from("<H", data, 2)[0]
            uds = bytes(data[6:])
            answer = bytes([0x7F, uds[0], 0x31])
            if uds[0] not in (0x01, 0x22):
                self.writes.append("%02x:%s" % (ecu, uds.hex()))
            if ecu == 0x40:
                self.fem.append(uds.hex())
                if uds == bytes.fromhex("22f150"):
                    answer = bytes.fromhex("62f150") + self.identity
                elif uds == bytes.fromhex("22d542"):
                    answer = bytes.fromhex("62d54200000000")
                elif uds[:1] == b"\x10":
                    answer = bytes([0x50, uds[1], 0, 0x32, 1, 0xF4])
                elif uds[:3] == bytes.fromhex("2f4501"):
                    answer = bytes.fromhex("6f4501") + uds[3:]
                elif uds[:4] == bytes.fromhex("2ed54200") and uds[4] not in self.missing:
                    answer = bytes.fromhex("6ed542")
            elif ecu == 0x72:
                self.rem.append(uds.hex())
                if uds == bytes.fromhex("22f150"):
                    answer = bytes.fromhex("62f1500f1a2b")
                elif uds[:1] == b"\x10":
                    answer = bytes([0x50, uds[1], 0, 0x32, 1, 0xF4])
                elif uds[:3] == bytes.fromhex("2e4501"):
                    answer = bytes.fromhex("6e4501")
            elif ecu == 0x12 and uds[0] not in (0x01, 0x22):
                self.dme.append(uds.hex())
                if uds[:3] == bytes.fromhex("2f60fd"):
                    answer = bytes.fromhex("6f60fd") + uds[3:4]
            elif ecu == 0x12 and uds == bytes([0x01, 0x0D]):
                self.speed_asked += 1
                answer = bytes([0x41, 0x0D, self.kph])
            try:
                self.sock.send(struct.pack("<BBHBB", 0x81, ecu, ident, 0, 1) + answer)
            except OSError:
                pass


class Played:
    def play(self, check, page="6", pattern=None, key=PUSH, **car_args):
        display_proc, display = xvfb()
        holder = tempfile.TemporaryDirectory()
        tmp = Path(holder.name)
        (tmp / "data").mkdir()
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        os.dup2(theirs.fileno(), 10)
        knob_app, knob = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        car = Car(ours, **car_args)
        car.start()
        try:
            env = {
                "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
                "NBT_DATA_DIR": str(tmp / "data"), "NBT_BRIDGE_CAPS": "show,controller,diag",
                "NBT_DIAG_FD": "10", "NBT_CONTROLLER_FD": str(knob_app.fileno()),
                "NBT_SETTING_TYRES": "off", "TRACK_PAGE": page,
            }
            if pattern is not None:
                env["TRACK_LIGHT_PATTERN"] = str(pattern)
            shot = os.environ.get("TRACK_TEST_SHOT")
            if shot:
                env.update({"TRACK_SHOT": shot, "TRACK_SHOT_AFTER_MS": "4400"})
            app = App(env, pass_fds=(10, knob_app.fileno()))
            app.wait(r"ready, 1280x480")
            time.sleep(2.0)
            knob.send(controller_state(0))
            time.sleep(0.2)
            self.knob = knob
            knob.send(controller_state(1, keys=key))
            time.sleep(0.2)
            knob.send(controller_state(2))
            check(app, car)
            self.assertEqual(app.stop(), 0)
        finally:
            car.running = False
            display_proc.terminate()
            display_proc.wait()
            for s in (ours, theirs, knob_app, knob):
                s.close()
            os.close(10)
            holder.cleanup()


@unittest.skipIf(FULL, "the catalogue edition's")
class ReadOnlyTest(Played, unittest.TestCase):
    """The catalogue edition: whatever is pressed, on whatever page, the car
    is asked reads and nothing else, and the lighting modules nothing at all."""

    def nothing(self, app, car):
        time.sleep(4.0)
        self.assertEqual(car.writes, [])
        self.assertEqual(car.fem, [])
        self.assertEqual(car.rem, [])
        self.assertEqual(car.dme, [])

    def test_the_knob_on_what_was_the_lamps_page_asks_nothing(self):
        self.play(self.nothing, page="6", pattern=6)

    def test_the_knob_on_what_was_the_flap_page_asks_nothing(self):
        self.play(self.nothing, page="7")

    def test_favourite_key_3_asks_nothing(self):
        self.play(self.nothing, page="8", key=1 << 18)

    def test_favourite_key_4_asks_nothing(self):
        self.play(self.nothing, page="8", key=1 << 19)


@unittest.skipUnless(FULL, "the full edition's")
class LightsTest(Played, unittest.TestCase):
    def test_the_knob_plays_the_pattern_in_the_modules_session(self):
        def check(app, car):
            app.wait(r"lights: pattern 0")
            app.wait(r"lights: ended 3", timeout=15)  # kLightsDone
            self.assertEqual(car.fem[:3], ["22f150", "22d542", "1003"])
            self.assertEqual(car.fem[-1], "1001")
            flashes = car.fem[3:-1]
            # Front: fog (08) and high beam (05), 160 ms each, nothing else.
            self.assertEqual(set(flashes), {"2ed54200080010", "2ed54200050010"})
            self.assertEqual(len(flashes), 8)
        self.play(check)

    def test_the_strobe_flashes_the_front_lamps_fast_and_keeps_asking_the_speed(self):
        def check(app, car):
            app.wait(r"lights: pattern 4")
            app.wait(r"lights: ended 3", timeout=20)
            flashes = car.fem[3:-1]
            # Fog and high beam, 80 ms each, thirty times.
            self.assertEqual(set(flashes), {"2ed54200080008", "2ed54200050008"})
            self.assertEqual(len(flashes), 60)
            self.assertGreaterEqual(car.speed_asked, 11)  # once before, then every third step
            self.assertEqual(car.fem[-1], "1001")
        self.play(check, pattern=4)

    def test_favourite_key_3_starts_the_strobe_from_any_page(self):
        def check(app, car):
            app.wait(r"favourite 3: strobe")
            app.wait(r"lights: pattern 4")
            app.wait(r"lights: ended 3", timeout=20)
            self.assertEqual(car.fem[-1], "1001")
        self.play(check, page="8", key=1 << 18)

    def test_the_safety_car_flashes_the_indicators_at_any_speed_until_stopped(self):
        def check(app, car):
            app.wait(r"lights: pattern 5")
            time.sleep(3.0)
            self.knob.send(controller_state(3, keys=PUSH))
            time.sleep(0.2)
            self.knob.send(controller_state(4))
            app.wait(r"lights: ended 5")  # kLightsStopped
            self.assertEqual(car.fem[:3], ["22f150", "22d542", "1003"])
            self.assertEqual(car.fem[-1], "1001")
            flashes = car.fem[3:-1]
            # The hazard lights' function, 60 ms, and nothing else: threes, then a pause.
            self.assertEqual(set(flashes), {"2ed54200120006"})
            self.assertGreaterEqual(len(flashes), 8)
            self.assertEqual(car.speed_asked, 0)
        self.play(check, pattern=5, kph=120)

    def test_the_other_safety_car_switches_the_indicators_outputs_until_stopped(self):
        def check(app, car):
            app.wait(r"lights: pattern 6")
            time.sleep(4.0)
            self.knob.send(controller_state(3, keys=PUSH))
            time.sleep(0.2)
            self.knob.send(controller_state(4))
            app.wait(r"lights: direct: \d+ requests in \d+ ms")
            app.wait(r"lights: ended 5")  # kLightsStopped
            time.sleep(0.3)
            front = [r for r in car.fem if r.startswith("2f4501")]
            ons = {"2f4501030d01", "2f4501030e01"}
            offs = {"2f4501030d00", "2f4501030e00"}
            backs = ["2f4501000d", "2f4501000e"]
            self.assertTrue(set(front) <= ons | offs | set(backs), front)
            self.assertGreaterEqual(sum(r in ons for r in front), 8)
            # Left off and given back at the end.
            self.assertEqual(front[-4:], ["2f4501030d00", "2f4501030e00"] + backs)
            self.assertEqual(car.rem[0], "1003")
            self.assertEqual(car.rem[-3:], ["2e45012000", "2e45012100", "1001"])
            self.assertTrue(set(car.rem[1:-1]) <= {"2e45012001", "2e45012000", "2e45012101", "2e45012100"}, car.rem)
            self.assertEqual(car.fem[-1], "1001")
            self.assertEqual(car.speed_asked, 0)
            # The ends take turns, three flashes each, one lamp of a side never left on.
            both = [("f", r) for r in car.fem if r.startswith("2f450103")]
            flash = ["2f4501030d01", "2f4501030e01", "2f4501030d00", "2f4501030e00"]
            self.assertEqual([r for _, r in both[:12]], flash * 3)
            rear = ["2e45012001", "2e45012101", "2e45012000", "2e45012100"]
            self.assertEqual(car.rem[1:13], rear * 3)
        self.play(check, pattern=6, kph=120)

    def test_favourite_key_4_starts_the_other_safety_car_from_any_page(self):
        def check(app, car):
            app.wait(r"favourite 4: safety car")
            app.wait(r"lights: pattern 6")
            time.sleep(float(os.environ.get("TRACK_TEST_HOLD", "0")))  # for a picture of the sign
            self.knob.send(controller_state(3, keys=1 << 19))
            time.sleep(0.2)
            self.knob.send(controller_state(4))
            app.wait(r"lights: ended 5")
        self.play(check, page=os.environ.get("TRACK_TEST_PAGE", "8"), key=1 << 19)

    def test_a_lamp_the_car_has_not_is_left_out(self):
        def check(app, car):
            app.wait(r"lights: ended 4", timeout=15)  # kLightsPartly
            self.assertEqual(car.fem.count("2ed54200080010"), 1)  # asked once, then left
            self.assertEqual(car.fem[-1], "1001")
        self.play(check, missing=(0x08,))

    def test_another_module_is_written_nothing(self):
        def check(app, car):
            app.wait(r"lights: ended 8")  # kLightsUnknown
            time.sleep(0.5)
            self.assertEqual(car.fem, ["22f150"])
        self.play(check, identity=bytes.fromhex("0f1234"))

    def test_a_moving_car_is_written_nothing(self):
        def check(app, car):
            app.wait(r"lights: ended 6")  # kLightsMoving
            time.sleep(0.5)
            self.assertEqual(car.fem, ["22f150", "22d542"])
        self.play(check, kph=12)

    def test_the_flap_is_asked_of_the_engine_once(self):
        def check(app, car):
            app.wait(r"flap: ended 2")  # kFlapConfirmed
            self.assertEqual(car.dme, ["2f60fd00"])  # auto is the one chosen at first
            self.assertEqual(car.fem, [])
        self.play(check, page="7")

    def test_the_flap_is_asked_of_a_moving_car_too(self):
        def check(app, car):
            app.wait(r"flap: ended 2")
            self.assertEqual(car.dme, ["2f60fd00"])
            self.assertEqual(car.fem, [])
        self.play(check, page="7", kph=20)

    def test_on_another_page_the_knob_asks_the_module_nothing(self):
        def check(app, car):
            time.sleep(3.0)
            self.assertEqual(car.fem, [])
            self.assertEqual(car.dme, [])
        self.play(check, page="1")


if __name__ == "__main__":
    unittest.main()
