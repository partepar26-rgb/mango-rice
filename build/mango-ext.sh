#!/bin/sh
# Build and install mango-ext from a pinned upstream commit plus the local patch.
#
# mango-ext 0.13 (the pinned commit below) links against scenefx-0.4 and
# wlroots-0.19. Void's packaged scenefx is 0.5 (wlroots-0.20), so this script
# also builds scenefx 0.4.1 from a pinned tag and installs it into the same
# prefix. Both libraries are isolated from the packaged 0.5 stack by their
# versioned names (libscenefx-0.4.so / libwlroots-0.19.so).
#
# Usage: build/mango-ext.sh [--dry-run]
#
# Environment:
#   MANGO_EXT_PREFIX      install prefix (default: /usr/local)
#   MANGO_EXT_BUILD_DIR   build cache (default: ${XDG_CACHE_HOME:-$HOME/.cache}/mango-rice/build)
#   MANGO_EXT_REPO        mango-ext source repository
#   SCENEFX_REPO          scenefx source repository

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
PATCH="$ROOT/patches/mango-ext.patch"

MANGO_EXT_COMMIT="2851c150257cc4e090821d3107f25fa1d27f122c"
MANGO_EXT_REPO="${MANGO_EXT_REPO:-https://github.com/themg95/mango-ext.git}"
SCENEFX_COMMIT="0f069970b410195aa5908d98c6fb41f3f0cd6e76"
SCENEFX_REPO="${SCENEFX_REPO:-https://github.com/wlrfx/scenefx.git}"

PREFIX="${MANGO_EXT_PREFIX:-/usr/local}"
BUILD_ROOT="${MANGO_EXT_BUILD_DIR:-${XDG_CACHE_HOME:-$HOME/.cache}/mango-rice/build}"
DRY_RUN=0

[ "${1:-}" = "--dry-run" ] && DRY_RUN=1

say() { printf '[mango-ext] %s\n' "$*"; }
die() { printf '[mango-ext] error: %s\n' "$*" >&2; exit 1; }

[ -f "$PATCH" ] || die "patch not found: $PATCH"

SUDO=""
if [ "$(id -u)" -ne 0 ]; then
    case "$PREFIX" in
        /usr|/usr/*|/opt|/opt/*)
            if command -v doas >/dev/null 2>&1; then
                SUDO=doas
            elif command -v sudo >/dev/null 2>&1; then
                SUDO=sudo
            else
                die "need doas or sudo to install into $PREFIX"
            fi
            ;;
    esac
fi

for cmd in git meson ninja pkg-config; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        if [ "$DRY_RUN" = 1 ]; then
            say "would require '$cmd' (not found)"
        else
            die "'$cmd' not found; install packages from packages/build-deps.txt"
        fi
    fi
done

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$PREFIX/lib64/pkgconfig:/usr/local/lib/pkgconfig:/usr/local/lib64/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"

checkout_pinned() {
    repo="$1"
    commit="$2"
    src="$3"
    label="$4"

    if [ "$DRY_RUN" = 1 ]; then
        if [ -d "$src/.git" ]; then
            say "would fetch $repo at $commit in $src"
        else
            say "would clone $repo at $commit into $src"
        fi
        return 0
    fi

    mkdir -p "$(dirname -- "$src")"
    if [ ! -d "$src/.git" ]; then
        say "$label: cloning $repo"
        rm -rf -- "$src"
        git clone "$repo" "$src"
    else
        say "$label: fetching $repo"
        git -C "$src" remote set-url origin "$repo"
        git -C "$src" fetch --tags --force origin
    fi

    say "$label: checking out ${commit%"${commit#????????}"}"
    git -C "$src" checkout -f "$commit"
    git -C "$src" clean -fdx
}

meson_build_install() {
    src="$1"
    build="$2"
    label="$3"
    shift 3

    if [ "$DRY_RUN" = 1 ]; then
        say "would configure $label: meson setup $build $src --prefix=$PREFIX --libdir=lib --buildtype=release $*"
        say "would compile and install $label into $PREFIX"
        return 0
    fi

    rm -rf -- "$build"
    say "$label: configuring (prefix=$PREFIX)"
    meson setup "$build" "$src" --prefix="$PREFIX" --libdir=lib --buildtype=release "$@"
    say "$label: compiling"
    ninja -C "$build"
    say "$label: installing into $PREFIX"
    if [ -n "$SUDO" ]; then
        "$SUDO" meson install -C "$build"
    else
        meson install -C "$build"
    fi
}

if [ "$DRY_RUN" = 1 ]; then
    say "dry run: no changes will be made"
fi

# ---------------------------------------------------------------------------
# 1. scenefx 0.4.1 (provides scenefx-0.4, matching wlroots-0.19)
# ---------------------------------------------------------------------------
SCENEFX_SRC="$BUILD_ROOT/scenefx/src"
SCENEFX_BUILD="$BUILD_ROOT/scenefx/build"
checkout_pinned "$SCENEFX_REPO" "$SCENEFX_COMMIT" "$SCENEFX_SRC" "scenefx"
meson_build_install "$SCENEFX_SRC" "$SCENEFX_BUILD" "scenefx" -Dexamples=false

if [ "$DRY_RUN" = 0 ] && [ "$PREFIX" = "/usr/local" ] && command -v ldconfig >/dev/null 2>&1; then
    say "refreshing the dynamic linker cache"
    if [ -n "$SUDO" ]; then
        "$SUDO" ldconfig
    else
        ldconfig
    fi
fi

# ---------------------------------------------------------------------------
# 2. mango-ext (pinned commit + patches/mango-ext.patch)
# ---------------------------------------------------------------------------
MANGO_SRC="$BUILD_ROOT/mango-ext/src"
MANGO_BUILD="$BUILD_ROOT/mango-ext/build"
checkout_pinned "$MANGO_EXT_REPO" "$MANGO_EXT_COMMIT" "$MANGO_SRC" "mango-ext"

if [ "$DRY_RUN" = 1 ]; then
    say "would apply $PATCH to $MANGO_SRC"
    meson_build_install "$MANGO_SRC" "$MANGO_BUILD" "mango-ext" -Dxwayland=disabled
else
    say "mango-ext: applying patches/mango-ext.patch"
    git -C "$MANGO_SRC" apply --check "$PATCH" || die "patch does not apply cleanly to $MANGO_EXT_COMMIT"
    git -C "$MANGO_SRC" apply "$PATCH"

    pkg-config --exists 'scenefx-0.4 >= 0.4.1' || die "scenefx-0.4 not found in $PKG_CONFIG_PATH"
    say "mango-ext: using $(pkg-config --modversion scenefx-0.4) ($(pkg-config --variable=pcfiledir scenefx-0.4))"

    meson_build_install "$MANGO_SRC" "$MANGO_BUILD" "mango-ext" -Dxwayland=disabled
fi

say "done: $PREFIX/bin/mango-ext, $PREFIX/bin/mmsg and $PREFIX/lib/libscenefx-0.4.so"
