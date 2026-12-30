# Third-party notices / Уведомления о сторонних компонентах

Проект `mango-rice` распространяется под лицензией MIT (см. `LICENSE`).
Ниже перечислены сторонние компоненты, которые находятся в репозитории или
загружаются во время установки.

## В репозитории

- **Go Mono fonts** (`dotfiles/.local/share/fonts/go-mono/Go-Mono*.ttf`) —
  Copyright 2009 The Go Authors. Распространяются по лицензии BSD-3-Clause;
  полный текст лежит в `dotfiles/.local/share/fonts/go-mono/LICENSE`.
- **cava shaders** (`dotfiles/.config/cava/shaders/`) — стандартные шейдеры
  cava (MIT, проект cava) и шейдеры `orion_*.frag` —
  Copyright 2026 rezky_nightky, MIT (указано в заголовках файлов).
- **pywal templates** (`dotfiles/.config/wal/templates/`) — шаблоны для
  генерации цветов pywal; pywal распространяется под MIT.
- **mygtktheme** (`dotfiles/.themes/mygtktheme/`) — тема GTK, входящая в
  состав этого набора конфигов; цвета берутся из палитры pywal, статическая
  палитра Tre Cime — запасная; лицензия MIT.
- **YAMIS** (`assets/icons/YAMIS.tar.gz`) — монохромная тема иконок
  yet-another-monochrome-icon-set от Dirn, upstream
  `googIyEYES/YAMIS` @ `24c02f6bb7bcd356e49df22f6942b078b66700fd`;
  лицензия GPL-3.0 (`YAMIS/LICENSE` и `YAMIS/Authors` внутри архива). Архив
  распространяется без изменений; `install.sh` распаковывает его в
  `~/.local/share/icons/YAMIS`.
- **Остальные конфиги, скрипты и обои по умолчанию** — часть `mango-rice`;
  лицензия MIT. Обои `assets/wallpapers/default.png` сгенерированы специально
  для этого репозитория.

## Загружается во время сборки (не входит в репозиторий)

- **mango-ext** — форк Mango от `themg95/mango-ext`; загружается с закреплённого
  коммита при запуске `build/mango-ext.sh`. Лицензии upstream (mango, dwl, dwm,
  sway, tinywl, wlroots) находятся в его репозитории.
- **scenefx 0.4.1** — `wlrfx/scenefx`, лицензия MIT; собирается из исходников,
  так как упакованная в Void версия 0.5 несовместима с закреплённым коммитом
  mango-ext.

## Что намеренно не включено

- Курсор **Remus-Black** (CC BY-NC-ND, автор Moyash) — не распространяется в
  этом репозитории; в конфигах используется `Adwaita`.
- Личные обои, скриншоты, приватные скрипты, оверлей с персональными данными,
  готовые бинарники и шрифты без явной лицензии.
