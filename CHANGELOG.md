# Changelog

## v1.1.1 (unreleased)

- Fixed: on macOS 15 and older on Apple Silicon the build stopped at patch extraction with "guest memory could
  not be mapped at 0x600000000000". The system memory allocator uses that address there; the game's memory now
  starts at 0x500000000000. Thanks to the reporter of issue #2, who found the same fix.
- Исправлено: на macOS 15 и старше на Apple Silicon сборка останавливалась на распаковке патча с ошибкой
  «guest memory could not be mapped at 0x600000000000». Там этот адрес занимает системный распределитель памяти;
  память игры теперь начинается с 0x500000000000. Спасибо автору issue #2, он нашёл то же исправление.

## v1.1.0 (2026-12-05)

### NFS Porsche Builder

The port now comes as a **builder**: a small Mac app that makes `NFS Porsche.app` from your own copy of the game.
Releases no longer carry game files.

- Reads the original CD directly (in a USB drive), an image of it (`.iso`, `.bin/.cue`, `.mdf/.mds`, `.img`)
  or a game folder installed on a PC. No Windows and no installer are needed.
- Works with any copy in any language: it installs Verok's community patch 1.06 into a copy, so every copy
  gets the same game code. Neither `Porsche.exe` nor Ghidra is needed any more.
- Game language: English, German, French, Italian, Spanish or Swedish (menus and texts).
- Progress in percent with the time left, a timed log in Details, Cancel.
- Choose where the game is installed; build files are deleted when done (optional).
- Checks GitHub for a newer version.
- Needs only Apple's Command Line Tools (macOS offers to install them): no Homebrew, no CMake.

### Fixed

- The glow around a car's lights shook slightly in the menus (since 1.0.5).

<details>
<summary>Версия на русском</summary>

### NFS Porsche Builder

Порт теперь распространяется как **сборщик**: небольшое приложение для Mac, которое делает `NFS Porsche.app` из
вашей собственной копии игры. В релизах больше нет файлов игры.

- Читает оригинальный диск напрямую (в USB-приводе), его образ (`.iso`, `.bin/.cue`, `.mdf/.mds`, `.img`) или
  папку игры, установленной на ПК. Не нужны ни Windows, ни установщик.
- Работает с любой копией на любом языке: ставит в копию общественный патч 1.06 от Verok, поэтому код игры у всех
  одинаковый. `Porsche.exe` и Ghidra больше не нужны.
- Язык игры: английский, немецкий, французский, итальянский, испанский или шведский (меню и тексты).
- Прогресс в процентах с оставшимся временем, журнал со временем в «Details», отмена сборки.
- Можно выбрать, куда установить игру; файлы сборки удаляются после неё (по желанию).
- Проверяет на GitHub, не вышла ли новая версия.
- Нужны только Command Line Tools от Apple (macOS сама предложит их установить): без Homebrew и CMake.

### Исправлено

- Свечение вокруг фар и фонарей машины слегка дрожало в меню (с 1.0.5).

</details>

## v1.0.5 (2026-12-03)

### The port now renders with Metal

Since 1.0.4 the game is drawn through **Metal**, Apple's own graphics API, instead of OpenGL, which Apple
deprecated years ago. Metal is the only supported renderer; the OpenGL backend stays in the code for debugging
and comparison only (`NFS_RENDERER=gl`).

### Fixed

- Thin dark lines across 2D menu images (track map, movie windows) and a seam in the middle of menu panels.

<details>
<summary>Версия на русском</summary>

### Порт переехал на Metal

Начиная с 1.0.4 игра рисуется через **Metal**, собственный графический API Apple, а не через OpenGL, который
Apple давно объявила устаревшим. Поддерживается только Metal; OpenGL остался в коде лишь для отладки и
сравнения (`NFS_RENDERER=gl`).

### Исправлено

- Тонкие тёмные линии на 2D-картинках меню (карта трассы, окна с роликами) и шов посередине панелей меню.

</details>

## v1.0.4 (2026-12-03)

### Fixed

- The app now runs on **macOS 13 and newer**; before, it required macOS 27 (macOS refused to open it, error -10825). Needs testing on older macOS versions.
- A hang at the start of a race on an M1 MacBook Air (1.0.1).
- Settings in `nfs5.ini` were ignored (the game looked for `Porsche.ini`).
- Low frame rate in the menus on 120 Hz displays (1.0.3).

### Changed

- **Rendering moved from OpenGL to Metal**; OpenGL is kept for debugging only.
- Menus load much faster: the first menu ~0.3 s instead of ~2.3 s, changing cars ~0.07 s instead of up to ~0.6 s.
- When the game hangs, it writes `~/Library/Logs/nfspu-hang.txt` for bug reports; error messages no longer hide behind the game window.
- Settings and `fe_out.txt` are kept in the user folder, so the app also works from a read-only location.

<details>
<summary>Версия на русском</summary>

### Исправлено

- Приложение работает на **macOS 13 и новее**; раньше требовалась macOS 27 (система не открывала его, ошибка -10825). Нужна проверка на старых версиях macOS.
- Зависание в начале гонки на MacBook Air M1 (1.0.1).
- Настройки из `nfs5.ini` игнорировались (игра искала `Porsche.ini`).
- Низкий FPS в меню на экранах 120 Гц (1.0.3).

### Изменено

- **Рендер переехал с OpenGL на Metal**; OpenGL остался только для отладки.
- Меню загружаются намного быстрее: первое меню ~0,3 с вместо ~2,3 с, смена машины ~0,07 с вместо до ~0,6 с.
- При зависании игра пишет `~/Library/Logs/nfspu-hang.txt` для отчёта; окна ошибок больше не прячутся за игрой.
- Настройки и `fe_out.txt` хранятся в папке пользователя: приложение работает и из папки только для чтения.

</details>

## v1.0 (2026-12-01)

### Fixed

- Keyboard input for player names and prices.
- Keyboard remapping in the Controls menu.
- The brightness setting in the graphics menu.
- A race condition in menu videos that could cause the menu to freeze.
- The 60 FPS cap now works in every race and can be toggled with `Cmd+L`.
- Two floating-point edge cases.

### Stability and performance

- Preserved x86 memory ordering in the multithreaded code for files, audio, and videos.
- Improved the performance of the recompiled game code.

### Known issue

- One player reported a black screen in Quick Race before their first Evolution race. The issue has yet to be reproduced.

<details>
<summary>Версия на русском</summary>

### Исправлено

- Ввод имени игрока и цен с клавиатуры.
- Переназначение клавиш в настройках управления.
- Настройка яркости в меню графики.
- Гонка потоков при воспроизведении роликов, из-за которой могло зависнуть меню.
- Ограничение 60 FPS работает в каждой гонке и переключается по `Cmd+L`.
- Две ошибки в вычислениях с плавающей точкой.

### Стабильность и скорость

- Сохранён порядок операций с памятью x86 в многопоточном коде работы с файлами, звуком и роликами.
- Ускорен перекомпилированный игровой код.

### Известная проблема

- Один игрок сообщил о чёрном экране в быстрой гонке до первой гонки в режиме Evolution. Воспроизвести проблему пока не удалось.

</details>
