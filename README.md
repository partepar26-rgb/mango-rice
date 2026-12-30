# mango-rice

**English** | [Русский](README.ru.md)

A compact Mango desktop rice for **Void Linux**: `mango-ext`, Waybar, foot,
fuzzel, mako, pywal, btop, cava, fastfetch, Neovim and the `mygtktheme` GTK
theme (GTK 3/4, colored by pywal). The public repo contains only sanitized
configs, scripts and generated assets; personal overrides belong in a separate
private overlay.

## Preview

![mango-rice desktop preview](assets/preview.png)

## Install

Requirements: Void Linux (glibc, x86_64), a regular user, `xbps-install` and
`doas`/`sudo`; internet and `git` when building `mango-ext`.

```sh
git clone https://github.com/partepar26-rgb/mango-rice.git ~/mango-rice
cd ~/mango-rice

./install.sh --dry-run   # preview, no changes
./install.sh --yes       # install full profile, auto-confirm xbps
```

Reboot or re-login and sign in on **tty1**: `~/.profile` runs `mango-ext` via
`dbus-run-session`, falling back to stock `mango`. To prefer stock `mango`, add
`export MANGO_RICE_WM=mango` to `~/.profile` above the managed block, or replace
`~/.profile.d/rice.sh` through an overlay.

### Installer options

| Option | Description |
| --- | --- |
| `--profile minimal\|full` | Package set; `full` adds apps such as Firefox, btop, cava, Neovim. |
| `--overlay DIR` | Apply a private overlay on top of the public dotfiles. |
| `--skip-packages` | Do not run `xbps-install`. |
| `--skip-mango-ext` | Skip building `scenefx 0.4.1` and `mango-ext`; use stock `mango`. |
| `--no-autostart` | Do not add the tty1 block to `~/.profile` or link `rice.sh`. |
| `--no-colors` | Do not seed pywal during install; keep the fallback palette until `setwall.sh` runs. |
| `--recolor` | Regenerate the pywal palette from the default wallpaper even if one exists. |
| `--enable-services` | Enable the `dbus` and `elogind` runit services. |
| `--dry-run` | Show the plan without changing anything. |
| `-y`, `--yes` | Pass `-y` to `xbps-install`. |
| `-h`, `--help` | Show help. |

### What the installer does

- Installs `packages/void-base.txt`, plus `void-apps.txt` for `full`, build
  deps, and any `--overlay/packages/*.txt`.
- Builds `scenefx 0.4.1` and pinned `mango-ext 0.13` (with
  `patches/mango-ext.patch`) into `/usr/local`; stock `mangowc` stays intact.
- Symlinks files from `dotfiles/` individually into `$HOME`; existing files and
  symlinks are backed up to `~/.local/state/mango-rice/backups/<timestamp>/`.
- Adds a managed `# >>> mango-rice >>>` block to `~/.profile` sourcing
  `~/.profile.d/rice.sh`: `PATH`, optional NVIDIA variables, keyring, tty1
  autostart. Reruns are idempotent.
- Installs the default wallpaper and fallback palette (including
  `~/.config/gtk-3.0/gtk.css` and `~/.config/gtk-4.0/gtk.css`); seeds pywal,
  keeps an existing `~/.cache/wal/colors.json` unless `--recolor` is given, and
  updates `fc-cache`. Runtime color files in `~/.config` stay real files for
  pywal.
- Extracts the bundled **YAMIS** icon theme to
  `~/.local/share/icons/YAMIS` (an existing copy or overlay-provided theme is
  kept) and creates default GTK 3/4 `settings.ini` files selecting `YAMIS` and
  the `Adwaita` cursor when missing. Existing `settings.ini` files are never
  overwritten. `papirus-icon-theme` is part of the base set because YAMIS
  inherits `Papirus-Dark`.

## Keybindings

Default bindings live in `~/.config/mango-ext/config.conf`; stock `mango` uses
`~/.config/mango/config.conf` with small differences noted below.

### Apps and system

