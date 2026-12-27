#!/bin/sh
# Compile mango-shot (GTK3 screenshot helper) into ~/.local/bin/mango-shot.
#
# Usage: build/mango-shot.sh [--output PATH] [--dry-run]
#
# Environment:
#   MANGO_SHOT_SRC   source file (default: dotfiles/.local/src/mango-shot.c)
#   MANGO_SHOT_OUT   output binary (default: $HOME/.local/bin/mango-shot)
#   CC               C compiler (default: gcc)

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
SRC="${MANGO_SHOT_SRC:-$ROOT/dotfiles/.local/src/mango-shot.c}"
OUT="${MANGO_SHOT_OUT:-$HOME/.local/bin/mango-shot}"
CC="${CC:-gcc}"
DRY_RUN=0

while [ "$#" -gt 0 ]; do
    case "$1" in
        --output)
            [ "$#" -ge 2 ] || { printf '[mango-shot] error: --output needs a path\n' >&2; exit 1; }
            OUT="$2"
            shift
            ;;
        --output=*) OUT="${1#*=}" ;;
        --dry-run) DRY_RUN=1 ;;
        -h|--help)
            sed -n '2,9p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        *)
            printf '[mango-shot] error: unknown argument: %s\n' "$1" >&2
            exit 1
            ;;
    esac
    shift
done

say() { printf '[mango-shot] %s\n' "$*"; }
die() { printf '[mango-shot] error: %s\n' "$*" >&2; exit 1; }

[ -f "$SRC" ] || die "source not found: $SRC"

if ! command -v "$CC" >/dev/null 2>&1; then
    if [ "$DRY_RUN" = 1 ]; then
        say "would require '$CC' (not found)"
    else
        die "'$CC' not found; install packages from packages/mango-shot-deps.txt"
    fi
fi

if command -v pkg-config >/dev/null 2>&1; then
    if pkg-config --exists gtk+-3.0 pangocairo; then
        CFLAGS=$(pkg-config --cflags gtk+-3.0 pangocairo)
        LIBS=$(pkg-config --libs gtk+-3.0 pangocairo)
    elif [ "$DRY_RUN" = 1 ]; then
        say "would require gtk+-3.0 and pangocairo (pkg-config files not found)"
        CFLAGS=""
        LIBS=""
    else
        die "gtk+-3.0 / pangocairo development files not found; install packages from packages/mango-shot-deps.txt"
    fi
else
    if [ "$DRY_RUN" = 1 ]; then
        say "would require pkg-config (not found)"
    else
        die "pkg-config not found; install packages from packages/mango-shot-deps.txt"
    fi
    CFLAGS=""
    LIBS=""
fi

if [ "$DRY_RUN" = 1 ]; then
    say "would compile $SRC -> $OUT"
    exit 0
fi

mkdir -p -- "$(dirname -- "$OUT")"
TMP_BIN=$(mktemp "$(dirname -- "$OUT")/.mango-shot.XXXXXX")
trap 'rm -f -- "$TMP_BIN"' EXIT HUP INT TERM

say "compiling $SRC -> $OUT"
# CFLAGS/LIBS intentionally undergo word splitting.
# shellcheck disable=SC2086
"$CC" -O2 -Wall -o "$TMP_BIN" "$SRC" $CFLAGS $LIBS -lm
chmod 755 -- "$TMP_BIN"
mv -f -- "$TMP_BIN" "$OUT"
trap - EXIT HUP INT TERM
say "done: $OUT"
