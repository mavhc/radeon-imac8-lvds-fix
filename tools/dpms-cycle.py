#!/usr/bin/env python3
"""Cycle the DPMS property of a DRM connector using direct ioctls.

useful when modetest cannot find the DPMS property by name.  Needs to run as
root on a VT where nothing else holds DRM master (e.g. after chvt to a text
console and a short wait).

usage: dpms-cycle.py [connector_id] [off_seconds]
       dpms-cycle.py [connector_id] on|off
"""
import fcntl
import os
import struct
import sys
import time

CARD = "/dev/dri/card0"
DRM_IOCTL_SET_MASTER = 0x641E
DRM_IOCTL_DROP_MASTER = 0x641F
DRM_IOCTL_MODE_SETPROPERTY = 0xC01064AB
PROP_DPMS = 2  # standard connector "DPMS" enum property


def main():
    connector = int(sys.argv[1]) if len(sys.argv) > 1 else 52
    mode = sys.argv[2] if len(sys.argv) > 2 else "cycle"

    fd = os.open(CARD, os.O_RDWR)
    try:
        try:
            fcntl.ioctl(fd, DRM_IOCTL_SET_MASTER, 0)
        except OSError as exc:
            print("SET_MASTER:", exc)

        def set_dpms(value):
            buf = bytearray(struct.pack("QII", value, PROP_DPMS, connector))
            fcntl.ioctl(fd, DRM_IOCTL_MODE_SETPROPERTY, buf)
            print("dpms ->", value, flush=True)

        if mode in ("off", "cycle"):
            set_dpms(3)  # Off
        if mode == "on":
            set_dpms(0)  # On
        if mode == "cycle":
            time.sleep(float(sys.argv[3]) if len(sys.argv) > 3 else 5)
            set_dpms(0)

        try:
            fcntl.ioctl(fd, DRM_IOCTL_DROP_MASTER, 0)
        except OSError as exc:
            print("DROP_MASTER:", exc)
    finally:
        os.close(fd)


if __name__ == "__main__":
    main()
