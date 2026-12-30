# mango-rice

[English](README.md) | **Русский**

Компактный набор конфигов для рабочего стола на **Void Linux**: `mango-ext`,
Waybar, foot, fuzzel, mako, pywal, btop, cava, fastfetch, Neovim и GTK-тема
`mygtktheme` (GTK 3/4 с цветами pywal). В публичном репозитории только
обезличенные конфиги, скрипты и
сгенерированные ассеты; личные настройки выносятся в отдельный приватный
оверлей.

## Превью

![Превью рабочего стола mango-rice](assets/preview.png)

## Установка

Требования: Void Linux (glibc, x86_64), обычный пользователь, `xbps-install` и
`doas`/`sudo`; интернет и `git` для сборки `mango-ext`.

```sh
git clone https://github.com/partepar26-rgb/mango-rice.git ~/mango-rice
cd ~/mango-rice

./install.sh --dry-run   # посмотреть план, ничего не меняя
./install.sh --yes       # полный профиль, автоответ «да» для xbps
```

После установки перезагрузитесь или перезайдите и войдите в систему на
**tty1**: блок в `~/.profile` запустит `mango-ext` через `dbus-run-session`, а
если его нет — стоковый `mango`. Чтобы использовать стоковый `mango`, добавьте
`export MANGO_RICE_WM=mango` в `~/.profile` выше управляемого блока или
замените `~/.profile.d/rice.sh` через оверлей.

### Ключи install.sh

| Ключ | Описание |
| --- | --- |
| `--profile minimal\|full` | Набор пакетов; `full` добавляет Firefox, btop, cava, Neovim и др. |
| `--overlay DIR` | Наложить приватный оверлей поверх публичных конфигов. |
| `--skip-packages` | Не запускать `xbps-install`. |
| `--skip-mango-ext` | Не собирать `scenefx 0.4.1` и `mango-ext`; использовать стоковый `mango`. |
| `--no-autostart` | Не добавлять блок автозапуска в `~/.profile` и не линковать `rice.sh`. |
| `--no-colors` | Не запускать pywal при установке; оставить запасную палитру до запуска `setwall.sh`. |
| `--recolor` | Перегенерировать палитру из обоев по умолчанию, даже если она уже есть. |
| `--enable-services` | Включить сервисы runit `dbus` и `elogind`. |
| `--dry-run` | Показать действия без изменений. |
| `-y`, `--yes` | Передать `-y` в `xbps-install`. |
| `-h`, `--help` | Показать справку. |

### Что делает установщик

- Ставит `packages/void-base.txt`, для `full` — `void-apps.txt`, зависимости
  сборки и пакеты из `--overlay/packages/*.txt`.
- Собирает `scenefx 0.4.1` и закреплённый `mango-ext 0.13` с
  `patches/mango-ext.patch` в `/usr/local`; стоковый `mangowc` не трогается.
- Линкует файлы из `dotfiles/` по одному в `$HOME`; существующие файлы и
  симлинки сохраняются в `~/.local/state/mango-rice/backups/<timestamp>/`.
- Добавляет в `~/.profile` управляемый блок `# >>> mango-rice >>>`, который
  подключает `~/.profile.d/rice.sh`: `PATH`, опциональные переменные NVIDIA,
  keyring, автозапуск на tty1. Повторный запуск идемпотентен.
- Раскладывает обои по умолчанию и запасную палитру (включая
  `~/.config/gtk-3.0/gtk.css` и `~/.config/gtk-4.0/gtk.css`), генерирует pywal
  (если `~/.cache/wal/colors.json` уже есть, сохраняет его без `--recolor`) и
  обновляет `fc-cache`. Runtime-файлы цветов в `~/.config` остаются обычными
  файлами для pywal.
- Распаковывает встроенную тему иконок **YAMIS** в
  `~/.local/share/icons/YAMIS` (уже установленная копия или тема из оверлея не
  перезаписываются) и при отсутствии создаёт стандартные `settings.ini` для
  GTK 3/4 с иконками `YAMIS` и курсором `Adwaita`. Существующие
  `settings.ini` не перезаписываются. Пакет `papirus-icon-theme` входит в
  базовый набор, потому что YAMIS наследует `Papirus-Dark`.

## Клавиши

Основные бинды — в `~/.config/mango-ext/config.conf`; у стокового `mango` свой
файл `~/.config/mango/config.conf` с небольшими отличиями (указаны ниже).

### Приложения и система

| Клавиши | Действие |
| --- | --- |
| `Super+Return` | Запустить `foot`. |
| `Alt+Space` | Запустить `fuzzel`. |
| `Super+W` | Запустить `firefox` (ставится в профиле `full`). |
| `Super+S` | Меню обоев (`wallmenu.sh`). |
| `Alt+Z` / `Alt+Shift+Z` | Скриншот области / активного окна. |
| `Super+R` | Перечитать конфиг композитора. |
| `Super+Q` / `Super+M` | Закрыть активное окно / выйти из композитора. |
| Тап `Alt+Shift` | Переключить раскладку клавиатуры (`us`/`ru`). |

