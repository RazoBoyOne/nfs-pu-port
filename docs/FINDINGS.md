# Результаты анализа (2026-11-27)

## Исполняемые файлы

| Файл | Дата сборки | Что это |
|---|---|---|
| `Porsche.exe` | 2000-03-13 | Оригинальный exe EA (MSVC 6). **Есть таблица релокаций (56 733 записи)**, защиты SafeDisc в коде нет (секции не зашифрованы). |
| `nfs5.exe` | 2019-06-21 | Пересобранный фанатами exe из «Modern Patch» (+ `nfs5.dll`). Код целиком сдвинут, релокации удалены. |

**Решение:** основа порта — `Porsche.exe`. Релокации точно показывают, какие
значения являются адресами, а какие числами. Для статической перекомпиляции
это сильно упрощает работу и почти исключает ошибки в указателях. Улучшения
фанатских патчей при желании можно потом добавить в C-код.

## Размер кода

- `.text` 1,7 МБ + `PACODE` 7 КБ; `.data` около 1 МБ (в файле 112 КБ, остальное BSS)
- Рекурсивный обход нашёл **около 6 700 функций и 412 000 инструкций**
- x87 FPU: около 28 000 инструкций (вся физика и математика)
- MMX/3DNow!/SSE есть только в нескольких изолированных местах
  (0x56e000, 0x58b000, 0x59a000–0x59d000, PACODE): это альтернативные быстрые
  пути под конкретный CPU. Если эмулированный CPUID сообщит «нет MMX/SSE»,
  игра пойдёт по обычной x87-ветке.
- Косвенных вызовов около 4 000 (vtable/колбэки), косвенных переходов 231
  (switch-таблицы, их видно по релокациям)

## Зависимости от Windows (что нужно заменить)

- **Рендер — EA THRASH.** Игра сама грузит драйвер-DLL (`Drivers/*/…z.dll`)
  через LoadLibrary и вызывает 41 функцию `_THRASH_*` (draw tri/strip/fan/mesh,
  talloc/tupdate текстур, setstate, pageflip…). Это готовая граница
  абстракции: пишем свой THRASH-драйвер на Metal, а игровой рендер не трогаем.
  Фанатский `opengl3z.dll` (≈36 КБ кода) служит справочником.
- DirectDraw: `DirectDrawCreate/Enumerate` (видимо, для перечисления режимов и меню)
- DirectInput (`DirectInputCreateA`) и WinMM joystick → SDL3 (клавиатура, геймпад, руль)
- DirectSound (ординалы 1 и 6) → SDL3 audio / CoreAudio
- WinSock (27 функций): сетевая игра → BSD sockets (почти один в один)
- KERNEL32 (132), USER32 (48), ADVAPI32 (реестр → ini-файл), VERSION, SHELL32
- `mrbupd.dll` (автообновлятор) → заглушки

## Форматы данных

- `.viv` — архивы `BIGF` (известный формат EA)
- `.fsh` — текстуры EA (554 файла), `.crp` — модели и трассы, `.tpg`, `.clr`
- Всего 1 680 файлов, 535 МБ
- `.viv` бывает двух видов: `BIGF` (большие) и `C0FB` (компактный, в
  `Track/Data/tr*a.viv`). `tools/viv.py` читает оба; все 55 архивов
  разбираются без ошибок.

## Карта кода (этап 1, шаг 1) — `recomp/discover.py`

Итог по `Porsche.exe`:
- **8 412 точек входа**, 530 697 инструкций, 170 таблиц `switch` (1 415 вариантов)
- Декодировано 93,5% байт секций кода. Остальное разобрано вручную:
  выравнивание и заполнители (≈57 КБ), таблицы данных внутри `.text`
  (≈48 КБ, со структурами и указателями на `.rdata`), байтовые
  индексы `switch` и несколько килобайт мёртвого кода.
- Все 5 774 функции Ghidra вошли в список; функций, найденных Ghidra и
  потерянных нами, нет.

