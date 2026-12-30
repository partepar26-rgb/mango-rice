#!/usr/bin/env bash
# mango-rice installer for Void Linux.
# Installs packages, builds mango-ext, links dotfiles and prepares pywal colors.
# Everything user-facing is backed up before it is replaced.

set -Eeuo pipefail

ROOT="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd -P)"
DOTFILES="$ROOT/dotfiles"
ASSETS="$ROOT/assets"
PACKAGES="$ROOT/packages"

DRY_RUN=0
ASSUME_YES=0
PROFILE="full"
OVERLAY=""
SKIP_PACKAGES=0
SKIP_MANGO_EXT=0
NO_AUTOSTART=0
NO_COLORS=0
RECOLOR=0
ENABLE_SERVICES=0

BACKUP_ROOT=""
BACKUP_USED=0
STAMP="$(date +%Y%m%d-%H%M%S)"
SUDO=""

n_link=0
n_build=0
n_skip=0
n_backup=0
n_copy=0
n_icon=0
n_edit=0

usage() {
    cat <<'EOF'
mango-rice installer (Void Linux)

Usage:
  ./install.sh [OPTIONS]

Options:
  --profile minimal|full   Package set to install (default: full)
  --overlay DIR            Layer a private overlay on top of the public dotfiles
  --skip-packages          Do not run xbps-install
  --skip-mango-ext         Do not build the custom mango-ext compositor
  --no-autostart           Do not add the tty1 autostart block to ~/.profile
  --no-colors              Do not seed pywal during install; the bundled fallback
                           palette is used until setwall.sh runs at login
  --recolor                Regenerate pywal from the default wallpaper even if
                           an existing pywal palette is present
  --enable-services        Enable dbus + elogind runit services (needs doas/sudo)
  --dry-run                Show the plan without changing anything
  -y, --yes                Assume yes for xbps-install
  -h, --help               Show this help

What is backed up:
  Existing files/symlinks that are replaced are moved to
  ~/.local/state/mango-rice/backups/<timestamp>/

Environment:
  TMPDIR                   Directory for temporary files (default: /tmp)
EOF
}

log() { printf '%s\n' "$*"; }
act() { printf '  %s\n' "$*"; }
warn() { printf 'warning: %s\n' "$*" >&2; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }

while [ "$#" -gt 0 ]; do
    case "$1" in
        --dry-run) DRY_RUN=1 ;;
        -y|--yes) ASSUME_YES=1 ;;
        --profile)
            [ "$#" -ge 2 ] || die "--profile needs a value (minimal|full)"
            PROFILE="$2"
            shift
            ;;
        --profile=*) PROFILE="${1#*=}" ;;
        --overlay)
            [ "$#" -ge 2 ] || die "--overlay needs a directory"
            OVERLAY="$2"
            shift
            ;;
        --overlay=*) OVERLAY="${1#*=}" ;;
        --skip-packages) SKIP_PACKAGES=1 ;;
        --skip-mango-ext) SKIP_MANGO_EXT=1 ;;
        --no-autostart) NO_AUTOSTART=1 ;;
        --no-colors) NO_COLORS=1 ;;
        --recolor) RECOLOR=1 ;;
        --enable-services) ENABLE_SERVICES=1 ;;
        -h|--help) usage; exit 0 ;;
        *) die "unknown option: $1 (run ./install.sh --help)" ;;
    esac
    shift
done

case "$PROFILE" in
    minimal|full) ;;
    *) die "invalid --profile '$PROFILE' (expected minimal or full)" ;;
esac

[ "$(id -u)" -ne 0 ] || die "run as your normal user, not root (the script uses doas/sudo only for system steps)"
[ -n "${HOME:-}" ] || die "HOME is not set"
[ -d "$HOME" ] && [ -w "$HOME" ] || die "HOME is not a writable directory: $HOME"
[ -d "$DOTFILES" ] || die "dotfiles directory not found next to install.sh: $DOTFILES"

if [ -n "$OVERLAY" ]; then
    [ -d "$OVERLAY" ] || die "overlay directory not found: $OVERLAY"
    OVERLAY="$(cd -- "$OVERLAY" && pwd -P)"
    [ -d "$OVERLAY/dotfiles" ] || warn "overlay has no dotfiles/ directory: $OVERLAY"
