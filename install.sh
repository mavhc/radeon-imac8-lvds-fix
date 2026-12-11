#!/bin/sh
# Install the radeon_lvds_fix DKMS module.
# Run as root from the repository root: sudo ./install.sh
set -eu

NAME=radeon-lvds-fix
VERSION=1.0
SRC=/usr/src/${NAME}-${VERSION}

if [ "$(id -u)" -ne 0 ]; then
	echo "error: run as root (sudo $0)" >&2
	exit 1
fi

if ! command -v dkms >/dev/null 2>&1; then
	echo "error: dkms is not installed (apt install dkms)" >&2
	exit 1
fi

# Replace any previous copy so upgrades are clean.
if dkms status "${NAME}/${VERSION}" 2>/dev/null | grep -q installed; then
	rmmod radeon_lvds_fix 2>/dev/null || true
	dkms remove "${NAME}/${VERSION}" --all
fi
rm -rf "$SRC"

install -d "$SRC"
install -m 0644 radeon_lvds_fix.c Makefile dkms.conf "$SRC"/

dkms add "$SRC"
dkms build "${NAME}/${VERSION}"
dkms install "${NAME}/${VERSION}"

echo "radeon_lvds_fix" > /etc/modules-load.d/radeon-lvds-fix.conf
modprobe radeon_lvds_fix || true

echo "Installed. Check with: dkms status; dmesg | grep radeon_lvds_fix"