Как исключены ошибки:
- **Главный инвариант:** каждая из 44 487 релокаций в секции кода либо
  попадает ровно в поле адреса (disp/imm) декодированной команды, либо
  является элементом таблицы переходов, либо лежит в таблице данных вне
  кода. Релокаций, которые попали бы внутрь команды мимо её поля адреса,
  **0**: нигде данные не приняты за код.
- Нестандартные таблицы переходов есть только в двух копиях CRT
  `memcpy/memmove` (индексы 1..3 и −4..−1). Они проверены вручную, а скрипт
  печатает их при каждом запуске.
- Все 208 отклонённых кандидатов проверены: это указатели на таблицы
  данных в `.text` (начала jump-таблиц, байтовые индексы, массивы структур).
- Порядок доверия: точка входа и прямые вызовы → функции Ghidra →
  указатели из релокаций → изолированный мёртвый код. Кандидат
  принимается, только если вся достижимая из него область декодируется
  без ошибок и пересечений.

## Porsche.exe и nfs5.exe — один и тот же код? (2026-11-27)

На Windows 11 ARM `Porsche.exe` у пользователя не запускается, а `nfs5.exe`
работает. Сравнение потоков инструкций (`tools/insnsig.py`, адреса
замаскированы): 607 806 против 608 016 инструкций, отличается около 2 %
строк в 1 395 местах. Значит, `nfs5.exe` — это тот же `Porsche.exe` с
точечными правками фанатских патчей (3.5 Enhanced + Modern Patch), то есть
игровой код и формат данных у них общие.

Почему оригинал не стартует (по строкам в exe): он ищет ключи
`HKLM\Software\Electronic Arts\Need for Speed - Porsche Unleashed`
(`Install Dir`, `Thrash Driver`, `CD Drive`…), проверяет версию DirectX
(«Please install DirectX 7»), диск (`GetDriveTypeA`) и сам выбирает драйвер
рендера. Фанатский патч всё это обходит через `nfs5.dll`/`nfs5.ini`.
В порте это не мешает: реестр, версию DirectX и диск отвечает наш runtime.

Риск на будущее: сохранения сделаны через `nfs5.exe`, а патч 3.5 меняет
лимиты (например, 84 машины в гараже). Совместимость `SaveData` с логикой
оригинала нужно проверить, когда дойдём до меню. При необходимости
перенесём эти правки патча в порт.

## Транслятор целочисленных команд (этап 1, шаг 2)

`recomp/lift.py` + `recomp/include/cpu.h`. Тест `recomp/tests/difftest.py`
берёт **все 562 формы целочисленных команд, реально встречающихся в
Porsche.exe** (до 4 экземпляров каждой, всего 1 808), транслирует их в C
и сравнивает с эталонным эмулятором Unicorn на случайных состояниях:
регистры, определённые флаги, память, исключения (деление).
Результат: 542 400 прогонов, **0 расхождений**. Проверка мутацией
(специально сломанный флаг OF у `inc`) тестом обнаруживается.

Не транслируются (8 случаев, все в мёртвом коде или в данных, ошибочно
похожих на код): push/pop сегментных регистров. Если такая команда
вдруг выполнится, игра остановится с сообщением.
Отдельно проверить: 31 команда с префиксом `fs:` (SEH), когда будет runtime.

## Транслятор x87 (этап 1, шаг 3)

`lift_x87` в `recomp/lift.py` разбирает команды по байтам опкода.
`recomp/tests/difftest_x87.py` проверяет все **82 формы x87 из игры**
(436 экземпляров, 130 200 прогонов, 5 режимов CW: точность 24/53 бита и
все 4 режима округления) против Unicorn: TOP, пустые регистры, значения
бит в бит, C0/C2/C3, память. **Расхождений 0.** Мутация (перепутать
`fsub`/`fsubr` в формах DC/DE) тестом обнаруживается.

Задокументированные отличия от настоящего x87:
- Регистры хранятся как double. Значения с 64-битной мантиссой
  (`fldpi`, `fldl2e`, загрузка m80) округляются до 53 бит. В игре это
  5 мест, все в математике CRT. Результаты арифметики при точности 24 и
  53 бита совпадают бит в бит.
