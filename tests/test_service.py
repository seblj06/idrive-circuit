# SPDX-License-Identifier: MPL-2.0
"""The application in two processes (capability `service`): a service without
a screen that goes on alone, and a screen process that draws what it is sent
and sends back what the driver does."""
import os
import socket
import tempfile
import time
import unittest
from pathlib import Path

from test_track import APP, App, controller_state, xvfb


@unittest.skipUnless(os.access(APP, os.X_OK), f"{APP} not built")
class ServiceTest(unittest.TestCase):
    def screen(self, data, display, **more):
        knob_app, knob = socket.socketpair(socket.AF_UNIX, socket.SOCK_DGRAM)
        env = {"NBT_LAUNCH": "user", "DISPLAY": display, "LIBGL_ALWAYS_SOFTWARE": "1", "NBT_NO_AUDIO": "1",
               "NBT_DATA_DIR": data, "NBT_BRIDGE_CAPS": "show,controller,touch,service",
               "NBT_CONTROLLER_FD": str(knob_app.fileno())}
        env.update(more)
        app = App(env, pass_fds=(knob_app.fileno(),))
        knob_app.close()
        return app, knob

    def test_the_service_goes_on_when_the_screen_leaves_and_takes_it_back(self):
        display_proc, display = xvfb()
        with tempfile.TemporaryDirectory() as data:
            service = App({"NBT_LAUNCH": "user", "NBT_DATA_DIR": data, "NBT_BRIDGE_CAPS": "service",
                           "TRACK_DEMO": "1", "NBT_NO_AUDIO": "1", "TRACK_PAGE": "8"})
            apps = [service]
            try:
                service.wait(r"ready, 0x0, caps service, demo, service")
                shot = Path(data) / "shot.ppm"
                app, knob = self.screen(data, display, TRACK_SHOT=str(shot), TRACK_SHOT_AFTER_MS="2500")
                apps.append(app)
                app.wait(r"ready, 1280x480, caps .*screen of a service")
                app.wait(r"screen: with the service")
                service.wait(r"service: the screen is here")
                # The knob turned at the screen: the service changes the page.
                knob.send(controller_state(0))
                time.sleep(0.3)
                knob.send(controller_state(1, rotation=1))
                service.wait(r"page: circuit")
                # The picture drawn from what the service sent: the demo's values, not an empty page.
                app.wait(r"picture written")
                pixels = shot.read_bytes()
                self.assertGreater(len(set(pixels[15::997])), 8)
                # The screen process ends (iDrive took the screen): the service goes on.
                self.assertEqual(app.stop(), 0, app.seen[-10:])
                service.wait(r"service: the screen left")
                time.sleep(1.5)
                self.assertIsNone(service.proc.poll())  # still running, alone
                # It comes back: the same page, held by the service.
                app2, knob2 = self.screen(data, display)
                apps.append(app2)
                app2.wait(r"screen: with the service")
                service.wait(r"service: the screen is here")
                knob2.send(controller_state(0))
                time.sleep(0.3)
                knob2.send(controller_state(1, rotation=1))
                service.wait(r"page: engine")
                self.assertEqual(app2.stop(), 0, app2.seen[-10:])
                self.assertEqual(service.stop(), 0, service.seen[-10:])
            finally:
                for a in apps:
                    if a.proc.poll() is None:
                        a.proc.kill()
                display_proc.terminate()
                display_proc.wait()

    def test_without_a_service_the_screen_runs_alone(self):
        display_proc, display = xvfb()
        with tempfile.TemporaryDirectory() as data:
            app, knob = self.screen(data, display, TRACK_DEMO="1", TRACK_PAGE="8")
            try:
                app.wait(r"screen of a service")
                app.wait(r"screen: no service answered, running alone", timeout=15)
                knob.send(controller_state(0))
                time.sleep(0.3)
                knob.send(controller_state(1, rotation=1))
                app.wait(r"page: circuit")
                self.assertEqual(app.stop(), 0, app.seen[-10:])
            finally:
                if app.proc.poll() is None:
                    app.proc.kill()
                display_proc.terminate()
                display_proc.wait()


if __name__ == "__main__":
    unittest.main()