### Окна, теги и мониторы

| Клавиши | Действие |
| --- | --- |
| `Alt+стрелки` | Фокус на окно в направлении. |
| `Super+Tab` | Следующее окно в focus stack. |
| `Super+Shift+стрелки` | Поменять/переместить активное окно с соседним. |
| `Alt+Tab` | Обзор (`mango-ext`; в стоковом — `togglejump`). |
| `Super+1..9` / `Alt+1..9` | Переключить тег / перенести окно на тег. |
| `Alt+Shift+Left/Right` | Фокус на монитор слева/справа. |
| `Super+Alt+Left/Right` | Перенести окно на монитор слева/справа. |
| `Super+A` / `Super+F` / `Alt+Shift+F` | Плавающее / полный экран / fake fullscreen. |
| `Super+Shift+I` | Восстановить свёрнутое окно (в обоих; в стоковом также `Super+I` свернуть и `Super+O` overlay). |
| `Super+Shift+X` / `Super+Shift+Z` / `Super+Shift+R` | Увеличить / уменьшить отступы / переключить отступы. |
| `Ctrl+Shift+стрелки` / `Ctrl+Alt+стрелки` | Двигать / менять размер плавающего окна на 50 px. |

### Layout'ы и scroller

| Клавиши | Действие |
| --- | --- |
| `Super+N` | Переключить layout (`canvas`/`dwindle` в `mango-ext`; `scroller`/`dwindle` в стоковом). |
| `Super+E` / `Super+D` | Задать proportion scroller 1.0 / перебрать пресеты proportion. |
| `Alt+Super+Ctrl+стрелки` | Двигать окно внутри/наружу scroller stack. |
| `Alt+Shift+Return` | Переключить направление split в dwindle. |

### Canvas (только `mango-ext`)

| Клавиши | Действие |
| --- | --- |
| `Super+P` | Переключить обзор canvas. |
| `Super+O` | Переключить мини-карту. |
| `Super+Minus` / `Super+Equal` | Уменьшить / увеличить масштаб. |
| `Super+U` или `Super+I` | Вписать активное окно в viewport. |
| `Super+C` | Отцентрировать вид на активном окне. |

### Мышь и тачпад

| Ввод | Действие |
| --- | --- |
| `Super+ЛКМ` / `Super+ПКМ` | Двигать / менять размер окна. |
| `Super+СКМ` | Панорамирование canvas (`mango-ext`). |
| `Super+колесо вверх/вниз` | Предыдущий / следующий тег. |
| Свайп 3 пальцами | Фокус на окно в направлении свайпа. |
| Свайп 4 пальцами влево / вправо | Следующий / предыдущий тег. |
| Свайп 4 пальцами вверх/вниз | Переключить обзор (в стоковом — вход/выход). |

## Приватный оверлей

Личные файлы храните вне этого репозитория и подключайте через `--overlay`:

```sh
./install.sh --overlay ~/mango-overlay
```

```text
mango-overlay/
├── dotfiles/                       # те же относительные пути, что в dotfiles/; заменяют публичные файлы
├── packages/extra.txt              # дополнительные пакеты xbps, по одному в строке
└── assets/wallpapers/personal/...  # копируются в ~/Pictures/wallpapers/personal/...
```

`config.conf` для `mango-ext` в конце подключает
`source-optional=~/.config/mango-ext/config.local.conf`, поэтому правила
мониторов и дополнительные бинды можно положить туда:

```conf
monitorrule=name:^DP-1$,width:2560,height:1440,refresh:144,x:0,y:0,scale:1
```

Конфиги Waybar (`config-ext.jsonc`, `style-ext.css`) заменяются так же —
файлами с теми же путями в оверлее. Имена выходов, режимы и позиции мониторов
показывает `wlr-randr`.

## Обои, цвета и скриншоты

- Обои по умолчанию: `~/Pictures/wallpapers/default/default.png`. Подпапки
  `~/Pictures/wallpapers/` становятся категориями в меню `Super+S`.
- `~/.local/bin/setwall.sh [изображение]` генерирует палитру pywal и обновляет
  Waybar, fuzzel, mako, `wbg`, `makoctl` и `pywalfox`. Без аргумента
  восстанавливает последнюю палитру/обои (`wal -n -R`) или берёт обои по
  умолчанию.