| Keys | Action |
| --- | --- |
| `Super+Return` | Launch `foot`. |
| `Alt+Space` | Launch `fuzzel`. |
| `Super+W` | Launch `firefox` (installed in the `full` profile). |
| `Super+S` | Wallpaper menu (`wallmenu.sh`). |
| `Alt+Z` / `Alt+Shift+Z` | Screenshot region / focused window. |
| `Super+R` | Reload compositor config. |
| `Super+Q` / `Super+M` | Close focused window / quit compositor. |
| Tap `Alt+Shift` | Switch keyboard layout (`us`/`ru`). |

### Windows, tags and monitors

| Keys | Action |
| --- | --- |
| `Alt+Arrows` | Focus window in direction. |
| `Super+Tab` | Next window in focus stack. |
| `Super+Shift+Arrows` | Swap/move focused window with neighbor. |
| `Alt+Tab` | Toggle overview (`mango-ext`; stock uses `togglejump`). |
| `Super+1..9` / `Alt+1..9` | View tag / move window to tag. |
| `Alt+Shift+Left/Right` | Focus monitor to the left/right. |
| `Super+Alt+Left/Right` | Move window to monitor left/right. |
| `Super+A` / `Super+F` / `Alt+Shift+F` | Floating / fullscreen / fake fullscreen. |
| `Super+Shift+I` | Restore minimized window (both; stock adds `Super+I` minimize and `Super+O` overlay). |
| `Super+Shift+X` / `Super+Shift+Z` / `Super+Shift+R` | Increase / decrease gaps / toggle gaps. |
| `Ctrl+Shift+Arrows` / `Ctrl+Alt+Arrows` | Move / resize floating window by 50 px. |

### Layouts and scroller

| Keys | Action |
| --- | --- |
| `Super+N` | Cycle layouts (`canvas`/`dwindle` in `mango-ext`; `scroller`/`dwindle` in stock). |
| `Super+E` / `Super+D` | Set scroller proportion to 1.0 / cycle proportion presets. |
| `Alt+Super+Ctrl+Arrows` | Move window inside/outside scroller stack. |
| `Alt+Shift+Return` | Toggle split direction in dwindle. |

### Canvas (`mango-ext` only)

| Keys | Action |
| --- | --- |
| `Super+P` | Toggle canvas overview. |
| `Super+O` | Toggle minimap. |
| `Super+Minus` / `Super+Equal` | Zoom out / zoom in. |
| `Super+U` or `Super+I` | Fit focused window to viewport. |
| `Super+C` | Center view on focused window. |

### Mouse and touchpad

| Input | Action |
| --- | --- |
| `Super+LMB` / `Super+RMB` | Move / resize window. |
| `Super+MMB` | Drag-pan canvas (`mango-ext`). |
| `Super+scroll up/down` | Previous / next tag. |
| 3-finger swipe | Focus window in swipe direction. |
| 4-finger swipe left / right | Next / previous tag. |
| 4-finger swipe up/down | Toggle overview (stock: enter/leave). |

## Private overlay

Keep personal files outside this repo and apply them with `--overlay`:

```sh
./install.sh --overlay ~/mango-overlay
```

```text
mango-overlay/
├── dotfiles/                       # same relative paths as dotfiles/; replaces public files
├── packages/extra.txt              # extra xbps packages, one per line
└── assets/wallpapers/personal/...  # copied to ~/Pictures/wallpapers/personal/...
```

The `mango-ext` `config.conf` ends with
`source-optional=~/.config/mango-ext/config.local.conf`, so monitor rules and
extra binds can live there:

```conf
monitorrule=name:^DP-1$,width:2560,height:1440,refresh:144, x:0,y:0,scale:1
```

Waybar configs (`config-ext.jsonc`, `style-ext.css`) can be overridden the same
way by placing files with matching paths in the overlay. Use `wlr-randr` to see
your output names, modes and positions.

## Wallpaper, colors and screenshots

- Default wallpaper: `~/Pictures/wallpapers/default/default.png`. Subfolders of
  `~/Pictures/wallpapers/` appear as categories in `Super+S`.
- `~/.local/bin/setwall.sh [image]` generates a pywal palette and updates
  Waybar, fuzzel, mako, `wbg`, `makoctl` and `pywalfox`. Without an argument it
  restores the last palette/wallpaper (`wal -n -R`) or uses the default image.
