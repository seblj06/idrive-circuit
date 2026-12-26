# SPDX-License-Identifier: MPL-2.0
"""The RaceChrono bridge end to end: an OBD application on TCP talks to the
application as to an ELM327, the readings come from the stand-in control
units through the manager's diagnostics, beside the screen's own; with the
setting off the port stays closed."""

import os
from pathlib import Path
import socket
import tempfile
import time
import unittest

from test_probes import Units
from test_track import App, xvfb

PORT = 35123


def talk(sock, line):
    sock.sendall(line.encode() + b"\r")
    data = b""
    end = time.monotonic() + 5
    while not data.endswith(b">") and time.monotonic() < end:
        try:
            data += sock.recv(4096)
        except socket.timeout:
            pass
    return data.decode().replace("\r", "|")


class BridgeTest(unittest.TestCase):
    def run_app(self, setting, check, **more):
        display_proc, display = xvfb()
        holder = tempfile.TemporaryDirectory()
        tmp = Path(holder.name)
        (tmp / "data").mkdir()
        (tmp / "cds").mkdir()
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        os.dup2(theirs.fileno(), 10)
        units = Units(ours)
        units.start()
        try:
            env = {
                "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
                "NBT_DATA_DIR": str(tmp / "data"), "NBT_CDS_DIR": str(tmp / "cds"),
                "NBT_BRIDGE_CAPS": "show,controller,car-data,diag", "NBT_DIAG_FD": "10",
                "NBT_SETTING_TYRES": "off", "NBT_SETTING_RACECHRONO": setting,
                "TRACK_OBD_PORT": str(PORT), "TRACK_PAGE": "5",
            }
            env.update(more)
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

    def test_a_connection_is_kept_only_from_an_interface_the_rules_name(self):
        """NBT_NET names the interfaces NBT Manager opened the ports on: a
        connection that came in on another one is closed at once."""
        def got(port):
            sock = socket.create_connection(("127.0.0.1", port), timeout=5)
            sock.settimeout(3)
            try:
                return sock.recv(64)
            except (socket.timeout, ConnectionError):
                return b""
            finally:
                sock.close()

        def kept(app, units):
            app.wait(r"racechrono: stream 1 waiting on port %d" % (PORT + 1), timeout=20)
            self.assertTrue(got(PORT + 1).startswith(b"$RC3"))
        self.run_app("on", kept, NBT_NET="tcp:%d@lo,tcp:%d@lo,tcp:%d@lo" % (PORT, PORT + 1, PORT + 2))

        # The rules' interfaces have no address (here: they do not exist):
        # nothing to check against, so nobody is let in.
        def none_yet(app, units):
            app.wait(r"racechrono: stream 1 waiting on port %d" % (PORT + 1), timeout=20)
            self.assertEqual(got(PORT + 1), b"")
            app.wait(r"racechrono: a stream: no address to check against yet, refused", timeout=5)
            self.assertEqual(got(PORT), b"")
            app.wait(r"racechrono: the adapter: no address to check against yet, refused", timeout=5)
        self.run_app("on", none_yet, NBT_NET="tcp:%d@uap0+wfd0,tcp:%d@uap0+wfd0,tcp:%d@uap0+wfd0"
                     % (PORT, PORT + 1, PORT + 2))

        other = None
        for line in Path("/proc/net/dev").read_text().splitlines()[2:]:
            name = line.split(":")[0].strip()
            if name != "lo" and name.startswith(("eth", "en", "wl")):
                other = name
                break
        if other is None:
            self.skipTest("no second network interface here")

        def refused(app, units):
            app.wait(r"racechrono: stream 1 waiting on port %d" % (PORT + 1), timeout=20)
            self.assertEqual(got(PORT + 1), b"")
            app.wait(r"racechrono: a stream: not from the phone's network, refused", timeout=5)
            self.assertEqual(got(PORT), b"")
            app.wait(r"racechrono: the adapter: not from the phone's network, refused", timeout=5)
        self.run_app("on", refused, NBT_NET="tcp:%d@%s" % (PORT, other))

    def test_racechrono_s_diy_device_is_sent_rc3_lines(self):
        def check(app, units):
            app.wait(r"racechrono: stream 1 waiting on port %d" % (PORT + 1), timeout=20)
            app.wait(r"racechrono: stream 2 waiting on port %d" % (PORT + 2), timeout=20)
            app.wait(r"gearbox 22 DE31: 20 C", timeout=20)
            for set_, port in ((1, PORT + 1), (2, PORT + 2)):
                sock = socket.create_connection(("127.0.0.1", port), timeout=5)
                sock.settimeout(3)
                try:
                    data = b""
                    while data.count(b"\r\n") < 8:
                        data += sock.recv(4096)
                finally:
                    sock.close()
                lines = data.decode("ascii").split("\r\n")[:8]
                counts = []
                for line in lines:
                    self.assertTrue(line.startswith("$RC3,,"), line)
                    body, sum_ = line[1:].split("*")
                    check_ = 0
                    for c in body:
                        check_ ^= ord(c)
                    self.assertEqual("%02X" % check_, sum_, line)
                    fields = body.split(",")
                    self.assertEqual(len(fields), 26, line)  # RC3, time, count, 3 acc, 3 gyro, rpm, d2, 15 analogue
                    counts.append(int(fields[2]))
                self.assertEqual(counts, list(range(counts[0], counts[0] + 8)))
                if set_ == 1:
                    self.assertEqual(lines[-1][1:].split("*")[0].split(",")[25], "20")  # A15: the gearbox
                app.wait(r"racechrono: stream %d gone" % set_, timeout=10)
        self.run_app("on", check)

    def test_an_obd_application_reads_the_car_through_the_bridge(self):
        def check(app, units):
            app.wait(r"racechrono: waiting on port %d" % PORT, timeout=20)
            app.wait(r"gearbox 22 DE31: 20 C", timeout=20)
            own = len(units.asked)
            sock = socket.create_connection(("127.0.0.1", PORT), timeout=5)
            sock.settimeout(0.5)
            try:
                self.assertIn("ELM327 v1.5", talk(sock, "ATZ"))
                self.assertEqual(talk(sock, "ATE0"), "ATE0|OK||>")
                self.assertEqual(talk(sock, "ATSP6"), "OK||>")
                self.assertEqual(talk(sock, "010C"), "41 0C 14 58 ||>")
                self.assertEqual(talk(sock, "0123"), "41 23 05 24 ||>")
                self.assertEqual(talk(sock, "010C23"), "41 0C 14 58 23 05 24 ||>")
                self.assertEqual(talk(sock, "0146"), "NO DATA||>")
                # BMW's own: the oil pressure of the engine, the gearbox's block of 38 bytes.
                self.assertEqual(talk(sock, "22586F"), "62 58 6F 0A E1 ||>")
                self.assertEqual(talk(sock, "ATSH618"), "OK||>")
                answer = talk(sock, "22DE31")
                self.assertTrue(answer.startswith("029|0: 62 DE 31 00 1E 75 |1: 00 28 1E 28 3C 28 27 |"), answer)
                self.assertTrue(answer.endswith("||>"))
                # Many in a row, as a lap timer does, while the screen reads on.
                began = time.monotonic()
                for _ in range(40):
                    self.assertEqual(talk(sock, "ATSH7E0") and talk(sock, "010C"), "41 0C 14 58 ||>")
                    time.sleep(0.05)
                self.assertLess(time.monotonic() - began, 10)
                self.assertEqual(talk(sock, "2E586F00"), "NO DATA||>")
                # The application's own identifier: every value at once, not asked of the car.
                before = len(units.asked)
                answer = talk(sock, "22C100")
                self.assertTrue(answer.startswith("045|0: 62 C1 00 04 D2 "), answer)  # 69 bytes; 1234 first
                data = bytes.fromhex("".join(part.split(":")[1] for part in answer.split("|")[1:] if ":" in part))
                self.assertEqual(len(data), 69)
                self.assertEqual(int.from_bytes(data[41:43], "big", signed=True), 200)  # offset 38: the gearbox, 20.0 C
                self.assertEqual(len(units.asked), before)
            finally:
                sock.close()
            app.wait(r"racechrono: connected", timeout=10)
            app.wait(r"racechrono: gone, \d+ asked, \d+ answered", timeout=10)
            time.sleep(3)
            # The screen's own readings went on meanwhile (the gearbox, every other turn).
            self.assertGreater(len([1 for e, d in units.asked[own:] if (e, d) == (0x18, 0xDE31)]), 0)

        self.run_app("on", check)

    def test_switched_off_the_port_is_closed(self):
        def check(app, units):
            app.wait(r"ready, ")
            time.sleep(3)
            with self.assertRaises(OSError):
                socket.create_connection(("127.0.0.1", PORT), timeout=2).close()
            self.assertFalse(any("racechrono" in line for line in app.seen))

        self.run_app("off", check)


if __name__ == "__main__":
    unittest.main()
