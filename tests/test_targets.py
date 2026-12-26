"""The tyres' targets set on the screen, and the graphs' page: the demo's
values, a finger put by TRACK_TAP, the knob by the controller's socket."""
import os
import pathlib
import shutil
import socket
import tempfile
import time
import unittest

from test_track import App, controller_state, xvfb


@unittest.skipUnless(shutil.which("Xvfb"), "Xvfb not installed")
class TargetsTest(unittest.TestCase):
    def launch(self, tmp, display, theirs, **more):
        env = {
            "NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
            "NBT_DATA_DIR": str(tmp / "data"), "NBT_BRIDGE_CAPS": "show,controller,touch",
            "NBT_CONTROLLER_FD": str(theirs.fileno()), "TRACK_DEMO": "1",
        }
        env.update(more)
        return App(env, pass_fds=(theirs.fileno(),))

    def test_a_finger_on_a_tyre_sets_its_target_with_the_knob(self):
        tmp = pathlib.Path(tempfile.mkdtemp())
        (tmp / "data").mkdir()
        display_proc, display = xvfb()
        theirs, ours = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        try:
            shot = os.environ.get("TRACK_TEST_SHOT")
            more = {"TRACK_TAP": "1168,156,3000"}  # the rear right tyre's tile
            if shot:
                more.update({"TRACK_SHOT": shot, "TRACK_SHOT_AFTER_MS": "5500"})
            app = self.launch(tmp, display, theirs, **more)
            ours.send(controller_state(0))
            app.wait(r"tyre target: wheel 3")
            for n in range(1, 4):  # three notches up: 2.30 -> 2.45
                ours.send(controller_state(n, rotation=n))
                time.sleep(0.3)
            time.sleep(2.5 if shot else 0.2)
            ours.send(controller_state(4, keys=1, rotation=3))  # the knob pushed
            time.sleep(0.2)
            ours.send(controller_state(5, rotation=3))
            app.wait(r"tyre targets: 2\.30 2\.30 2\.30 2\.45")
            self.assertEqual(app.stop(), 0)
            self.assertEqual((tmp / "data" / "tyre_targets").read_text().split(), ["2.30", "2.30", "2.30", "2.45"])
            # Kept for the next start, before the settings' own.
            app = self.launch(tmp, display, theirs, TRACK_TAP="968,60,2000", NBT_SETTING_TYRE_REAR="2.0")
            ours.send(controller_state(0))
            app.wait(r"tyre target: wheel 0")
            ours.send(controller_state(1, rotation=-1))  # one notch down
            time.sleep(0.3)
            app.wait(r"tyre targets: 2\.25 2\.30 2\.30 2\.45", timeout=20)  # by itself, after a while
            self.assertEqual(app.stop(), 0)
            # A finger on the dash's gear panel sets the rev limit with the knob.
            app = self.launch(tmp, display, theirs, TRACK_PAGE="8", TRACK_TAP="640,200,2000")
            ours.send(controller_state(0))
            app.wait(r"rev limit: being set")
            ours.send(controller_state(1, rotation=-2))  # two notches down: 7000 -> 6900
            time.sleep(0.3)
            ours.send(controller_state(2, keys=1, rotation=-2))
            time.sleep(0.2)
            ours.send(controller_state(3, rotation=-2))
            app.wait(r"rev limit: 6900")
            self.assertEqual(app.stop(), 0)
            self.assertEqual((tmp / "data" / "rev_limit").read_text().split(), ["6900"])
            # A finger on a page's name in the header shows that page.
            # (Nine names across the full edition's header, seven across the catalogue's.)
            full = os.environ.get("TRACK_EDITION", "catalog") == "full"
            app = self.launch(tmp, display, theirs, TRACK_TAP="781,18,2000" if full else "1001,18,2000")
            app.wait(r"page: graphs")
            self.assertEqual(app.stop(), 0)
        finally:
            display_proc.terminate()
            theirs.close()
            ours.close()
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    unittest.main()