- `mygtktheme` gets its colors from `~/.config/gtk-3.0/gtk.css` and
  `~/.config/gtk-4.0/gtk.css`. These are real files generated by pywal from
  `~/.config/wal/templates/colors-gtk.css` and refreshed by `setwall.sh`; the
  static CSS in `~/.themes/mygtktheme` is the fallback used with `--no-colors`
  or before pywal runs. Restart open GTK apps after changing the wallpaper.
- `mango-ext` reads the optional `~/.cache/wal/colors-mango-ext.conf`; stock
  `mango` uses the static colors in its config. Templates live in
  `~/.config/wal/templates/`.
- `mango-shot` is compiled at install time from `~/.local/src/mango-shot.c`
  into `~/.local/bin/mango-shot`. It saves PNGs to `~/Pictures/Screenshots/`
  (override with `MANGO_SHOT_DIR`) and copies them via `wl-copy`. It
  auto-detects `mango-ext` or stock `mango`; force it with
  `MANGO_SHOT_BACKEND=mango|ext`. The region overlay spans all monitors
  (`Esc` or right-click cancels); `MANGO_SHOT_GRIM` overrides `grim`. Errors
  go to `notify-send` and `$XDG_RUNTIME_DIR/mango-shot.log`.

## Build mango-ext

Pinned `mango-ext 0.13` needs `scenefx-0.4` and `wlroots-0.19`. Void packages
`scenefx 0.5` (wlroots-0.20), so `build/mango-ext.sh` builds upstream
`scenefx 0.4.1` into the same prefix; versioned libraries let stock `mangowc`
and `mango-ext` coexist.

- Default prefix: `/usr/local`; override with `MANGO_EXT_PREFIX`.
- Sources are cached in `~/.cache/mango-rice/build/`.
- Build flags: `-Dxwayland=disabled` (uses `xwayland-satellite`), `--libdir=lib`,
  `--buildtype=release`; the local patch fixes pointer coordinates in canvas
  mode for fullscreen/maximized windows.
- Preview only: `./build/mango-ext.sh --dry-run`.

If the build fails or is not needed, use `./install.sh --skip-mango-ext` and
stock `mango` (autostart falls back to it automatically).

`mango-shot` is built separately by `build/mango-shot.sh` into
`~/.local/bin/mango-shot`; it needs `packages/mango-shot-deps.txt`
(`base-devel`, `pkg-config`, `gtk+3-devel`, `pango-devel`).
`./build/mango-shot.sh --dry-run` previews the compile.

## Troubleshooting and rollback

- **Build issues:** install `packages/build-deps.txt` and rerun
  `./build/mango-ext.sh`; otherwise use `--skip-mango-ext`.
- **Screenshots:** check `wlr-randr --json`, `grim`, `wl-copy`; rebuild the
  helper with `./build/mango-shot.sh` and read
  `$XDG_RUNTIME_DIR/mango-shot.log`.
- **Notifications:** ensure `mako` is installed; it activates over D-Bus, or run
  `mako` manually / `makoctl reload`.
- **GTK colors not updating:** make sure `~/.config/gtk-3.0/gtk.css` and
  `~/.config/gtk-4.0/gtk.css` are real files (not symlinks created by
  nwg-look's “export GTK4 symlinks” option), then run
  `~/.local/bin/setwall.sh` and restart the app.
- **Moved the repo:** rerun `./install.sh` from the new location to refresh
  symlinks (old ones are backed up).
- **NetworkManager (optional):** `doas ln -s /etc/sv/NetworkManager /var/service/`.
- **Rollback:** remove symlinks pointing into `mango-rice`, restore files from
  `~/.local/state/mango-rice/backups/<timestamp>/`, delete the managed block
  from `~/.profile`, and optionally remove the `/usr/local` `mango-ext` build.

## Repository layout

`dotfiles/` configs, scripts and C sources · `assets/` preview image, default
wallpaper, fallback palette, GTK fallback settings and YAMIS icon archive ·
`packages/` Void package lists · `build/` and `patches/` build scripts
(mango-ext, mango-shot) and patches · `system/` runit helper ·
`dotfiles/.themes/mygtktheme/` GTK theme · `dotfiles/.local/share/fonts/go-mono/`
Go Mono (BSD-3, license included).

## License

MIT unless noted otherwise — see [LICENSE](LICENSE) and
[NOTICE.md](NOTICE.md) for third-party components. Provided “as is”, without
warranty.
