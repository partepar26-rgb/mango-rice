#!/bin/sh
# Enable the minimal runit services needed by mango-rice on Void Linux.
# Called by install.sh --enable-services, or run manually:
#   sh system/void-services.sh [--networkmanager]

set -eu

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    if command -v doas >/dev/null 2>&1; then
        SUDO=doas
    elif command -v sudo >/dev/null 2>&1; then
        SUDO=sudo
    else
        echo "void-services: need doas or sudo" >&2
        exit 1
    fi
fi

enable_service() {
    svc="$1"
    if [ -e "/var/service/$svc" ]; then
        echo "service $svc: already enabled"
        return 0
    fi
    if [ ! -d "/etc/sv/$svc" ]; then
        echo "service $svc: not installed, skipping" >&2
        return 0
    fi
    $SUDO ln -s "/etc/sv/$svc" "/var/service/$svc"
    echo "service $svc: enabled"
}

enable_service dbus
enable_service elogind

if [ "${1:-}" = "--networkmanager" ]; then
    enable_service NetworkManager
fi