- sin/cos/tan/atan/2^x/log2 считаются через libm в режиме «к ближайшему»;
  отличие от x87 не больше 2 ulp.
- Флаги исключений FPU (младшие биты SW) не моделируются. NaN
  воспроизводятся точно по правилам x87 (отрицательный «real indefinite»,
  выбор NaN с большей мантиссой, NaN не округляются при точности 24 бита):
  тест сравнивает NaN побитно, во входах есть NaN/±inf/±0.
- `fprem`, `fprem1`, `fyl2x` на особых входах проверены только по SDM:
  эталонные обработчики Unicorn для них считают через double хоста и
  ведут себя не как x87 (например, `fyl2x` не снимает операнд).
- Где неточен сам эталон, проверка идёт по точной арифметике:
  `fprem` — по дробям (`fractions`), `fscale` — по `ldexp` (Unicorn
  ошибочно применяет к нему точность CW).

Сборка перекомпилированного кода: обязательно `-frounding-math
-ffp-contract=off` (без слияния в FMA, режим округления хоста повторяет
RC из CW).

Открытый вопрос: Direct3D (драйвер dx7) переключал FPU на точность 24
бита, а Glide — нет. Физика оригинала могла слегка различаться в
зависимости от драйвера. Решим, какой режим считать эталоном, когда
дойдём до рендера.

## Генератор функций и тест целых функций (этап 1, шаг 4)

- `recomp/gen.py` превращает каждую точку входа в C-функцию (метки + goto,
  хвостовые вызовы, `switch` для таблиц переходов, `dispatch()` для
  косвенных вызовов, проверка адреса возврата после каждого `call`).
  Циклов из хвостовых вызовов нет (проверяется). `recomp/build.sh`
  пересобирает всё: 8 295 функций → 71 объектный файл, clang -O2 без
  единого предупреждения, ~30 с.
- Неподдержанные команды (только SIMD на путях, выбираемых по cpuid)
  превращаются в аварийную остановку с адресом.
- Исправления в поиске кода по итогам генерации: адрес в поле смещения
  памяти (`[eax + таблица]`) — всегда ссылка на данные, а не на функцию;
  мёртвый код с релокациями тоже декодируется (иначе его байтовые таблицы
  принимались за функции); кандидаты, позже оказавшиеся данными, идут в
  чёрный список с полным перезапуском разметки.
- `recomp/tests/difftest_fn.py` (+ `run_fn.py`): целые функции игры со
  всеми вложенными вызовами выполняются в Unicorn и в нашей сборке на
  одинаковых случайных входах в полном 4-гигабайтном пространстве.
  Сравниваются все регистры, стек FPU, все записанные страницы памяти.
  Если функция вызывает импорт или уходит по «мусорному» указателю, обе
  стороны должны остановиться на одном адресе в одинаковом состоянии.
  Найденные и исправленные ошибки: знак/выбор NaN по правилам x87,
  чтение у границы 4 ГБ (добавлена страница-запас).

## Переход на nfs5.exe + nfs5.dll (2026-11-28)

Текстуры машины в гонке были мыльнее, чем на Windows, с обоими драйверами рендера, значит дело в
коде игры: на Windows работает фанатская сборка `nfs5.exe` + `nfs5.dll`. Теперь порт собирается из неё:

- `nfs5.dll` (59 функций, релокации есть) переводится как обычная DLL; её `DllMain` правит
  `nfs5.exe` в памяти (100 мест, 508 байт: перехваты и данные). Рантайм в режиме
  `NFS_EXTRACT_PATCHES` выполняет этот `DllMain` и сохраняет изменённые байты (`build/patches`).
- У `nfs5.exe` нет таблицы релокаций. `recomp/synth_relocs.py` восстанавливает её из `Porsche.exe`:
  потоки инструкций выравниваются `diff` (98,8% совпадает), адресные операнды, таблицы переходов
  и указатели в данных переносятся; для вставленного кода — эвристика. Туда же переносятся все точки
  входа из полного поиска по `Porsche.exe`.
