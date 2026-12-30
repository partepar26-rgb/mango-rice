mygtktheme
==========
GTK 3 / GTK 4 dark theme with square controls. Colors come from pywal via
~/.config/gtk-3.0/gtk.css and ~/.config/gtk-4.0/gtk.css (generated from
~/.config/wal/templates/colors-gtk.css); setwall.sh refreshes them when the
wallpaper changes.

Static fallback palette (Tre Cime):
background #14171D
surface    #1C2027
surface2   #2A2F38
text       #D2D3CE
subtext    #9C9E9E
accent     #8A9FAD
accent2    #8A9FAD
border     #596070
red        #AB8E89
green      #84916A
yellow     #B0A883

install.sh links this folder into ~/.themes/mygtktheme, which is what the
Mango configs use via GTK_THEME=mygtktheme. To install manually for nwg-look
(from the repo root):

    cp -r mygtktheme ~/.themes/
    cp assets/fallback/colors-gtk.css ~/.config/gtk-3.0/gtk.css
    cp assets/fallback/colors-gtk.css ~/.config/gtk-4.0/gtk.css
    cp dotfiles/.config/wal/templates/colors-gtk.css ~/.config/wal/templates/
    ~/.local/bin/setwall.sh
