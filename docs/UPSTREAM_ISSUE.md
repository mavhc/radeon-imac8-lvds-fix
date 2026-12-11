# Upstream issue draft

Title: **radeon: iMac8,1 (RV610/M74) LVDS loses the fourth data lane per link after S3 resume, causing a fixed pixel grid and dither noise**

## Summary

On an Apple iMac8,1 (early-2008 20-inch, Radeon RV610/M74, internal AUO
M201EW02 VB 1680x1050 LVDS panel), resuming from S3 leaves the LVDS
transmitter programmed for **3 data lanes per link instead of 4**. The panel
then shows a fixed grid of bright pixels plus moving, colour-dependent
speckle noise. A cold boot is clean, and the problem is not a recent
regression (it has been present on older kernels too).

Restoring two MMIO registers clears the corruption immediately, which isolates
the fault to the LVDS lane configuration:

```
good (cold boot):  0x7b00 = 0x00000011   0x7b08 = 0x00003e3e
bad  (post-S3):    0x7b00 = 0x00000000   0x7b08 = 0x00001e1e
```

## Hardware

- Machine: Apple iMac8,1 (early 2008, 20-inch)
- GPU: ATI Radeon RV610/M74 `1002:94c8`, Apple subsystem, using `radeon`
  (not `amdgpu`)
- Panel: AUO `M201EW02 VB`, 1680x1050, internal LVDS, connector 52 / CRTC 45
- No external display involved

## Software

- Ubuntu 26.04, kernel `7.0.0-48-generic`
- GNOME/Wayland session
- The bug also occurs on older kernels; it is not a regression from a
  specific recent release

## Symptoms

After a real suspend-to-RAM (S3) cycle and wake:

- a fixed grid of bright/white pixels covers the panel,
- moving colour-dependent speckle noise appears and follows the content,
- the same noise is visible on the text console and in colour bars written
  directly to `/dev/fb0`, so it is downstream of the framebuffer/compositor.

A normal GNOME idle blank (DPMS off/on) followed by a key-press wake does
**not** cause it. Only S3 does. Once the bad resume has happened, a VT switch
or a full modeset does not clear it; only direct register writes do. The
corruption is not accompanied by any radeon error in dmesg.

## Reproduction

1. Cold boot; confirm the panel is clean.
2. Read the registers (see below) — they should be `0x11` / `0x3e3e`.
3. `sudo rtcwake -m mem -s 20`
4. After resume, the registers read `0x00` / `0x1e1e` and the panel is
   corrupted.
5. Write the good pair back; the corruption clears immediately:

```sh
echo 0x7b00 0x00000011 > /sys/kernel/debug/lvtmareg
echo 0x7b08 0x00003e3e > /sys/kernel/debug/lvtmareg
```

The reverse test on a clean, running desktop proves causality: writing
`0x7b08 = 0x00001e1e` makes the grid/noise appear immediately; writing
`0x00003e3e` makes it disappear.

## Register evidence

Register access was done with a small debugfs module mapping BAR 2 (the
64 KiB MMIO window; BAR 0 is VRAM).

| Register | Clean boot | After S3 resume | Meaning |
| --- | --- | --- | --- |
| `0x7b00` | `0x00000011` | `0x00000000` | LVTMA clocking companion (R500's `LVTMA_CLOCK_ENABLE`; R600's named clock-enable register is `0x7b04`) |
| `0x7b08` | `0x00003e3e` | `0x00001e1e` | `R600_LVTMA_TRANSMITTER_ENABLE` |

The rest of the display block is identical between the clean and corrupted
states, including:

- `0x7a80` (LVTMA_CNTL) = `0x01001001` (enable, dual link, pixel encoding)
- `0x7a94` (bit depth / dither control) = `0x01010000`
- `0x7af4` / `0x7af8` (power sequencing) = `0x0300001d` / `0x0000041f`
- the PLL block `0x0600`–`0x063c`

The three CRTC registers that also differed (`0x6080`, `0x6110`, `0x6880`)
track the current scanout/gamma state; they were not touched by the fix and
are unrelated.

Per `drivers/gpu/drm/radeon/r500_reg.h`, `0x7b08` is laid out as:

| Bit | Name | Link |
| --- | --- | --- |
| 1 | `LNKC0EN` | link 0 clock |
| 2–5 | `LNKD00EN`–`LNKD03EN` | link 0 data lanes 0–3 |
| 9 | `LNKC1EN` | link 1 clock |
| 10–12 | `LNKD10EN`–`LNKD12EN` | link 1 data lanes 0–2 |
| 13 | (fourth data lane of link 1) | link 1 data lane 3 |

`0x3e3e` sets clock + all four data lanes on both links. `0x1e1e` clears bit 5
(`LNKD03EN`) and bit 13, i.e. it drops the fourth data lane on each link.
Bit 13 is not named in `r500_reg.h`, but follows the same pattern as
`LNKD03EN`.

## Why a one-shot resume hook is insufficient

A first version of the workaround restored the registers once, 0.5 s after
`PM_POST_SUSPEND`. The repair fired (`0x1e1e -> 0x3e3e` in dmesg), but the
registers later reverted to `0x1e1e` when the session unblanked. That is
consistent with the resume/first-unblank path re-applying a stored 3-lane
configuration, rather than a single transient write. A polling guard is
needed unless the driver's stored state is fixed.

## Workaround currently in use

A small DKMS module matches `1002:94c8` with the Apple subsystem vendor,
polls `0x7b08` once per second, and rewrites the good pair whenever it sees
the exact bad value. Polling is paused across suspend/hibernate. It has been
validated over repeated real S3 cycles (registers correct after resume and
after the first unblank; panel visually confirmed clean).

Source and full diagnosis:
https://github.com/mavhc/radeon-imac8-lvds-fix

The same repair can also be done from userspace as root via a `mmap` of
`/sys/bus/pci/devices/0000:01:00.0/resource2` (this works on this machine;
`/dev/mem` is blocked), but it needs a polling daemon for the same reason.

## Proposed fix

The proper fix is in the radeon LVDS/AtomBIOS resume path:

1. After `radeon_resume_kms()` (and after a GPU reset), re-establish the
   LVDS transmitter configuration used at cold boot — 4 data lanes per link,
   and the matching `0x7b00` clock-enable value.
2. If that configuration cannot be derived reliably from the AtomBIOS
   tables after resume, a DMI-gated quirk for the iMac8,1 panel would be
   acceptable, similar in spirit to the existing iMac eDP quirks.
3. It would also be worth checking why the resume path chooses the 18-bit
   3-lane configuration; the panel is wired for 24-bit/4-lane and the cold
   boot path gets it right.

I can test patches on this machine and provide full clean/resume register
dumps (the complete BAR2 snapshot before suspend and after resume, plus the
live write/restore results).

## Related reports

- https://gitlab.freedesktop.org/drm/amd/-/issues/5719 — iMac11,2 RV730,
  panel dark after S3 because `0x7b0c` (panel power sequencer) is not
  restored; same class of iMac radeon resume register bug.
- https://gitlab.freedesktop.org/drm/amd/-/issues/4728 — RV620 LVDS
  corruption from an incorrect LVDS configuration.
- https://gitlab.freedesktop.org/drm/amd/-/issues/2679 — iMac10,1 black
  screen after resume.
- https://gitlab.freedesktop.org/drm/amd/-/issues/580 — iMac 21.5"
  late-2009 RV730 scrambled graphics.
- https://gitlab.freedesktop.org/mesa/mesa/-/issues/8008 — the only other
  iMac8,1/RV610 report found; a Mesa regression with a similar visual
  symptom, unrelated to resume.