- Поиск функций и генерация идут по пропатченному образу (`NFS_PATCH_OVERLAY`), адреса `nfs5.dll`
  считаются внешними (`NFS_EXTERNAL`), места возврата из перехватов — вторичные входы
  (`NFS_SECONDARY_SEEDS`). Итог: 8851 вход, 539 тыс. инструкций, все 173 таблицы, 0 циклов
  хвостовых вызовов; дифф-тесты против Unicorn (180 700 + 43 800 прогонов) без расхождений.
- Если пользователь меняет `nfs5.ini`, патчи `nfs5.dll` могут стать другими: нужно заново извлечь
  патчи и пересобрать.

## Dashboard hands (right hand frozen after the race start)
- The CRT's CPUID check toggles EFLAGS.ID with pushfd/popfd; our popfd dropped bit 21, so the game
  believed there was no CPUID, hence no TSC (`[0x5deb24]` = 0). Its rdtsc-timed sequences (gear-shift
  hand animation set up in 0x438440, started with 1st gear at the race start) then never advanced and
  the right hand froze. Fix: EFLAGS.ID is kept (cpu.h `eflags_id`). With CPUID the game also measures
  the CPU at 2000 MHz (`[0x5ce908]`, was 1600).
- Found with tools/cov (BLOCKS=1 basic-block coverage per frame window: blocks that stop at the race start)
  and NFS_PEEK.
- Also fixed on the way: fild/fistp m64 are exact (the CRT memcpy copies 8 bytes through the x87).

## Game clock and physics rate (2026-11-29)

- **The simulation runs at a fixed 128 Hz, independent of the frame rate.**
  - A one-shot multimedia timer (callback `0x564eb0`) keeps re-arming itself with a 5–8 ms delay.
  - It keeps a 16.16 fixed-point clock (`[0x6a5c04]`, checked against `GetTickCount`) and does the tick work.
  - A second loop (`0x5652a0`) counts ticks (`[0x6b7c40]`, `[0x6b7c7c]`) and calls the registered tick handlers (table `0x6b7c20..0x6b7c40`).
- **Measured with call counts.**
  - Method: `tools/cov` build with call counts, scripted race with 7 opponents, 60 FPS locked against 82 FPS unlocked.
  - Car/physics code (`0x49xxxx`–`0x4axxxx` and others) runs at exactly 1024/s at both frame rates: 128 Hz × 8 cars. Related functions run at other multiples of 128 (640, 768, 896, 1088, 1280, 2048/s).
  - Rendering and most game code scale with the frame rate.
- **Consequence:** a higher frame rate does not change the physics. 120 FPS is limited only by CPU time per frame.
  - On Metal, unlocked: about 91 FPS with one core at 100% (the game thread).
  - Frames show the latest 128 Hz state, with no interpolation. At 120 FPS about one frame in 15 advances two ticks instead of one; at 60 FPS frames alternate 2 and 3 ticks.
- **Time sources:**
  - `GetTickCount` is the only clock the game reads: about 1000/s from the dashboard animation blends at `0x4389f2` and `0x438a73`, wrapper `0x53bfd0`.
  - `rdtsc` is read for CPU speed and timed sequences.
  - `NFS_TIMELOG=1` logs callers and rates every 5 s.

### Unlocked frame rate stays at about 91 FPS (2026-11-29, open question)

On Metal, unlocked, in the scripted race with 7 opponents, every variant measured 90–93 FPS:
- vsync on or off;
- `grFinish` stall removed;
- `restrict` on the CPU pointer in the generated code;
- `-O3 -mcpu=native`;
- per-thread dispatch cache.

The game thread is at 100%, and frames advance 1–2 of the 128 Hz ticks (1.4 on average, which gives 128 / 1.4 ≈ 91).
A frame rate that does not move with the speed of the code suggests that the main loop paces itself on the game clock, possibly spinning in its message pump (`0x4b0fa0` → `0x5366e0` and the loop around `0x4152e0`), rather than being limited by the speed of the code.
Next step: find what the loop waits for between frames.

