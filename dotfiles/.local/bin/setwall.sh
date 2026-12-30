#!/bin/sh
# setwall.sh - set a wallpaper, regenerate the pywal palette and refresh themed apps.
#
# Usage:
#   setwall.sh [WALLPAPER]
#
# Without arguments it restores the last pywal palette (or applies the bundled
# default wallpaper if pywal has never been used) and re-applies the last
# wallpaper. With a path it generates a new palette from that image.
# Set MANGO_RICE_NO_WBG=1 to skip launching wbg (used by install.sh).

set -u

WAL_DIR="${XDG_CACHE_HOME:-$HOME/.cache}/wal"
DEFAULT_WALL="$HOME/Pictures/wallpapers/default/default.png"
WALL_ARG="${1:-}"
WALL="$WALL_ARG"

if [ -z "$WALL" ]; then
    if [ -s "$WAL_DIR/wal" ]; then
        WALL=$(cat "$WAL_DIR/wal")
    else
        WALL="$DEFAULT_WALL"
    fi
fi

if [ ! -f "$WALL" ]; then
    echo "setwall: wallpaper not found: $WALL" >&2
    exit 1
fi

# Generate the palette and pywal output files (do not let pywal set the wallpaper).
if command -v wal >/dev/null 2>&1; then
    if [ -z "$WALL_ARG" ] && [ -s "$WAL_DIR/colors.json" ] && [ -s "$WAL_DIR/wal" ]; then
        wal -n -R >/dev/null 2>&1 || wal -n -i "$WALL" >/dev/null 2>&1 || true
    else
        wal -n -i "$WALL" >/dev/null 2>&1 || true
    fi
fi

# Refresh the runtime color files that GTK/fuzzel/mako read.
# These are real files in ~/.config (not symlinks into the dotfiles repo).
if [ -r "$WAL_DIR/colors-waybar.css" ] && [ -d "$HOME/.config/waybar" ]; then
    cp -f "$WAL_DIR/colors-waybar.css" "$HOME/.config/waybar/colors-waybar.css" 2>/dev/null || true
fi
if [ -r "$WAL_DIR/colors-fuzzel.ini" ] && [ -d "$HOME/.config/fuzzel" ]; then
    cp -f "$WAL_DIR/colors-fuzzel.ini" "$HOME/.config/fuzzel/colors-fuzzel.ini" 2>/dev/null || true
fi
if [ -r "$WAL_DIR/mako" ] && [ -d "$HOME/.config/mako" ]; then
    cp -f "$WAL_DIR/mako" "$HOME/.config/mako/config" 2>/dev/null || true
fi
if [ -r "$WAL_DIR/colors-gtk.css" ]; then
    for gtk_ver in 3.0 4.0; do
        gtk_dest="$HOME/.config/gtk-$gtk_ver/gtk.css"
        if [ -d "$HOME/.config/gtk-$gtk_ver" ]; then
            [ -L "$gtk_dest" ] && rm -f -- "$gtk_dest"
            cp -f -- "$WAL_DIR/colors-gtk.css" "$gtk_dest" 2>/dev/null || true
        fi
    done
fi

if [ "${MANGO_RICE_NO_WBG:-0}" != "1" ] && command -v wbg >/dev/null 2>&1; then
    pkill -x wbg 2>/dev/null || true
    wbg "$WALL" >/dev/null 2>&1 &
fi

if command -v pywalfox >/dev/null 2>&1; then
    pywalfox update >/dev/null 2>&1 || true
fi
if command -v makoctl >/dev/null 2>&1; then
    makoctl reload >/dev/null 2>&1 || true
fi

exit 0
