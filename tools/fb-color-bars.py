#!/usr/bin/env python3
"""Paint 8 vertical colour bars into /dev/fb0 for a few seconds.

This bypasses the compositor and is useful for telling a framebuffer/
transmitter problem apart from a GPU rendering problem.

usage: fb-color-bars.py [seconds]
"""
import mmap
import os
import sys
import time

FB = "/dev/fb0"
DURATION = float(sys.argv[1]) if len(sys.argv) > 1 else 5

with open("/sys/class/graphics/fb0/stride") as f:
    stride = int(f.read())
with open("/sys/class/graphics/fb0/bits_per_pixel") as f:
    bpp = int(f.read())
with open("/sys/class/graphics/fb0/virtual_size") as f:
    width, height = map(int, f.read().split(","))

print("bpp", bpp, "stride", stride, "size", width, height, flush=True)

bars = [
    (255, 255, 255),
    (255, 255, 0),
    (0, 255, 255),
    (0, 255, 0),
    (255, 0, 255),
    (255, 0, 0),
    (0, 0, 255),
    (0, 0, 0),
]

row = bytearray()
for x in range(width):
    r, g, b = bars[min(x * 8 // width, 7)]
    if bpp == 32:
        row += bytes((b, g, r, 0))
    else:
        row += bytes((r, g, b))
row += b"\x00" * (stride - len(row))
row = bytes(row[:stride])
data = row * height

fd = os.open(FB, os.O_RDWR)
mm = mmap.mmap(fd, len(data))
end = time.time() + DURATION
while time.time() < end:
    mm.seek(0)
    mm.write(data)
    mm.flush()
    time.sleep(0.4)
mm.close()
os.close(fd)
