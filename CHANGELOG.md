# Changelog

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
