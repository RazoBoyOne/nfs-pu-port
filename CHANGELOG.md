# Changelog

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
