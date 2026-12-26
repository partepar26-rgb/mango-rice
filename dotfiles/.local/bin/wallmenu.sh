#!/bin/sh

WALL_DIR="$HOME/Pictures/wallpapers"

[ -d "$WALL_DIR" ] || exit 0

CATEGORY=$(find "$WALL_DIR" -mindepth 1 -maxdepth 1 -type d \
    -printf '%f\n' | sort | fuzzel --dmenu -p "")

[ -z "$CATEGORY" ] && exit 0

CATEGORY_DIR="$WALL_DIR/$CATEGORY"

SELECTED=$(find "$CATEGORY_DIR" -maxdepth 1 -type f \
    \( -iname "*.jpg" -o -iname "*.jpeg" -o -iname "*.png" -o -iname "*.webp" \) \
    -printf '%f\n' | sort | fuzzel --dmenu -p "")

[ -n "$SELECTED" ] && ~/.local/bin/setwall.sh "$CATEGORY_DIR/$SELECTED"
