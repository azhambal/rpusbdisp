import errno
import os
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import Mock, patch

from ccdisp import clock, ready, touch
from ccdisp.fb import FbNotFound
from ccdisp.touch import TouchNotFound


class HotplugTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        base = Path(tmp.name)
        driver = base / "rp-usbdisp"
        driver.mkdir()
        self.usb = base / "1-4"
        self.interface = self.usb / "1-4:1.0"
        self.interface.mkdir(parents=True)
        self.link = driver / self.interface.name
        for key, value in (("idVendor", "fccf"), ("idProduct", "a001"), ("devnum", "7")):
            (self.usb / key).write_text(value + "\n")
        self.fb = base / "fb3"
        self.fb.touch()
        self.enterContext(patch.object(ready, "DRIVER", driver))
        self.find = self.enterContext(patch.object(ready, "find_framebuffer",
                                                  return_value=str(self.fb)))
        self.touch = self.enterContext(patch.object(ready, "find_touch_device",
                                                   side_effect=TouchNotFound()))
        self.wait = self.enterContext(patch.object(ready.subprocess, "run"))

    def bind(self):
        self.link.symlink_to(self.interface)

    def test_plug_remove_and_replug_with_persistent_framebuffer(self):
        self.assertFalse(ready.ready())
        self.find.assert_not_called()
        self.bind()
        self.assertTrue(ready.ready())
        self.link.unlink()
        self.assertFalse(ready.ready())
        self.bind()
        self.assertTrue(ready.ready())
        self.wait.assert_not_called()

    def test_unplug_while_udev_applies_permissions(self):
        self.bind()
        self.touch.side_effect = None
        self.touch.return_value = str(self.usb / "touch")
        self.wait.side_effect = lambda *a, **kw: self.link.unlink()
        self.assertFalse(ready.ready())
        self.wait.assert_called_once()

    def test_late_framebuffer_node(self):
        self.bind()
        self.fb.unlink()
        self.wait.side_effect = lambda *a, **kw: self.fb.touch()
        self.assertTrue(ready.ready())
        self.wait.assert_called_once_with(
            ["udevadm", "wait", "--initialized=yes", "--timeout=3", str(self.fb)],
            check=False)

    def test_wrong_device_or_unfinished_probe(self):
        self.bind()
        for field in ("idVendor", "idProduct"):
            path = self.usb / field
            original = path.read_text()
            path.write_text("0000")
            self.assertFalse(ready.ready())
            path.write_text(original)
        self.find.assert_not_called()
        self.find.side_effect = FbNotFound("no panel")
        with patch("sys.stderr"):
            self.assertFalse(ready.ready())
        self.wait.assert_not_called()

    def test_inaccessible_framebuffer_is_skipped(self):
        self.bind()
        self.fb.unlink()
        with patch("sys.stderr"):
            self.assertFalse(ready.ready())
        self.wait.assert_called_once()


class TouchSelectionTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.enterContext(patch.object(touch, "SYS_CLASS", self.root))
        self.fb = self.root / "graphics" / "fb1"
        self.fb.mkdir(parents=True)

    def sensor(self, number, usb=None):
        sensor = self.root / "input" / f"event{number}" / "device"
        sensor.mkdir(parents=True)
        (sensor / "name").write_text("RoboPeakUSBDisplayTS\n")
        if usb is not None:
            (sensor / "device").symlink_to(usb)

    def test_selects_only_sensor_on_same_usb_panel(self):
        panel = self.root / "1-3"
        other = self.root / "1-5"
        panel.mkdir()
        other.mkdir()
        (panel / "idVendor").write_text("fccf\n")
        (self.fb / "device").symlink_to(panel)
        self.sensor(1, other)
        with self.assertRaises(TouchNotFound):
            touch.find_touch_device(framebuffer="/dev/fb1")
        self.sensor(9, panel)
        self.assertEqual(touch.find_touch_device(framebuffer="/dev/fb1"), "/dev/input/event9")

    def test_legacy_virtual_sensor(self):
        self.sensor(7)
        self.assertEqual(touch.find_touch_device(framebuffer="/dev/fb1"), "/dev/input/event7")


class StopTest(unittest.TestCase):
    def test_touch_disconnect_before_sigterm(self):
        # A closed pipe wakes the selector with HUP, just like removed evdev.
        read_fd, write_fd = os.pipe()
        self.addCleanup(os.close, read_fd)
        reader = touch.TouchReader(path=f"/proc/self/fd/{read_fd}")
        os.close(write_fd)
        pager = Mock()
        pager.timeout.return_value = 1
        pager.frame.return_value = None
        with patch.object(clock, "Framebuffer", return_value=Mock(size=(320, 240))), \
                patch.object(clock, "build_pages"), \
                patch.object(clock, "Pager", return_value=pager), \
                patch.object(clock, "TouchReader", return_value=reader):
            app = clock.ClockApp(Mock())
        self.addCleanup(app.close)
        with patch.object(os, "read", side_effect=[OSError(errno.ENODEV, "unplugged"),
                                                 AssertionError("repeated read after unplug")]):
            app.run()
        pager.touch.assert_not_called()
        pager.frame.assert_called_once()

    def test_stop_wakes_long_frame_without_touch(self):
        pager = Mock()
        waiting = threading.Event()
        pager.timeout.side_effect = lambda: waiting.set() or 60
        pager.frame.return_value = None
        with patch.object(clock, "Framebuffer", return_value=Mock(size=(320, 240))), \
                patch.object(clock, "build_pages"), \
                patch.object(clock, "Pager", return_value=pager), \
                patch.object(clock, "TouchReader", side_effect=TouchNotFound()):
            app = clock.ClockApp(Mock())
        thread = threading.Thread(target=app.run, daemon=True)
        thread.start()
        try:
            self.assertTrue(waiting.wait(2))
            app.stop()
            app.stop()
            thread.join(1)
            self.assertFalse(thread.is_alive())
        finally:
            app.close()
        pager.stop.assert_called_once()


if __name__ == "__main__":
    unittest.main()
