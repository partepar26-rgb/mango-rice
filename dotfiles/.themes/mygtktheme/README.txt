mygtktheme
==========
GTK 3 / GTK 4 dark theme (Tre Cime palette).

Palette:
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

install.sh links this folder to ~/.themes/mygtktheme, which is what the
Mango configs use via GTK_THEME=mygtktheme. To install manually for nwg-look:

    mkdir -p ~/.themes
    cp -r mygtktheme ~/.themes/
