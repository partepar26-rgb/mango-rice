#!/bin/sh
# Keyboard layout indicator for mango-ext via mmsg (dwl-ipc)
MMSG="${MMSG:-$(command -v mmsg 2>/dev/null || echo /usr/local/bin/mmsg)}"
out=$("$MMSG" -g -o 2>/dev/null | awk '$3 == 1 { print $1; exit }')
[ -n "$out" ] || exit 0
layout=$("$MMSG" -o "$out" -g -k 2>/dev/null | awk '{ print $2; exit }')
[ -n "$layout" ] || exit 0

case "$layout" in
    us) echo "English (US)" ;;
    ru) echo "Russian (RU)" ;;
    gb) echo "English (UK)" ;;
    ua) echo "Ukrainian (UA)" ;;
    de) echo "German (DE)" ;;
    fr) echo "French (FR)" ;;
    *)  echo "$layout" ;;
esac
