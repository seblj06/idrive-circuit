# SPDX-License-Identifier: MPL-2.0
"""The test page's values on trial, against stand-ins for the control units:
they are asked only while the page is shown, only with reads, each answer is
taken as its layout says, and a refusal, a silence or an answer of another
shape is told apart on the page and in the log."""

import os
from pathlib import Path
import socket
import struct
import tempfile
import threading
import time
import unittest

from test_track import App, xvfb

# Answers of an F87 N55 with the double-clutch gearbox, cold, on a drive (its log of 2026-12-11).
DCT = bytes.fromhex("00 1e 75 00 28 1e 28 3c 28 27 3c 2e 14 3d 14 3b 13 e0 02 f4 00 14 00 14 01 e3 00 ab "
                    "02 0a 01 13 02 05 02 06 01 01")
READS = {
    (0x18, 0xDE31): DCT,                    # 20 degrees
    (0x12, 0x586F): bytes([0x0A, 0xE1]),    # 2.79 bar
    (0x12, 0x4205): bytes([0x4B, 0x00]),    # 150 kPa
    (0x12, 0x4201): bytes([0x64, 0x00]),    # 100 kPa
    (0x12, 0x480B): bytes([0x80, 0x00]),    # half
    (0x30, 0xDB57): bytes.fromhex("00 00 0d 3e ff f8 03"),
    (0x12, 0x5889): bytes([0x0F, 0xF3]),    # lambda 1.00
    (0x12, 0x4A49): bytes([0x00, 0xD1]),    # 20.9 degrees
    (0x29, 0xDBE5): bytes.fromhex("03 89 00 00 00 00 00 00 00 00 00 00"),  # a firm foot: 90.5 bar
    (0x29, 0xDBE9): bytes(12),
    (0x29, 0xDBE7): bytes.fromhex("1f a4 19 b4 38 a5 1f a4"),
    (0x29, 0xDBE4): bytes.fromhex("06 fc 07 06 06 c2 06 bd 06 a4 01 01 01 01 01 64 64 64 64"),  # at 35 km/h
}
PIDS = {0x0C: bytes([0x14, 0x58]), 0x23: bytes([0x05, 0x24]), 0x0F: bytes([60]),
        0x42: bytes([0x36, 0xB0]), 0x5C: bytes([130]), 0x05: bytes([130])}


class Units(threading.Thread):
    def __init__(self, sock):
        super().__init__(daemon=True)
        self.sock, self.asked, self.not_reads, self.running = sock, [], [], True
        self.reads = dict(READS)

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
            uds = data[6:]
            answer = bytes([0x7F, uds[0], 0x31])
            status = 0
            if uds[0] == 0x22 and len(uds) == 3:
                did = (uds[1] << 8) | uds[2]
                self.asked.append((ecu, did))
                if (ecu, did) in self.reads:
                    answer = bytes([0x62, uds[1], uds[2]]) + self.reads[(ecu, did)]
                elif ecu == 0x30:
                    status = 1  # no steering computer there
            elif uds[0] == 0x01 and len(uds) == 2 and ecu == 0x12:
                self.asked.append((ecu, uds[1]))
                if uds[1] in PIDS:
                    answer = bytes([0x41, uds[1]]) + PIDS[uds[1]]
            else:
                self.not_reads.append((ecu, bytes(uds)))
            try:
                self.sock.send(struct.pack("<BBHBB", 0x81, ecu, ident, status, 1) +
                               (answer if status == 0 else b""))
            except OSError:
                pass