- GTK-тема `mygtktheme` берёт цвета из `~/.config/gtk-3.0/gtk.css` и
  `~/.config/gtk-4.0/gtk.css`. Это обычные файлы, которые pywal генерирует из
  шаблона `~/.config/wal/templates/colors-gtk.css`; `setwall.sh` обновляет их
  вместе с остальными цветами. Статический CSS в `~/.themes/mygtktheme` —
  запасной вариант для `--no-colors` и до первого запуска pywal. После смены
  обоев перезапустите открытые GTK-приложения.
- `mango-ext` подключает `~/.cache/wal/colors-mango-ext.conf`, если он есть;
  стоковый `mango` использует статические цвета. Шаблоны лежат в
  `~/.config/wal/templates/`.
- `mango-shot` собирается при установке из `~/.local/src/mango-shot.c` в
  `~/.local/bin/mango-shot`. Он сохраняет PNG в `~/Pictures/Screenshots/`
  (переопределяется `MANGO_SHOT_DIR`) и копирует в буфер через `wl-copy`.
  Бэкенд `mango-ext` или стокового `mango` определяется автоматически;
  форсируется через `MANGO_SHOT_BACKEND=mango|ext`. Оверлей выделения
  охватывает все мониторы (`Esc` или правая кнопка — отмена);
  `MANGO_SHOT_GRIM` переопределяет `grim`. Ошибки — в `notify-send` и
  `$XDG_RUNTIME_DIR/mango-shot.log`.

## Сборка mango-ext

Закреплённому `mango-ext 0.13` нужны `scenefx-0.4` и `wlroots-0.19`. В Void
упакован `scenefx 0.5` (wlroots-0.20), поэтому `build/mango-ext.sh` отдельно
собирает `scenefx 0.4.1` из upstream в тот же префикс; версионированные
библиотеки позволяют стоковому `mangowc` и `mango-ext` сосуществовать.

- Префикс по умолчанию: `/usr/local`; меняется через `MANGO_EXT_PREFIX`.
- Исходники кэшируются в `~/.cache/mango-rice/build/`.
- Флаги: `-Dxwayland=disabled` (используется `xwayland-satellite`),
  `--libdir=lib`, `--buildtype=release`; локальный патч чинит координаты
  указателя в canvas для полноэкранных и развёрнутых окон.
- Только план: `./build/mango-ext.sh --dry-run`.

Если сборка не нужна или не удалась, запустите `./install.sh --skip-mango-ext`
— будет использоваться стоковый `mango` (автозапуск выберет его сам).

`mango-shot` отдельно собирается `build/mango-shot.sh` в
`~/.local/bin/mango-shot`; нужны пакеты из `packages/mango-shot-deps.txt`
(`base-devel`, `pkg-config`, `gtk+3-devel`, `pango-devel`).
`./build/mango-shot.sh --dry-run` покажет план сборки.

## Проблемы и откат

- **Сборка:** установите пакеты из `packages/build-deps.txt` и повторите
  `./build/mango-ext.sh`; либо используйте `--skip-mango-ext`.
- **Скриншоты:** проверьте `wlr-randr --json`, `grim`, `wl-copy`; пересоберите
  помощник через `./build/mango-shot.sh` и смотрите
  `$XDG_RUNTIME_DIR/mango-shot.log`.
- **Уведомления:** убедитесь, что установлен `mako`; он активируется по D-Bus,
  либо запустите `mako` вручную / `makoctl reload`.
- **Не обновляются цвета GTK:** убедитесь, что `~/.config/gtk-3.0/gtk.css` и
  `~/.config/gtk-4.0/gtk.css` — обычные файлы (а не симлинки, которые создаёт
  nwg-look при «export GTK4 symlinks»), затем запустите
  `~/.local/bin/setwall.sh` и перезапустите приложение.
- **Перенесли репозиторий:** перезапустите `./install.sh` из нового места,
  чтобы обновить симлинки (старые уйдут в бэкап).
- **NetworkManager (опционально):** `doas ln -s /etc/sv/NetworkManager /var/service/`.
- **Откат:** удалите симлинки, ведущие в `mango-rice`, восстановите файлы из
  `~/.local/state/mango-rice/backups/<timestamp>/`, удалите управляемый блок из
  `~/.profile` и при необходимости собранный `mango-ext` из `/usr/local`.

## Структура

`dotfiles/` — конфиги, скрипты и исходники на C · `assets/` — превью, обои по
умолчанию, запасная палитра, запасные настройки GTK и архив иконок YAMIS ·
`packages/` — списки пакетов Void · `build/` и `patches/` — скрипты сборки
(mango-ext, mango-shot) и патчи · `system/` — помощник для runit ·
`dotfiles/.themes/mygtktheme/` — GTK-тема · `dotfiles/.local/share/fonts/go-mono/`
— шрифт Go Mono (BSD-3, лицензия рядом).

## Лицензия

MIT, если не указано иное — см. [LICENSE](LICENSE) и
[NOTICE.md](NOTICE.md) для сторонних компонентов. Предоставляется «как есть»,
без гарантий.