### Main loop (0x4152e0): how frames relate to ticks

- **Loop 1** (`0x41550f`–`0x415b52`): game-logic steps from `[0x606ac8]` up to the tick count `[0x5e99b8]`.
- **Loop 2** (`0x415bd4`–`0x415c61`): `0x414ff0`/`0x463c30` steps from `[0x606aa0]` up to `[0x606a9c]`, which is twice the logic counter (`[0x5cc818]`) plus 1.
- **Render:** `0x4689c0` is skipped (`[0x606aac]`) when no step was due and the game time `[0x6559ec]` (128 Hz ticks of the race) did not change since the last frame. The loop then goes round again through its message pump (`0x4b0fa0` → `0x5366e0`).
- **So the frame rate cannot exceed 128 FPS**, and each frame shows the newest tick.
- **Measured (unlocked, Metal):**
  - frames advance 1 tick (~55%) or 2 ticks (~45%), so 91 FPS: a frame costs about 10–11 ms of the game thread;
  - the only `Sleep` calls come from the sound code (`0x58f8b5`, 100/s, another thread);
  - nothing in the game thread sleeps or waits;
  - for 120 FPS a frame has to fit in about 8 ms, about 25–30% less CPU per frame.
- **Tried without a measurable change:** `-O3 -mcpu=native`, `restrict`, the dispatch cache. The cost is spread over hundreds of game functions, so the remaining levers are in the translator:
  - registers kept in locals;
  - flag liveness;
  - cheaper stack and memory helpers.

### The world updates at 64 Hz (2026-11-29)

- **Tick function `0x4a45d0`, called on the 128 Hz timer:**
  - `[0x6559e8]`/`[0x6559e0]` count ticks;
  - the race time `[0x6559ec]` advances every 2nd tick, which is 64 Hz;
  - `[0x6559f0]` advances every 4th tick (32 Hz) and runs the game logic `0x412e70`/`0x413800`;
  - the number of ticks to run is kept in step with real time through `0x48d840` (×128, compared with `[0x655a00]`).
- **Measured per frame (unlocked, Metal):** the race time advances by 1 (about 70% of frames) or 0 (about 30%), never by 2. The main loop renders about one frame per 64 Hz step, plus extra frames between steps.
- **Experiment:** drawing on every loop pass (skipping the `[0x606aac]` test at `0x415c74`).
  - FPS went to 94–108, and the CPU was less busy.
  - But 28% of consecutive frames were byte-identical. The extra frames are repeats, not new motion.
- **Consequence:** a true 120 FPS look needs interpolation between the 64 Hz states:
  - in the engine, by drawing objects and the camera between the last two states;
  - or by frame generation from motion vectors.

  Raising the frame rate alone cannot give it.
- **x87 stack caching (`recomp/x87cache.py`, `X87CACHE=1`):** the stack is kept in locals over straight-line code. It cut the work in the hottest x87 functions by 25–55%, measured with `sample`. The time saved went into the loop's idle wait. It is off by default until the function difftest has checked it. Use: lower CPU and power at 60 FPS.

## Function tests on the real game code (2026-11-30)

- Earlier function tests ran on `Porsche.exe`; the game runs `nfs5.exe` with nfs5.dll's patches, whose functions sit at
  other addresses. The harness now tests nfs5.exe as it runs (`run_fn_parallel.sh`).
- First full run (seed 7, before the fixes below): 8123 of 8322 functions match, 23 differ, 20 differ only with an empty FPU
  stack, 150 could not be compared, 6 timed out when the run was paused. "Match" = at least one of 4 random trials compared
  and none differed; not every branch is executed.
- Translation bugs fixed: `fsin`/`fcos` of a finite number of 2^63 or more must leave it unchanged and set C2; `fxam` (and
  the tag word) must report a double's subnormals as normal numbers (sent `fmod` to its error path).
