# mygtktheme

A dark GTK 3 / GTK 4 theme with square controls. Its structure is based on the
Tre Cime palette (bundled in `gtk-3.0/gtk.css` and `gtk-4.0/gtk.css` as the
static fallback); at runtime the named colors are overridden by pywal through
`~/.config/gtk-3.0/gtk.css` and `~/.config/gtk-4.0/gtk.css`.

- `index.theme` - theme metadata.
- `gtk-3.0/gtk.css` - GTK 3 styling (includes compact list rows for apps such as nwg-look).
- `gtk-4.0/gtk.css` - GTK 4 / libadwaita styling.

`install.sh` links this folder as `~/.themes/mygtktheme`, installs the fallback
`colors-gtk.css` into `~/.config/gtk-{3,4}.0/gtk.css`, and links the pywal
template `~/.config/wal/templates/colors-gtk.css`. `setwall.sh` copies the
generated `~/.cache/wal/colors-gtk.css` into both GTK config paths on every
wallpaper/palette change. The Mango configs activate the theme with
`env=GTK_THEME,mygtktheme`. It can also be picked in
[nwg-look](https://github.com/nwg-piotr/nwg-look); keep
`~/.config/gtk-{3,4}.0/gtk.css` as regular files (not nwg-look's GTK4 symlink)
so the pywal palette keeps working. See `README.txt` for the palette and manual
installation.
