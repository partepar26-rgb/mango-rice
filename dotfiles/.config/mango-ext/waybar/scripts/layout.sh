#!/bin/sh
# Layout indicator for mango-ext via mmsg (dwl-ipc)
MMSG="${MMSG:-$(command -v mmsg 2>/dev/null || echo /usr/local/bin/mmsg)}"
out=$("$MMSG" -g -o 2>/dev/null | awk '$3 == 1 { print $1; exit }')
[ -n "$out" ] || exit 0
sym=$("$MMSG" -o "$out" -g -l 2>/dev/null | awk '{ print $2; exit }')
case "$sym" in
    T)  echo "Tile" ;;
    S)  echo "Scroller" ;;
    G)  echo "Grid" ;;
    M)  echo "Monocle" ;;
    K)  echo "Deck" ;;
    CT) echo "Center Tile" ;;
    RT) echo "Right Tile" ;;
    VS) echo "Vertical Scroller" ;;
    VT) echo "Vertical Tile" ;;
    VG) echo "Vertical Grid" ;;
    VK) echo "Vertical Deck" ;;
    CV) echo "Canvas" ;;
    DW) echo "Dwindle" ;;
    F)  echo "Fair" ;;
    VF) echo "Vertical Fair" ;;
    *)  [ -n "$sym" ] && echo "$sym" ;;
esac
