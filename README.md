# radeon-imac8-lvds-fix

Workaround for screen corruption on an **Apple iMac8,1** (early-2008 20-inch,
Radeon RV610 / M74, panel AUO M201EW02) running Linux with the `radeon`
driver.

After a suspend-to-RAM (S3) cycle, the built-in LVDS panel comes back covered
in a **fixed grid of bright pixels** plus **moving, colour-dependent speckle
noise** that follows image content. The panel works fine after a cold boot;
only a suspend/resume makes it bad.

A small out-of-tree kernel module watches the LVDS transmitter after resume
and restores the register values that the driver gets wrong.

```
good:  0x7b00 = 0x00000011   0x7b08 = 0x00003e3e   (4 data lanes per link)
bad:   0x7b00 = 0x00000000   0x7b08 = 0x00001e1e   (3 data lanes per link)
```

Writing the good pair over the bad pair clears the corruption immediately.
The cause, debugging method and full register dump are in
[docs/FINDINGS.md](docs/FINDINGS.md).

## Requirements

- Apple iMac8,1 (or another machine with the same RV610 LVDS wiring) using
  the `radeon` driver.
- A kernel with matching headers, `gcc`/`make`, and `dkms`.
- Root to install.

The module matches PCI ID `1002:94c8` with an Apple subsystem vendor, so it
will not load on unrelated GPUs.

## Install

```sh
sudo apt install dkms build-essential linux-headers-"$(uname -r)"
git clone https://github.com/mavhc/radeon-imac8-lvds-fix.git
cd radeon-imac8-lvds-fix
sudo ./install.sh
```

`install.sh` copies the source to `/usr/src/radeon-lvds-fix-1.0`, registers it
with DKMS (so it is rebuilt on kernel upgrades), installs it, and adds it to
`/etc/modules-load.d/`.

## Verify

```sh
dmesg | grep radeon_lvds_fix
# radeon_lvds_fix: loaded
```

Then suspend and resume. On resume you should see the repair happen:

```sh
dmesg | grep radeon_lvds_fix
# radeon_lvds_fix: fixed LVDS (0x00000000/0x00001e1e -> 0x00000011/0x00003e3e)
```

The module polls once per second because Mutter/`radeon` can re-program the
registers shortly after the first unblank. Polling pauses across
suspend/hibernate. To disable it at runtime:

```sh
sudo modprobe -r radeon_lvds_fix
# or, if built in / already loaded:
echo 0 | sudo tee /sys/module/radeon_lvds_fix/parameters/enabled
```

## Uninstall

```sh
sudo ./uninstall.sh
```

## Repository layout

```
radeon_lvds_fix.c     the workaround module
dkms.conf             DKMS packaging
install.sh            install + enable at boot
uninstall.sh          remove module and DKMS entry
docs/FINDINGS.md      diagnosis, register diffs, experiments
tools/lvtmareg/       debugfs module to peek/poke GPU MMIO (BAR2)
tools/dpms-cycle.py   drive connector DPMS via raw DRM ioctls
tools/fb-color-bars.py  paint bars directly to /dev/fb0
tools/wake-key.py     inject a key press through /dev/uinput
```

## Warning

This pokes raw GPU registers from a polling timer. It was written for one
specific panel/GPU combination and it accesses memory-mapped I/O that the
`radeon` driver also owns. It is a workaround, not an upstream-quality fix.
Keep a way to boot without the module (`radeon_lvds_fix.enabled=0` or remove
it from `/etc/modules-load.d/`) if you experiment with it on other hardware.

The module is licensed GPL-2.0 (see LICENSE).
