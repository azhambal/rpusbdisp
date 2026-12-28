"""Short-lived systemd ExecCondition run only when the USB driver is bound."""

import os
from pathlib import Path
import subprocess
import sys

from .fb import FbNotFound, find_framebuffer
from .touch import TouchNotFound, find_touch_device

DRIVER = Path("/sys/bus/usb/drivers/rp-usbdisp")


def bound() -> bool:
    # Older drivers keep a virtual framebuffer across unplug. Check the
    # USB binding so both generations use the same readiness signal.
    for link in DRIVER.glob("*:*"):
        try:
            usb = link.resolve(strict=True).parent
            if ((usb / "idVendor").read_text().strip() == "fccf" and
                    (usb / "idProduct").read_text().strip() == "a001"):
                return True
        except OSError:
            continue  # unplug during lookup
    return False


def ready() -> bool:
    if not bound():
        return False
    try:
        fb = find_framebuffer()
    except FbNotFound as exc:
        print(exc, file=sys.stderr)
        return False

    # The permission rules for these nodes can still be running
    # when the USB interface's bind event arrives. Wait only for our own nodes.
    nodes = [fb]
    try:
        nodes.append(find_touch_device(framebuffer=fb))
    except TouchNotFound:
        pass  # the clock also works without gestures
    if not os.access(fb, os.R_OK | os.W_OK) or not all(os.access(n, os.R_OK) for n in nodes):
        subprocess.run(["udevadm", "wait", "--initialized=yes", "--timeout=3", *nodes],
                       check=False)
    if not os.access(fb, os.R_OK | os.W_OK):
        print(f"Cannot access {fb}. Check the panel udev rules.", file=sys.stderr)
        return False
    return bound()


if __name__ == "__main__":
    sys.exit(0 if ready() else 1)