class ProbesTest(unittest.TestCase):
    def run_app(self, page, check, reads=None):
        display_proc, display = xvfb()
        holder = tempfile.TemporaryDirectory()
        tmp = Path(holder.name)
        (tmp / "data").mkdir()
        (tmp / "cds").mkdir()
        (tmp / "cds" / "nbt-bridge1-cds-driving.brakeContact").write_text('5 {"brakeContact":1}\n')
        (tmp / "cds" / "nbt-bridge1-cds-driving.speedActual").write_text('3 {"speedActual":35}\n')
        (tmp / "cds" / "nbt-bridge1-cds-engine.RPMSpeed").write_text('4 {"RPMSpeed":3369}\n')
        (tmp / "cds" / "nbt-bridge1-cds-driving.gear").write_text('4 {"gear":3}\n')
        (tmp / "cds" / "nbt-bridge1-cds-driving.acceleratorPedal").write_text(
            '4 {"acceleratorPedal":{"position":42,"ecoPosition":0}}\n')
        (tmp / "cds" / "nbt-bridge1-cds-driving.steeringWheel").write_text(
            '4 {"steeringWheel":{"angle":-33.9,"speed":0.0,"error":0}}\n')
        (tmp / "cds" / "nbt-bridge1-cds-engine.torque").write_text('4 {"torque":210}\n')
        (tmp / "cds" / "nbt-bridge1-cds-engine.consumption").write_text('4 {"consumption":123}\n')
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        os.dup2(theirs.fileno(), 10)
        units = Units(ours)
        if reads is not None:
            units.reads = reads
        units.start()
        try:
            env = {
                "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
                "NBT_DATA_DIR": str(tmp / "data"), "NBT_CDS_DIR": str(tmp / "cds"),
                "NBT_BRIDGE_CAPS": "show,controller,car-data,diag", "NBT_DIAG_FD": "10",
                "NBT_SETTING_TYRES": "off",
            }
            if page:
                env["TRACK_PAGE"] = "1" if page is True else str(page)
            shot = os.environ.get("TRACK_TEST_SHOT")
            if shot and page:
                env.update({"TRACK_SHOT": shot, "TRACK_SHOT_AFTER_MS": "9000"})
            app = App(env, pass_fds=(10,))
            check(app, units)
            self.assertEqual(app.stop(), 0)
            self.assertEqual(units.not_reads, [])
        finally:
            units.running = False
            display_proc.terminate()
            display_proc.wait()
            ours.close()
            theirs.close()
            os.close(10)
            holder.cleanup()

    def test_each_value_is_read_as_its_layout_says(self):
        def check(app, units):
            app.wait(r"engine oil 12\.586F = 2\.79, from len 2: 0a e1", timeout=20)
            app.wait(r"engine boost 12\.4205-4201 = 0\.50, from len 4: 4b 00 64 00", timeout=20)
            app.wait(r"engine rpm obd 0C = 1302\.00", timeout=20)
            app.wait(r"engine pedal 12\.480B = 50\.00", timeout=20)
            app.wait(r"engine steering 30\.DB57 = -33\.90, from len 7: 00 00 0d 3e ff f8 03", timeout=20)
            app.wait(r"engine lambda 12\.5889 = 1\.00", timeout=20)
            app.wait(r"engine timing 12\.4A49 = 20\.90", timeout=20)
            app.wait(r"engine rail obd 23 = 131\.60", timeout=20)
            app.wait(r"engine \(.*\): 2\.79 0\.50 1302\.00 50\.00 -33\.90 1\.00 20\.90 131\.60", timeout=40)
            # The quick values several times a second, the slow ones in their turn.
            before = list(units.asked)
            time.sleep(6)
            after = units.asked[len(before):]
            rpm, oil = after.count((0x12, 0x0C)), after.count((0x12, 0x586F))
            self.assertGreater(rpm, 18, rpm)
            self.assertGreater(after.count((0x12, 0x480B)), 18)
            self.assertLess(oil, rpm / 2)
            self.assertGreater(oil, 3)
            self.assertLess(after.count((0x12, 0x4201)), rpm / 20)
            self.assertGreater(after.count((0x18, 0xDE31)), 0)
            lines = "\n".join(app.seen)
            self.assertIn("gearbox 22 DE31: 20 C", lines)
            self.assertIn("car data driving.brakeContact", lines)
            self.assertRegex(lines, r"brake 29\.DBE5 len 12: 03 89 00")
            if False:
                app.wait(r"picture written", timeout=20)

        self.run_app(True, check)

    def test_the_driving_page_reads_the_wheels_and_what_the_car_tells(self):
        def check(app, units):
            app.wait(r"wheels 29\.DBE4 \(speed 35\) len 19: 06 fc 07 06 06 c2 06 bd 06 a4", timeout=20)
            time.sleep(4)
            lines = "\n".join(app.seen)
            for name in ("engine.RPMSpeed", "driving.gear", "driving.acceleratorPedal",
                         "driving.steeringWheel", "engine.torque", "engine.consumption"):
                self.assertIn("car data " + name, lines)
            self.assertGreater(units.asked.count((0x29, 0xDBE4)), 10)
            engine = [(e, d) for e, d in units.asked if d in (0x586F, 0x4205, 0x480B, 0x5889, 0x4A49, 0x0C, 0x23)]
            self.assertEqual(engine, [])

        self.run_app(2, check)

    def test_off_the_page_only_the_gearbox_is_asked(self):
        def check(app, units):
            app.wait(r"gearbox 22 DE31: 20 C", timeout=20)
            time.sleep(5)
            others = [(e, d) for e, d in units.asked
                      if e in (0x30, 0x29) or d in (0x586F, 0x4205, 0x480B, 0x5889, 0x4A49, 0x0C, 0x23)]
            self.assertEqual(others, [])

        self.run_app(False, check)

    def test_a_gearbox_without_that_block_is_asked_the_other_way(self):
        reads = {(0x18, 0xDA12): bytes([0x00, 0x62])}  # an automatic one: 98 less 48

        def check(app, units):
            app.wait(r"gearbox 22 DE31: no value \(state 2, nrc 31", timeout=30)
            app.wait(r"gearbox 22 DA12: 50 C", timeout=30)

        self.run_app(False, check, reads)


if __name__ == "__main__":
    unittest.main()