fi

TMP_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/mango-rice.XXXXXX")"
trap 'rm -rf -- "$TMP_ROOT"' EXIT

resolve_sudo() {
    SUDO=""
    if command -v doas >/dev/null 2>&1; then
        SUDO="doas"
        return 0
    fi
    if command -v sudo >/dev/null 2>&1; then
        SUDO="sudo"
        return 0
    fi
    return 1
}

# ---------------------------------------------------------------------------
# Backup and linking helpers
# ---------------------------------------------------------------------------

backup_item() {
    local rel="$1"
    local src="$HOME/$rel"
    local dest="$BACKUP_ROOT/$rel"

    [ -n "$rel" ] || return 0
    [ -e "$src" ] || [ -L "$src" ] || return 0

    n_backup=$((n_backup + 1))
    if [ "$DRY_RUN" = 1 ]; then
        act "[backup] ~/$rel"
        return 0
    fi

    mkdir -p -- "$(dirname -- "$dest")"
    mv -- "$src" "$dest"
    BACKUP_USED=1
    act "[backup] ~/$rel -> ~/.local/state/mango-rice/backups/$STAMP/$rel"
}

# Make sure every parent component of $1 (relative to HOME) is a real directory.
# If a component is a symlink or a non-directory, back it up first and replace it.
ensure_parent_dirs() {
    local rel="$1"
    local dir="${rel%/*}"
    local cur="$HOME"
    local part relp
    local -a parts

    [ "$dir" != "$rel" ] || return 0
    IFS='/' read -r -a parts <<< "$dir"
    for part in "${parts[@]}"; do
        [ -n "$part" ] || continue
        cur="$cur/$part"
        relp="${cur#"$HOME"/}"
        if [ -L "$cur" ] || { [ -e "$cur" ] && [ ! -d "$cur" ]; }; then
            backup_item "$relp"
            if [ "$DRY_RUN" = 0 ]; then
                mkdir -p -- "$cur"
            fi
        elif [ ! -d "$cur" ]; then
            if [ "$DRY_RUN" = 1 ]; then
                act "[mkdir] ~/$relp"
            else
                mkdir -p -- "$cur"
            fi
        fi
    done
}