- Accepted differences: registers hold doubles, so `pow` differs after about 13 digits, and single-precision mode has
  float's exponent range (results below ~1e-38 or above ~3e38 differ: 0x5b1070, 0x5b0730). FPU exception flags are not kept.
- Reference (Unicorn) errors: sin/cos of infinity, the sign of cos(-NaN), fnsave's reserved fields.
- Second full run (seed 21, fixed build, ended 21:07): 8132 of 8322 match, 25 differ, 165 not compared. Both runs together
  never compared 106 functions. Game code among the 25: only 0x46b860 (traced to 0x5b1070, tiny numbers) and
  0x42b650 (one of 4 trials; our side stopped at 0x5890e2, the middle of another function: looks like garbage input, not traced).
  The other 23 are CRT math helpers.
- Instruction tests: they had not compiled since the fixed memory address (567a7c7); repaired. Integer and x87 all pass (the four
  `pushfd` failures were the test's own: EFLAGS.ID kept from an earlier trial).
- Not settled: that the Pentium FDIV workaround (0x5a58a0, 46 call sites) never runs (its flag 0x6afc88 read 0 once, in the
  menu), the CRT helpers with an empty FPU stack, 0x5a6d18/0x5aa7a5, and the 106 functions.

## Hang when a menu movie opens: a race in the game's stream code (2026-11-30)

- Seen by the user: new profile, career, quick race, back to the menu: frozen. `sample` of the frozen process: the game thread at
  100% inside 0x56c540, called from the constructor of a streamed movie (0x4e1eb0).
- Cause: the reader thread (0x56be40) stores a stream id's byte count `[+8]`, then its chunk pointer `[+0xc]`, under the stream's
  lock; 0x56c540 reads both without it. Between the two stores it takes a stale chunk, subtracts the wrong size and searches the
  ring forever. On one processor (2000) this hardly happens. nfs5.ini has SingleProcAffinity=1, and the port does not implement
  SetProcessAffinityMask: other unlocked code of the game may race too.
- Fix: gen.py runs 0x56c540 under the stream's own lock (`LOCKED`).
- Proof: `recomp/tests/race/race.c` runs the game's producer against its consumer. Before: wrong chunk in 4 of 4 runs
  (after 0.18-1.6 million chunks). With the lock: 5 runs of 3 million chunks, none. Not proven: that the user's hang was this
  race (the memory of the frozen process was not captured).

## x86 memory order (2026-12-01, in main)

- ARM lets another thread see stores in a different order; the game's code relies on x86's. Litmus test `recomp/tests/race/order.c`:
  flag seen before its data 6-85 times in about 2.6 million reads, 0 with acquire/release accesses.
- `GUEST_TSO` (cpu.h) is applied only to the files holding threaded code (`recomp/tso_select.py`): files, sound, streams, movies, CRT.
  Cost on Auvergne with 7 opponents: about 3.5% unlocked, none visible with the 60 FPS lock; on all code it was about 10%.
- It does not protect the rest of the game, and does not replace locks (see 0x56c540).

## Guest memory base and the malloc nano zone (2026-12-16, issue #2)

- Report: M1, macOS 15.8.3, builder 1.1.0 stops at patch extraction: "guest memory could not be mapped at
  0x600000000000 (got 0x600020000000)", every time, after a reboot too.
- Cause: up to macOS 15, malloc's nano zone on Apple Silicon is placed at 0x600000000000 (the familiar 0x6000...
  heap pointers), so the fixed 4 GB guest mapping finds it taken and the kernel puts it 512 MB higher.
  Not reproducible here: on macOS 27 small allocations land near 0x1_0000_0000 (MallocNanoZone=1 too), and
  0x600000000000 maps fine.
- Fix: `MEM_FIXED` = 0x500000000000 (cpu.h, e-Racer too). The reporter built with the same change on M1 / macOS 15
  and raced. Proven here only that the port still builds and runs on macOS 27 with the new base; not tested by us
  on macOS 15.
