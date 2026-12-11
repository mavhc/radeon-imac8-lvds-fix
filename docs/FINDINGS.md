# Diagnosis: LVDS dither corruption after suspend on iMac8,1

## Hardware and software

| Item | Value |
| --- | --- |
| Machine | Apple iMac8,1 (early 2008, 20-inch) |
| Panel | AUO `M201EW02 VB`, 1680x1050 LVDS |
| GPU | ATI Radeon RV610 / M74, PCI `1002:94c8`, Apple subsystem |
| Driver | `radeon` (KMS), Mesa/LLVM |
| Session | Ubuntu 26.04, kernel 7.0.0-48-generic, GNOME on Wayland/Mutter |
| Output | LVDS connector 52, CRTC 45 |

## Symptom

After the machine sleeps (suspend to RAM, S3) and wakes:

- a fixed grid of bright/white pixels covers the panel, and
- moving, colour-dependent speckle noise appears, and
- the pattern follows the displayed content.

The same noise is visible on the text console and when writing colour bars
directly to `/dev/fb0`, so it is **downstream of the framebuffer** — not a
compositor, Mesa or 3D-rendering problem. The panel is clean after a cold
boot. A short GNOME idle blank (DPMS off/on) and wake does **not** cause it;
only a real system suspend does.

## How the registers were inspected

`/dev/mem` access is denied on this kernel, so a small module
(`tools/lvtmareg`) maps the GPU's **BAR 2** (64 KiB MMIO window) and exposes a
debugfs file:

```sh
echo 0x7b08 > /sys/kernel/debug/lvtmareg   # select register
cat /sys/kernel/debug/lvtmareg             # -> 0x00003e3e
echo 0x7b08 0x00003e3e > /sys/kernel/debug/lvtmareg   # write
```

Note: BAR 0 on this GPU is 256 MiB of VRAM, not MMIO — reading registers from
BAR 0 returns nonsense.

## Register diff: clean boot vs. after S3 resume

The panel was confirmed clean at the time of the clean snapshot, and visibly
corrupted after the resume snapshot. Most of the display block is identical,
including:

- `0x7a80` LVTMA_CNTL = `0x01001001` (enable, dual link, pixel encoding)
- `0x7a94` bit depth/control = `0x01010000` (temporal dither settings)
- `0x7af4` power sequencing control = `0x0300001d`
- `0x7af8` power sequencing state = `0x0000041f`
- the whole PLL block `0x0600`–`0x063c`

Only two registers actually matter:

| Register | Clean boot | After resume | Meaning |
| --- | --- | --- | --- |
| `0x7b00` | `0x00000011` | `0x00000000` | LVTMA clocking companion (called `R500_LVTMA_CLOCK_ENABLE` in `r500_reg.h`; R600's named clock-enable register is `0x7b04`) |
| `0x7b08` | `0x00003e3e` | `0x00001e1e` | `R600_LVTMA_TRANSMITTER_ENABLE` |

The lane bit names come from `drivers/gpu/drm/radeon/r500_reg.h`. `0x7b08 = 0x3e3e`
has bits 1–5 and 9–13 set; `0x1e1e` has bits 1–4 and 9–12 set. Those bits are
`LNKC0EN` (bit 1) and `LNKD00EN`–`LNKD03EN` (bits 2–5), repeated for the second
link at bits 9–13. In other words the driver resets the transmitter from
**4 data lanes per link (24-bit RGB)** to **3 data lanes per link (18-bit
RGB)** after resume: `LNKD03EN` (bit 5) and its link-1 counterpart (bit 13)
are cleared. The panel is wired for 4 lanes, so one lane's data is missing and
the image is full of dither noise.

Three CRTC registers (`0x6080`, `0x6110`, `0x6880`) also differed between the
snapshots, but they track the current scanout/gamma state. They were not
touched when the fix was applied and the screen became clean, so they are not
part of the fault.

## Causal proof

On a clean, running desktop:

1. Write `0x7b08 = 0x00001e1e` → the grid and noise appear immediately.
2. Write `0x7b08 = 0x00003e3e` → the noise disappears immediately.

No modeset, VT switch, or reboot was needed. This isolates the fault to the
LVDS lane-enable field.

Both registers must be restored after resume, not just `0x7b08`: restoring
`0x7b08` alone while `0x7b00` was still `0x00000000` left the screen
corrupted. Writing the pair `0x7b00 = 0x00000011`, `0x7b08 = 0x00003e3e`
cleared it.

## Why a one-shot resume hook is not enough

The first version of the module repaired the registers once, 0.5 s after
`PM_POST_SUSPEND`. The repair fired (log showed `0x1e1e -> 0x3e3e`) but the
registers later reverted to `0x1e1e` — Mutter/radeon re-programs the encoder
when the session unblanks and re-applies the driver's stored (bad) LVDS
configuration. So the fix is a **1 Hz guard**: it checks `0x7b08` and rewrites
both registers whenever it sees the exact bad value. Polling is stopped on
`PM_SUSPEND_PREPARE`/`PM_HIBERNATION_PREPARE` and restarted on
`PM_POST_SUSPEND`/`PM_POST_HIBERNATION` so it never touches MMIO while the GPU
is powered down.

The driver only ever produces two observed states (`0x1e1e` bad or `0x3e3e`
good), so an exact-match check is safe and avoids writing on every poll.

## Validation

- Forcing the bad pair by hand is repaired within one poll interval
  (`fixed LVDS (0x00000000/0x00001e1e -> 0x00000011/0x00003e3e)`).
- Clean boot → `rtcwake -m mem -s 20` → resume: the module fixes the
  registers, a synthetic key press (via `/dev/uinput`) wakes the session, and
  the registers remain good. The screen was visually confirmed clean after
  this test.
- The module is rebuilt automatically by DKMS on kernel updates and loaded at
  boot via `/etc/modules-load.d/radeon-lvds-fix.conf`.

## What does *not* trigger it

- Connector DPMS Off/On through `DRM_IOCTL_MODE_SETPROPERTY`.
- A normal GNOME idle blank (30 s timeout) followed by a key-press wake.
- A VT switch plus `modetest` full modeset on the text console.

All of these kept `0x7b08 = 0x3e3e`. The failing transition is specifically
the S3 suspend/resume path.

## Separate issue seen during testing

One resume left the GPU with a stalled ring and `radeon: kernel rejected CS`
errors; the GDM greeter on tty1 rendered garbage while the text console was
clean. A reboot cleared it. That is a separate radeon resume/GPU-hang problem
and is not addressed by this module.

## Possible proper fix

The clean fix belongs in the `radeon` driver: after resume it should program
the LVDS transmitter for 4 lanes on this panel (matching the cold-boot
configuration), instead of the 3-lane 18-bit setting. A DMI/panel quirk in the
AtomBIOS encoder path would avoid a polling module entirely. This repository
is a stopgap that can be verified and deployed without rebuilding the kernel.

## Related reports

No exact report for this machine/state was found (searched the drm/amd
GitLab tracker, kernel Bugzilla, Ubuntu Launchpad, GitHub and the Mesa
tracker for `iMac8,1`, `M201EW02`, `94c8` and the register values). The
closest reports are:

| Report | Relevance |
| --- | --- |
| [drm/amd#5719](https://gitlab.freedesktop.org/drm/amd/-/issues/5719) | iMac11,2 (RV730) panel stays dark after S3 because MMIO `0x7b0c` (panel power sequencer) is never re-enabled. Same class of bug — iMac `radeon` resume leaves a display register in the wrong state. Closed by Alex Deucher; used a userspace mmap workaround. |
| [drm/amd#2679](https://gitlab.freedesktop.org/drm/amd/-/issues/2679) | iMac10,1 black screen after resume; open. The 2017 amd-gfx thread referenced by #5719. |
| [drm/amd#580](https://gitlab.freedesktop.org/drm/amd/-/issues/580) | iMac 21.5" late 2009 (RV730) scrambled graphics; old Bugzilla #88799. Close visual symptom, different trigger. |
| [drm/amd#5375](https://gitlab.freedesktop.org/drm/amd/-/issues/5375) | iMac11,1 (RV770) internal panel black in single-display mode; open. iMac `radeon` internal-panel configuration issue. |
| [drm/amd#4728](https://gitlab.freedesktop.org/drm/amd/-/issues/4728) | RV620 LVDS panel corruption on newer kernels due to wrong LVDS configuration; open. Same RV6xx family and wrong-lane/timing class, but not resume-triggered. |
| [mesa#8008](https://gitlab.freedesktop.org/mesa/mesa/-/issues/8008) | The only `iMac8,1` + RV610 (`1002:94c8`) report found: heavy disturbed output after a Mesa change, closed the same day. Same panel/GPU, unrelated trigger. |
| [drm/amd#3679](https://gitlab.freedesktop.org/drm/amd/-/issues/3679), [#4252](https://gitlab.freedesktop.org/drm/amd/-/issues/4252) | Analogous post-resume noise/pattern corruption on `amdgpu` hardware. |
| [drm/amd#138](https://gitlab.freedesktop.org/drm/amd/-/issues/138) | Old RV515 report of a shimmering, badly-dithered image; close symptom description. |

A new drm/amd issue referencing #5719 and #4728 would be the right place for
this machine, since none of the existing reports cover the iMac8,1/RV610
4-lane-to-3-lane resume regression.

## A userspace alternative

`/dev/mem` is blocked, but the PCI resource file is mmap-able as root:

```sh
ls -l /sys/bus/pci/devices/0000:01:00.0/resource2   # 64 KiB MMIO window
```

Reading `0x7b00`/`0x7b08` from that mapping works (tested). This is the same
approach used in #5719, and it would avoid a tainted kernel and DKMS rebuilds.
A userspace version would need a small polling daemon (not just a one-shot
sleep hook) because the driver re-programs the registers on the first
unblank. The kernel module in this repository remains the tested
implementation.

## Reproduction recipe

```sh
# 1. Build and load the debug register helper
make -C tools/lvtmareg
sudo insmod tools/lvtmareg/lvtmareg.ko

# 2. Confirm good values
for o in 7b00 7b08; do
    echo 0x$o > /sys/kernel/debug/lvtmareg; cat /sys/kernel/debug/lvtmareg
done

# 3. Suspend for 20 seconds
sudo rtcwake -m mem -s 20

# 4. After resume, read again: 0x7b00=0x00000000, 0x7b08=0x00001e1e
#    The panel shows the grid/noise.

# 5. Restore the pair and watch it clear
echo 0x7b00 0x00000011 > /sys/kernel/debug/lvtmareg
echo 0x7b08 0x00003e3e > /sys/kernel/debug/lvtmareg
```

If the session is locked/blanked and no keyboard is available, a synthetic
key press can be sent with `sudo python3 tools/wake-key.py`.
