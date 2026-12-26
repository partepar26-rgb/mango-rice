# mango-rice: session environment and optional tty1 autostart.
# Sourced from ~/.profile via the managed "mango-rice" block.

case ":$PATH:" in
    *":$HOME/.local/bin:"*) ;;
    *) export PATH="$HOME/.local/bin:$PATH" ;;
esac

# Proprietary NVIDIA driver environment, applied only when its kernel module
# is loaded. Mesa / AMD / Intel systems are left untouched.
if [ -r /proc/driver/nvidia/version ]; then
    export WLR_NO_HARDWARE_CURSORS="${WLR_NO_HARDWARE_CURSORS:-1}"
    export LIBVA_DRIVER_NAME="${LIBVA_DRIVER_NAME:-nvidia}"
    export __GLX_VENDOR_LIBRARY_NAME="${__GLX_VENDOR_LIBRARY_NAME:-nvidia}"
    export GBM_BACKEND="${GBM_BACKEND:-nvidia-drm}"
    export NVD_BACKEND="${NVD_BACKEND:-direct}"
fi

export XDG_CURRENT_DESKTOP="${XDG_CURRENT_DESKTOP:-wlroots}"

# Start the compositor on tty1 login when no graphical session is active.
# Set MANGO_RICE_WM=mango to prefer the stock mangowc package, or re-run
# install.sh with --no-autostart to keep this block out of ~/.profile.
if [ -z "${WAYLAND_DISPLAY:-}" ] && [ -z "${DISPLAY:-}" ] &&
    [ "$(tty 2>/dev/null || true)" = "/dev/tty1" ]; then
    _rc_wm=""
    for _rc_cand in "${MANGO_RICE_WM:-mango-ext}" mango-ext mango; do
        if command -v "$_rc_cand" >/dev/null 2>&1; then
            _rc_wm="$_rc_cand"
            break
        fi
    done
    unset _rc_cand
    if [ -n "$_rc_wm" ]; then
        if command -v dbus-run-session >/dev/null 2>&1; then
            exec dbus-run-session -- sh -c '
                if command -v gnome-keyring-daemon >/dev/null 2>&1; then
                    runtime="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
                    mkdir -p "$runtime/keyring" 2>/dev/null &&
                        chmod 700 "$runtime/keyring" 2>/dev/null || true
                    printf "\n" |
                        gnome-keyring-daemon --daemonize --unlock --components=secrets \
                            >/dev/null 2>&1 || true
                fi
                exec "$1"
            ' sh "$_rc_wm"
        else
            exec "$_rc_wm"
        fi
    fi
    unset _rc_wm
fi
