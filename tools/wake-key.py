#!/usr/bin/env python3
"""Send a harmless LeftShift tap through /dev/uinput to wake a session.

Handy when testing suspend/resume over SSH: the wake key looks like a normal
input event, so it exercises the same unblank path as a real key press.

Needs root (or write access to /dev/uinput).
"""
import fcntl
import os
import struct
import time

UI_SET_EVBIT = 0x40045564
UI_SET_KEYBIT = 0x40045565
UI_DEV_CREATE = 0x5501
UI_DEV_DESTROY = 0x5502

EV_SYN = 0
EV_KEY = 1
KEY_LEFTSHIFT = 42
SYN_REPORT = 0

fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
fcntl.ioctl(fd, UI_SET_KEYBIT, KEY_LEFTSHIFT)

# struct uinput_user_dev is 1116 bytes; name is first, input_id at offset 80.
uud = bytearray(1116)
name = b"wake-key"
uud[0:len(name)] = name
struct.pack_into("<HHHH", uud, 80, 0x03, 0x1234, 0x5678, 1)
os.write(fd, uud)
fcntl.ioctl(fd, UI_DEV_CREATE)
time.sleep(0.4)


def emit(etype, code, value):
    os.write(fd, struct.pack("<qqHHi", 0, 0, etype, code, value))


emit(EV_KEY, KEY_LEFTSHIFT, 1)
emit(EV_SYN, SYN_REPORT, 0)
time.sleep(0.15)
emit(EV_KEY, KEY_LEFTSHIFT, 0)
emit(EV_SYN, SYN_REPORT, 0)
time.sleep(0.4)

fcntl.ioctl(fd, UI_DEV_DESTROY)
os.close(fd)
print("wake event sent")
