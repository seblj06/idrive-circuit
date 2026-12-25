# SPDX-License-Identifier: MPL-2.0
"""The tyres read from the DSC, against a stand-in for NBT Manager's
diagnostics that answers with the records a car gave: the four sensors are
read again and again, only with reads, their pressures and temperatures are
taken from the right bytes, and the longer answers reach the log whole."""

import os
from pathlib import Path
import socket
import struct
import tempfile
import threading
import unittest

from test_track import App, xvfb

# 22 DC98..DC9B of an F87 (its logs of 2026-12-10): parked, the sensors asleep
# (6300 and 127 where the pressure and the temperature are), then on a drive.
PARKED = {
    0xDC98: "4a 0c 5c 31 00 9c 18 7f 47 09 b7 00 64 00 00 13 00 03 00 00 ff ff 03 03 ff ff ff 00 00",
    0xDC99: "70 0c 5c 31 01 9c 18 7f fc 08 b1 00 64 00 00 14 00 03 00 00 ff ff 03 03 ff ff ff 00 00",
    0xDC9A: "2f 0b 5c 31 02 9c 18 7f 2e 09 a8 00 64 00 00 12 00 03 00 00 ff ff 03 03 ff ff ff 00 00",
    0xDC9B: "28 0b 5c 31 03 9c 18 7f 2e 09 b0 00 64 00 00 13 00 03 00 00 ff ff 03 03 ff ff ff 00 00",
}
ROLLING = {
    0xDC98: "4a 0c 5c 31 00 dd 09 18 47 09 d8 00 64 00 00 13 00 00 00 00 ff ff 03 03 00 ff ff 00 00",
    0xDC99: "70 0c 5c 31 01 79 09 15 fc 08 d2 00 64 00 00 14 00 00 00 00 ff ff 03 03 00 ff ff 00 00",
    0xDC9A: "2f 0b 5c 31 02 92 09 11 2e 09 c7 00 64 00 00 12 00 00 00 00 ff ff 03 03 00 ff ff 00 00",
    0xDC9B: "28 0b 5c 31 03 92 09 12 2e 09 cf 00 64 00 00 13 00 00 00 00 ff ff 03 03 00 ff ff 00 00",
}


class Dsc(threading.Thread):
    def __init__(self, sock):
        super().__init__(daemon=True)
        self.sock, self.asked, self.not_reads, self.running = sock, [], [], True
        self.dead_wheel = None
        self.sensors = PARKED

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
            if uds[0] == 0x22 and len(uds) == 3:
                did = (uds[1] << 8) | uds[2]
                if ecu == 0x29:
                    self.asked.append(did)
                    if did in self.sensors:
                        record = bytearray(bytes.fromhex(self.sensors[did]))
                        if did == self.dead_wheel:
                            record[5:7] = record[8:10] = b"\xff\xff"
                        answer = bytes([0x62, uds[1], uds[2]]) + bytes(record)
            elif uds[0] == 0x01 and ecu == 0x12:
                answer = bytes([0x41, uds[1], 0x50, 0x00])
            else:
                self.not_reads.append((ecu, bytes(uds)))
            try:
                self.sock.send(struct.pack("<BBHBB", 0x81, ecu, ident, 0, 1) + answer)
            except OSError:
                pass


class TyresTest(unittest.TestCase):
    def run_app(self, setting, check, dead_wheel=None):
        display_proc, display = xvfb()
        holder = tempfile.TemporaryDirectory()
        tmp = Path(holder.name)
        (tmp / "data").mkdir()
        (tmp / "cds").mkdir()
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        os.dup2(theirs.fileno(), 10)  # the manager's descriptor for diagnostics
        dsc = Dsc(ours)
        dsc.dead_wheel = dead_wheel
        dsc.start()
        try:
            env = {
                "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
                "NBT_DATA_DIR": str(tmp / "data"), "NBT_CDS_DIR": str(tmp / "cds"),
                "NBT_BRIDGE_CAPS": "show,controller,car-data,diag", "NBT_DIAG_FD": "10",
            }
            if setting:
                env["NBT_SETTING_TYRES"] = setting
            shot = os.environ.get("TRACK_TEST_SHOT")
            if shot:
                env.update({"TRACK_SHOT": shot, "TRACK_SHOT_AFTER_MS": "9000"})
            app = App(env, pass_fds=(10,))
            check(app, dsc)
            self.assertEqual(app.stop(), 0)
            self.assertEqual(dsc.not_reads, [])
        finally:
            dsc.running = False
            display_proc.terminate()
            display_proc.wait()
            ours.close()
            theirs.close()
            os.close(10)
            holder.cleanup()

    def test_a_parked_car_shows_the_pressures_kept_and_a_rolling_one_its_own(self):
        def check(app, dsc):
            app.wait(r"tyres 29\.DC98 \(asleep, kept 2\.375 bar\) len 29: 4a 0c 5c 31 00 9c 18 7f 47 09")
            app.wait(r"tyres 29\.DC99 \(asleep, kept 2\.300 bar\)")
            app.wait(r"tyres 29\.DC9A \(asleep, kept 2\.350 bar\)")
            app.wait(r"tyres 29\.DC9B \(asleep, kept 2\.350 bar\)")
            dsc.sensors = ROLLING
            app.wait(r"tyres 29\.DC98 \(2\.525 bar, 24 C\) len 29: 4a 0c 5c 31 00 dd 09 18")
            app.wait(r"tyres 29\.DC99 \(2\.425 bar, 21 C\)")
            app.wait(r"tyres 29\.DC9A \(2\.450 bar, 17 C\)")
            app.wait(r"tyres 29\.DC9B \(2\.450 bar, 18 C\)")
            if os.environ.get("TRACK_TEST_SHOT"):
                app.wait(r"picture written", timeout=15)
            # Read on and on; nothing but the four records.
            import time
            end = time.monotonic() + 12
            while time.monotonic() < end and dsc.asked.count(0xDC98) < 6:
                time.sleep(0.2)
            self.assertGreaterEqual(dsc.asked.count(0xDC98), 6)
            self.assertEqual(set(dsc.asked), set(PARKED))

        self.run_app(None, check)

    def test_a_wheel_without_a_pressure_shows_none(self):
        def check(app, dsc):
            app.wait(r"tyres 29\.DC98 \(asleep, kept 2\.375 bar")
            app.wait(r"tyres 29\.DC9A \(asleep")
            app.wait(r"tyres 29\.DC9B \(asleep")
            self.assertFalse(any("29.DC99 (" in line for line in app.seen))

        self.run_app("on", check, dead_wheel=0xDC99)

    def test_switched_off_the_dsc_is_not_asked(self):
        def check(app, dsc):
            import time
            app.wait(r"ready, ")
            time.sleep(5)
            self.assertEqual(dsc.asked, [])

        self.run_app("off", check)


if __name__ == "__main__":
    unittest.main()
