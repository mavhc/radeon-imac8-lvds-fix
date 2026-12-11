#!/bin/sh
# Remove the radeon_lvds_fix DKMS module.
# Run as root from anywhere: sudo ./uninstall.sh
set -eu

NAME=radeon-lvds-fix
VERSION=1.0
SRC=/usr/src/${NAME}-${VERSION}

if [ "$(id -u)" -ne 0 ]; then
	echo "error: run as root (sudo $0)" >&2
	exit 1
fi

rmmod radeon_lvds_fix 2>/dev/null || true
dkms remove "${NAME}/${VERSION}" --all 2>/dev/null || true
rm -rf "$SRC"
rm -f /etc/modules-load.d/radeon-lvds-fix.conf

echo "Removed."