# Symlink $HOME/<rel> to <src>. Symlinked files stay editable in the repo.
install_link() {
    local rel="$1"
    local src="$2"
    local dest="$HOME/$rel"

    if [ -L "$dest" ] && [ "$(readlink -- "$dest")" = "$src" ]; then
        n_skip=$((n_skip + 1))
        return 0
    fi

    ensure_parent_dirs "$rel"

    if [ -e "$dest" ] || [ -L "$dest" ]; then
        backup_item "$rel"
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[link] ~/$rel -> ${src#"$ROOT"/}"
        n_link=$((n_link + 1))
        return 0
    fi

    ln -s -- "$src" "$dest"
    act "[link] ~/$rel -> ${src#"$ROOT"/}"
    n_link=$((n_link + 1))
}

# Copy a fallback/runtime file if the target is missing or is a symlink.
# Existing regular files are left alone so user state is never clobbered.
# The optional fourth argument set to 0 also leaves symlinks untouched (used
# for settings.ini, where an overlay-provided link must win).
install_fallback() {
    local rel="$1"
    local src="$2"
    local dest="$HOME/$rel"
    local replace_regular="${3:-0}"
    local replace_symlink="${4:-1}"

    if [ -f "$dest" ] && [ ! -L "$dest" ] && [ "$replace_regular" = 0 ]; then
        n_skip=$((n_skip + 1))
        return 0
    fi
    if [ "$replace_symlink" = 0 ] && [ -L "$dest" ]; then
        n_skip=$((n_skip + 1))
        return 0
    fi

    ensure_parent_dirs "$rel"

    if [ -e "$dest" ] || [ -L "$dest" ]; then
        if [ -f "$dest" ] && [ ! -L "$dest" ] && cmp -s -- "$src" "$dest"; then
            n_skip=$((n_skip + 1))
            return 0
        fi
        backup_item "$rel"
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[copy] ~/$rel <- ${src#"$ROOT"/}"
        n_copy=$((n_copy + 1))
        return 0
    fi

    cp -- "$src" "$dest"
    chmod 644 -- "$dest" 2>/dev/null || true
    act "[copy] ~/$rel <- ${src#"$ROOT"/}"
    n_copy=$((n_copy + 1))
}

# ---------------------------------------------------------------------------
# Packages
# ---------------------------------------------------------------------------

read_package_list() {
    local file="$1"
    [ -f "$file" ] || return 0
    sed -e 's/#.*//' -- "$file" | tr -s '[:space:]' '\n' | sed '/^$/d'
}

collect_packages() {
    {
        read_package_list "$PACKAGES/void-base.txt"
        read_package_list "$PACKAGES/mango-shot-deps.txt"
        if [ "$PROFILE" = "full" ]; then
            read_package_list "$PACKAGES/void-apps.txt"
        fi
        if [ "$SKIP_MANGO_EXT" = 0 ]; then
            read_package_list "$PACKAGES/build-deps.txt"
        fi
        if [ -n "$OVERLAY" ] && [ -d "$OVERLAY/packages" ]; then
            while IFS= read -r -d '' f; do
                read_package_list "$f"
            done < <(find "$OVERLAY/packages" -maxdepth 1 -type f -name '*.txt' -print0 | sort -z)
        fi
    } | awk 'NF && !seen[$0]++'
}

install_packages() {
    local -a pkgs=()
    local pkg

    mapfile -t pkgs < <(collect_packages)
    [ "${#pkgs[@]}" -gt 0 ] || { act "[skip] package list is empty"; return 0; }

    if [ "$SKIP_PACKAGES" = 1 ]; then
        act "[skip] packages (--skip-packages)"
        return 0
    fi

    if [ "$DRY_RUN" = 1 ]; then
        local -a shown=()
        local dry_sudo
        if resolve_sudo; then dry_sudo="$SUDO"; else dry_sudo="doas/sudo"; fi
        shown=("$dry_sudo" xbps-install -S)
        if [ "$ASSUME_YES" = 1 ]; then shown+=(-y); fi
        shown+=("${pkgs[@]}")
        act "[pkg] would run: ${shown[*]}"
        return 0
    fi

    if ! { [ -r /etc/os-release ] && grep -Eq '^ID="?void"?$' /etc/os-release; }; then
        die "package installation is for Void Linux only; rerun with --skip-packages on other systems"
    fi
    command -v xbps-install >/dev/null 2>&1 || die "xbps-install not found; rerun with --skip-packages or install xbps"
    resolve_sudo || die "need doas or sudo to install packages (or rerun with --skip-packages)"

    log "  installing ${#pkgs[@]} packages with xbps-install (profile: $PROFILE)"
    if [ "$ASSUME_YES" = 1 ]; then
        "$SUDO" xbps-install -S -y "${pkgs[@]}"
    else
        "$SUDO" xbps-install -S "${pkgs[@]}"
    fi
}

install_mango_ext() {
    if [ "$SKIP_MANGO_EXT" = 1 ]; then
        act "[skip] mango-ext build (--skip-mango-ext)"
        return 0
    fi

    if [ "$DRY_RUN" = 1 ]; then
        sh "$ROOT/build/mango-ext.sh" --dry-run
        return 0
    fi

    log "  building mango-ext from the pinned commit + patch"
    sh "$ROOT/build/mango-ext.sh"
}

enable_services() {
    if [ "$ENABLE_SERVICES" = 0 ]; then
        act "[skip] runit services (use --enable-services to enable dbus + elogind)"
        return 0
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[service] would enable dbus + elogind via system/void-services.sh"
        return 0
    fi

    sh "$ROOT/system/void-services.sh"
}

# ---------------------------------------------------------------------------
# Dotfiles
# ---------------------------------------------------------------------------

collect_dotfiles() {
    {
        (cd -- "$DOTFILES" && find . -type f -print)
        if [ -n "$OVERLAY" ] && [ -d "$OVERLAY/dotfiles" ]; then
            (cd -- "$OVERLAY/dotfiles" && find . -type f -print)
        fi
    } | sed 's|^\./||' | LC_ALL=C sort -u
}

install_dotfiles() {
    local rel src

    while IFS= read -r rel; do
        [ -n "$rel" ] || continue

        if [ "$rel" = ".profile.d/rice.sh" ] && [ "$NO_AUTOSTART" = 1 ]; then
            n_skip=$((n_skip + 1))
            continue
        fi

        if [ -n "$OVERLAY" ] && [ -f "$OVERLAY/dotfiles/$rel" ]; then
            src="$OVERLAY/dotfiles/$rel"
        else
            src="$DOTFILES/$rel"
        fi

        install_link "$rel" "$src"
    done < <(collect_dotfiles)
}

# Install the bundled YAMIS icon theme as real files. Existing themes are kept
# (including a user-installed copy), and an overlay can supply its own
# dotfiles/.local/share/icons/YAMIS/ directory.
install_icon_theme() {
    local archive="$ASSETS/icons/YAMIS.tar.gz"
    local expected="3413d300ce9ccfcc56805e2d44be702c00606fea1964abf5adbd12f7469d826b"
    local rel=".local/share/icons/YAMIS"
    local dest="$HOME/$rel"
    local icons_root="$HOME/.local/share/icons"
    local unpack="$TMP_ROOT/yamis-unpack"
    local actual

    if [ -n "$OVERLAY" ] && [ -d "$OVERLAY/dotfiles/$rel" ]; then
        act "[skip] YAMIS icon theme (overlay supplies ~/$rel)"
        n_skip=$((n_skip + 1))
        return 0
    fi
    if [ -f "$dest/index.theme" ]; then
        n_skip=$((n_skip + 1))
        return 0
    fi
    [ -f "$archive" ] || die "YAMIS icon archive not found: $archive"

    if command -v sha256sum >/dev/null 2>&1; then
        actual="$(sha256sum -- "$archive" | awk '{print $1}')"
        [ "$actual" = "$expected" ] || die "YAMIS archive checksum mismatch: $archive"
    else
        warn "sha256sum not found; skipping YAMIS archive checksum verification"
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[icons] ~/$rel <- ${archive#"$ROOT"/}"
        n_icon=$((n_icon + 1))
        return 0
    fi

    rm -rf -- "$unpack"
    mkdir -p -- "$unpack"
    tar -xzf "$archive" -C "$unpack"
    [ -f "$unpack/YAMIS/index.theme" ] || die "YAMIS archive is missing YAMIS/index.theme"

    ensure_parent_dirs "$rel"
    if [ -e "$dest" ] || [ -L "$dest" ]; then
        backup_item "$rel"
    fi
    mkdir -p -- "$icons_root"
    mv -- "$unpack/YAMIS" "$dest"
    act "[icons] ~/$rel <- ${archive#"$ROOT"/}"
    n_icon=$((n_icon + 1))
}

# Compile the C mango-shot helper into ~/.local/bin/mango-shot. The binary is
# a real file (not a symlink); the source itself is linked from dotfiles.
install_mango_shot() {
    local rel=".local/bin/mango-shot"
    local dest="$HOME/$rel"
    local src="$DOTFILES/.local/src/mango-shot.c"
    local tmp_bin="$TMP_ROOT/mango-shot"

    if [ -n "$OVERLAY" ] && [ -f "$OVERLAY/dotfiles/$rel" ]; then
        act "[skip] mango-shot build (overlay supplies ~/$rel)"
        n_skip=$((n_skip + 1))
        return 0
    fi
    if [ -n "$OVERLAY" ] && [ -f "$OVERLAY/dotfiles/.local/src/mango-shot.c" ]; then
        src="$OVERLAY/dotfiles/.local/src/mango-shot.c"
    fi

    if [ "$DRY_RUN" = 1 ]; then
        MANGO_SHOT_SRC="$src" sh "$ROOT/build/mango-shot.sh" --output "$dest" --dry-run
        return 0
    fi

    if ! MANGO_SHOT_SRC="$src" sh "$ROOT/build/mango-shot.sh" --output "$tmp_bin"; then
        die "mango-shot build failed; install packages/mango-shot-deps.txt and rerun"
    fi

    ensure_parent_dirs "$rel"

    if [ -f "$dest" ] && [ ! -L "$dest" ] && cmp -s -- "$tmp_bin" "$dest"; then
        n_skip=$((n_skip + 1))
        return 0
    fi
    if [ -e "$dest" ] || [ -L "$dest" ]; then
        backup_item "$rel"
    fi

    cp -- "$tmp_bin" "$dest"
    chmod 755 -- "$dest"
    act "[build] ~/$rel <- ${src#"$ROOT"/}"
    n_build=$((n_build + 1))
}

# ---------------------------------------------------------------------------
# Runtime color files / wallpaper / pywal
# ---------------------------------------------------------------------------

seed_fallback_files() {
    local fallback="$ASSETS/fallback"

    # Fallback pywal cache files: only created if missing, so an existing
    # palette is never destroyed before the new one is generated.
    install_fallback ".cache/wal/colors-waybar.css" "$fallback/colors-waybar.css"
    install_fallback ".cache/wal/colors-fuzzel.ini" "$fallback/colors-fuzzel.ini"
    install_fallback ".cache/wal/mako" "$fallback/mako-config"
    install_fallback ".cache/wal/colors-mango.conf" "$fallback/colors-mango.conf"
    install_fallback ".cache/wal/colors-mango-ext.conf" "$fallback/colors-mango-ext.conf"
    install_fallback ".cache/wal/colors-gtk.css" "$fallback/colors-gtk.css"

    # Runtime files read by Waybar, fuzzel, mako and GTK 3/4. They are real
    # files in ~/.config so setwall.sh can refresh them without touching the
    # repo.
    install_fallback ".config/waybar/colors-waybar.css" "$fallback/colors-waybar.css"
    install_fallback ".config/fuzzel/colors-fuzzel.ini" "$fallback/colors-fuzzel.ini"
    install_fallback ".config/mako/config" "$fallback/mako-config"
    install_fallback ".config/gtk-3.0/gtk.css" "$fallback/colors-gtk.css"
    install_fallback ".config/gtk-4.0/gtk.css" "$fallback/colors-gtk.css"

    # Default GTK settings (theme, YAMIS icons, Adwaita cursor). Only created
    # when missing; an existing settings.ini or overlay link is preserved.
    install_fallback ".config/gtk-3.0/settings.ini" "$fallback/gtk-settings.ini" 0 0
    install_fallback ".config/gtk-4.0/settings.ini" "$fallback/gtk-settings.ini" 0 0

    # Bundled default wallpaper lives in its own wallmenu category.
    install_fallback "Pictures/wallpapers/default/default.png" "$ASSETS/wallpapers/default.png"

    if [ -n "$OVERLAY" ] && [ -d "$OVERLAY/assets/wallpapers" ]; then
        while IFS= read -r -d '' f; do
            local rel="${f#"$OVERLAY/assets/wallpapers"/}"
            install_fallback "Pictures/wallpapers/$rel" "$f"
        done < <(find "$OVERLAY/assets/wallpapers" -type f -print0)
    fi
}

sync_runtime_colors_from_cache() {
    local cache_dir="$1"
    local fallback="$ASSETS/fallback"
    local src dest fallback_file rel name

    for mapping in \
        "colors-waybar.css:.config/waybar/colors-waybar.css:colors-waybar.css" \
        "colors-fuzzel.ini:.config/fuzzel/colors-fuzzel.ini:colors-fuzzel.ini" \
        "mako:.config/mako/config:mako-config" \
        "colors-gtk.css:.config/gtk-3.0/gtk.css:colors-gtk.css" \
        "colors-gtk.css:.config/gtk-4.0/gtk.css:colors-gtk.css"; do
        IFS=':' read -r name rel fallback_file <<< "$mapping"
        src="$cache_dir/$name"
        dest="$HOME/$rel"
        fallback_file="$fallback/$fallback_file"
        [ -r "$src" ] || continue
        # Never overwrite a regular file that the user already had; only fill
        # in missing files or files that still contain our fallback palette.
        if [ ! -e "$dest" ] || [ -L "$dest" ] || cmp -s -- "$dest" "$fallback_file"; then
            ensure_parent_dirs "$rel"
            cp -f -- "$src" "$dest" 2>/dev/null || true
        fi
    done
}

seed_colors() {
    local wallpaper="$HOME/Pictures/wallpapers/default/default.png"
    local cache_dir="${XDG_CACHE_HOME:-$HOME/.cache}/wal"

    if [ "$NO_COLORS" = 1 ]; then
        act "[skip] pywal seed (--no-colors); fallback palette is installed"
        return 0
    fi

    if [ "$RECOLOR" = 0 ] && [ -s "$cache_dir/colors.json" ]; then
        if [ "$DRY_RUN" = 1 ]; then
            act "[keep] existing pywal palette in ${cache_dir#"$HOME"/} (use --recolor to regenerate)"
            return 0
        fi
        # Cache from an older install may lack the GTK template output: re-export
        # the existing palette through all templates without changing it.
        if { [ ! -e "$cache_dir/colors-gtk.css" ] || \
            cmp -s -- "$cache_dir/colors-gtk.css" "$ASSETS/fallback/colors-gtk.css"; } && \
            command -v wal >/dev/null 2>&1; then
            wal -n -R >/dev/null 2>&1 || true
        fi
        sync_runtime_colors_from_cache "$cache_dir"
        act "[keep] existing pywal palette in ${cache_dir#"$HOME"/} (use --recolor to regenerate)"
        return 0
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[color] would seed pywal palette from ~/Pictures/wallpapers/default/default.png"
        return 0
    fi

    if ! command -v wal >/dev/null 2>&1; then
        warn "pywal (wal) is not installed; fallback colors remain"
        return 0
    fi

    if [ ! -x "$HOME/.local/bin/setwall.sh" ]; then
        warn "~/.local/bin/setwall.sh is not executable; skipping pywal seed"
        return 0
    fi

    if MANGO_RICE_NO_WBG=1 "$HOME/.local/bin/setwall.sh" "$wallpaper" >/dev/null 2>&1; then
        act "[color] seeded pywal palette from default wallpaper"
    else
        warn "pywal seed failed; fallback colors remain (run setwall.sh manually later)"
    fi
}

# ---------------------------------------------------------------------------
# ~/.profile managed block
# ---------------------------------------------------------------------------

manage_profile() {
    local file="$HOME/.profile"
    local clean="$TMP_ROOT/profile.clean"
    local pre="$TMP_ROOT/profile.pre"
    local post="$TMP_ROOT/profile.post"
    local new="$TMP_ROOT/profile.new"
    local exec_line mode

    if [ -f "$file" ]; then
        awk -v s='# >>> mango-rice >>>' -v e='# <<< mango-rice <<<' '
            $0 == s { inside = 1; next }
            $0 == e { inside = 0; next }
            !inside { print }
        ' "$file" > "$clean"
    else
        : > "$clean"
    fi

    # Trim leading/trailing blank lines and collapse consecutive blanks so
    # rerunning the installer produces the exact same profile.
    awk '
        /^[[:space:]]*$/ {
            if (started && !blank) {
                pending = $0
                has_pending = 1
                blank = 1
            }
            next
        }
        {
            if (!started) started = 1
            if (has_pending) {
                print pending
                has_pending = 0
            }
            blank = 0
            print
        }
    ' "$clean" > "$clean.norm" && mv -- "$clean.norm" "$clean"

    # Insert before the first top-level `exec` (if any), otherwise append.
    exec_line="$(awk '/^exec([[:space:]]|$)/ { print NR; exit }' "$clean")"
    if [ -n "$exec_line" ]; then
        awk -v n="$exec_line" 'NR < n' "$clean" > "$pre.raw"
        awk -v n="$exec_line" 'NR >= n' "$clean" > "$post.raw"
    else
        cp -- "$clean" "$pre.raw"
        : > "$post.raw"
    fi

    # Strip blank lines at the insertion boundary, then re-add exactly one.
    awk '
        { lines[NR] = $0 }
        END {
            last = NR
            while (last > 0 && lines[last] ~ /^[[:space:]]*$/) last--
            for (i = 1; i <= last; i++) print lines[i]
        }
    ' "$pre.raw" > "$pre"
    awk 'NF { found = 1 } found { print }' "$post.raw" > "$post"

    {
        if [ -s "$pre" ]; then
            cat -- "$pre"
            printf '\n'
        fi

        cat <<'EOF'
# >>> mango-rice >>>
if [ -r "$HOME/.profile.d/rice.sh" ]; then
    . "$HOME/.profile.d/rice.sh"
fi
# <<< mango-rice <<<
EOF

        if [ -s "$post" ]; then
            printf '\n'
            cat -- "$post"
        fi
    } > "$new"

    if [ -f "$file" ] && [ ! -L "$file" ] && cmp -s -- "$new" "$file"; then
        n_skip=$((n_skip + 1))
        return 0
    fi

    if [ "$DRY_RUN" = 1 ]; then
        act "[profile] would manage the mango-rice block in ~/.profile"
        n_edit=$((n_edit + 1))
        return 0
    fi

    mode="644"
    if [ -f "$file" ] && [ ! -L "$file" ]; then
        mode="$(stat -c %a -- "$file" 2>/dev/null || echo 644)"
    fi
    if [ -e "$file" ] || [ -L "$file" ]; then
        backup_item ".profile"
    fi
    cp -- "$new" "$file"
    chmod "$mode" -- "$file"
    act "[profile] managed the mango-rice block in ~/.profile"
    n_edit=$((n_edit + 1))
}

refresh_caches() {
    if command -v fc-cache >/dev/null 2>&1 && [ -d "$HOME/.local/share/fonts" ]; then
        if [ "$DRY_RUN" = 1 ]; then
            act "[cache] would run fc-cache -f ~/.local/share/fonts"
        else
            fc-cache -f "$HOME/.local/share/fonts" >/dev/null 2>&1 || warn "fc-cache failed (fonts may need a rebuild)"
            act "[cache] refreshed font cache"
        fi
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && \
        [ -f "$HOME/.local/share/icons/YAMIS/index.theme" ]; then
        if [ "$DRY_RUN" = 1 ]; then
            act "[cache] would run gtk-update-icon-cache ~/.local/share/icons/YAMIS"
        else
            gtk-update-icon-cache -q -t -f "$HOME/.local/share/icons/YAMIS" >/dev/null 2>&1 || \
                warn "gtk-update-icon-cache failed (YAMIS icons still work)"
            act "[cache] refreshed YAMIS icon cache"
        fi
    fi
}

# ---------------------------------------------------------------------------
# Main
# ---------------------------------------------------------------------------

if [ "$DRY_RUN" = 1 ]; then
    log "mango-rice installer: DRY RUN (nothing will be changed)"
else
    BACKUP_ROOT="$HOME/.local/state/mango-rice/backups/$STAMP"
    log "mango-rice installer (profile: $PROFILE)"
fi

if [ -n "$OVERLAY" ]; then
    log "overlay: $OVERLAY"
fi

log "[1/6] Packages"
install_packages

log "[2/6] mango-ext"
install_mango_ext

log "[3/6] Runit services"
enable_services

log "[4/6] Dotfiles, icons and mango-shot"
install_dotfiles
install_icon_theme
install_mango_shot

log "[5/6] Runtime files and profile"
seed_fallback_files
if [ "$NO_AUTOSTART" = 1 ]; then
    act "[skip] ~/.profile autostart block (--no-autostart)"
else
    manage_profile
fi

log "[6/6] Palette and caches"
seed_colors
refresh_caches

if [ "$DRY_RUN" = 1 ]; then
    log "Dry run complete: no changes were made."
else
    log "Done."
    log "  links: $n_link | built: $n_build | icons: $n_icon | skipped: $n_skip | backups: $n_backup | copies: $n_copy | profile edits: $n_edit"
    if [ "$BACKUP_USED" = 1 ]; then
        log "  backup: $BACKUP_ROOT"
    fi
    if [ "$NO_AUTOSTART" = 1 ]; then
        log "  Autostart was skipped; start mango-ext manually or source ~/.profile.d/rice.sh on tty1."
    else
        log "  Boot into a TTY and log in as $(id -un) on tty1 to start mango-ext."
    fi
    log "  If NetworkManager is your network stack: ${SUDO:-doas/sudo} ln -s /etc/sv/NetworkManager /var/service/"
    log "  See README.md for keybindings, monitor rules and manual steps."
fi
