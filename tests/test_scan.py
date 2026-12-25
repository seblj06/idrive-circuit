# SPDX-License-Identifier: MPL-2.0
"""The search for a control unit's identifiers, against a stand-in for NBT
Manager's diagnostics: every identifier of the ranges is asked once, in
order, only of the unit chosen, the answers are logged, and a search cut
short goes on where it stopped at the next start."""

import os
from pathlib import Path
import socket
import struct
import tempfile
import threading
import time
import unittest

from test_track import App, xvfb

KNOWN = {0xD05A: bytes([0x00, 0x7B]), 0x4321: bytes([1, 2, 3, 4]), 0x3FFF: bytes([9])}
TOTAL = 0x1000 + 0x2000 + 0x2000


class Units(threading.Thread):
    """Answers as the manager does: 0x81, ecu, id, status, transport, UDS."""

    def __init__(self, sock):
        super().__init__(daemon=True)
        self.sock, self.asked, self.others, self.running = sock, [], [], True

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
            if uds[0] == 0x22 and len(uds) == 3:
                did = (uds[1] << 8) | uds[2]
                if ecu == 0x18:
                    self.asked.append(did)
                    answer = bytes([0x62, uds[1], uds[2]]) + KNOWN[did] if did in KNOWN else bytes([0x7F, 0x22, 0x31])
                else:
                    self.others.append((ecu, did))
                    answer = bytes([0x7F, 0x22, 0x31])
            elif uds[0] == 0x01:  # OBD mode 01 of the engine computer
                self.others.append((ecu, uds[1]))
                answer = bytes([0x41, uds[1], 0x50, 0x00])
            else:
                answer = bytes([0x7F, uds[0], 0x11])
            try:
                self.sock.send(struct.pack("<BBHBB", 0x81, ecu, ident, 0, 1) + answer)
            except OSError:
                pass


class ScanTest(unittest.TestCase):
    def launch(self, tmp, display, theirs):
        return App({
            "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
            "NBT_DATA_DIR": str(tmp / "data"), "NBT_CDS_DIR": str(tmp / "cds"),
            "NBT_BRIDGE_CAPS": "show,controller,car-data,diag", "NBT_DIAG_FD": "10",
            "NBT_SETTING_SCAN": "boite", "NBT_SETTING_TYRES": "off",
        }, pass_fds=(10,))

    def test_every_identifier_is_asked_once_and_a_cut_search_goes_on(self):
        display_proc, display = xvfb()
        holder = tempfile.TemporaryDirectory()
        tmp = Path(holder.name)
        (tmp / "data").mkdir()
        (tmp / "cds").mkdir()
        # A standing car: the search only runs with a known speed of 0.
        (tmp / "cds" / "nbt-bridge1-cds-driving.speedActual").write_text('7 {"speedActual":0}\n')
        (tmp / "cds" / "nbt-bridge1-cds-engine.temperature").write_text('8 {"temperature":{"engine":90,"oil":95}}\n')
        ours, theirs = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        os.dup2(theirs.fileno(), 10)  # the manager's descriptor for diagnostics
        units = Units(ours)
        units.start()
        try:
            app = self.launch(tmp, display, theirs)
            app.wait(r"scan 18: from 0 of %d identifiers" % TOTAL)
            app.wait(r"scan 18\.D05A len 2: 00 7b", timeout=30)
            app.wait(r"scan 18: 2048 of", timeout=60)
            self.assertEqual(app.stop(), 0)
            first = len(units.asked)
            self.assertGreater(first, 2048)
            self.assertLess(first, TOTAL)
            saved = (tmp / "data" / "scan18.pos").read_text().split()
            # (the screen's own gearbox reading, 22 DA12, is asked a few times beside the search)
            self.assertIn(first - int(saved[0]), range(0, 14))

            app = self.launch(tmp, display, theirs)
            app.wait(r"scan 18: from %s of" % saved[0])
            app.wait(r"scan 18\.4321 len 4: 01 02 03 04", timeout=120)
            app.wait(r"scan 18\.3FFF len 1: 09", timeout=240)
            app.wait(r"scan 18: done, 3 answers of %d" % TOTAL, timeout=30)
            self.assertEqual(app.stop(), 0)
            expected = list(range(0xD000, 0xE000)) + list(range(0x4000, 0x6000)) + list(range(0x2000, 0x4000))
            # One identifier may be asked twice: the one in flight when the first run closed.
            asked = [d for d in units.asked if d not in (0xDA12, 0xDE31)]
            once = [d for i, d in enumerate(asked) if i == 0 or d != asked[i - 1]]
            self.assertLessEqual(len(asked) - len(once), 1)
            self.assertEqual(once, [d for d in expected if d not in (0xDA12, 0xDE31)])
            self.assertEqual((tmp / "data" / "scan18.pos").read_text().strip(), "done")
            # Nothing but reads, and none to a unit the search was not asked for.
            self.assertTrue(all(ecu == 0x12 for ecu, _ in units.others), set(e for e, _ in units.others))

            app = self.launch(tmp, display, theirs)  # done: not asked again
            app.wait(r"ready, ")
            time.sleep(3)
            self.assertEqual(app.stop(), 0)
            self.assertLess(len(units.asked), TOTAL + 40)
        finally:
            units.running = False
            display_proc.terminate()
            display_proc.wait()
            ours.close()
            theirs.close()
            os.close(10)
            holder.cleanup()


if __name__ == "__main__":
    unittest.main()
