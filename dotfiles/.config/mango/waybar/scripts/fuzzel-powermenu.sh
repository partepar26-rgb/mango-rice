#!/bin/bash

export PATH="$HOME/.local/bin:/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin:$PATH"

SELECTION="$(printf "Suspend\nLog out\nReboot\nShutdown" | fuzzel --dmenu -l 4 -p "")"

case "$SELECTION" in
    *"Suspend")
        loginctl suspend
        ;;
    *"Log out")
        if command -v mmsg >/dev/null 2>&1; then
            mmsg -q
        else
            pkill -TERM -x mango
        fi
        ;;
    *"Reboot")
        loginctl reboot
        ;;
    *"Shutdown")
        loginctl poweroff
        ;;
esac


