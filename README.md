# Геліостат — прошивка, стенд і тести (ЛР1–ЛР5)

Прошивка для STM32 NUCLEO-C031C6 (STM32C031C6) системи стеження за Сонцем: чотири датчики освітленості (у симуляції — потенціометри), два сервоприводи, носій для журналу (у симуляції — мікро-SD), кнопка негайного паркування і консоль на USART2. З ЛР3 уся логіка працює в одній прошивці без операційної системи, у вигляді суперциклу: стеження кожні 50 мс із мертвою зоною, нічне паркування, кнопка `stow`, консоль калібрування й журнал подій на SD. Для цієї прошивки виміряно швидкодію і пам'ять та складено реєстр обмежень суперциклу. Стенд працює у симуляторі Wokwi; проєкт зібрано в Docker, логіку покрито хостовими тестами, а шини перевірено записами логічного аналізатора.

У ЛР4 той самий продукт перенесено на FreeRTOS (`firmware/rtos`, тег `lab4`), у ЛР5 — на активні об'єкти QP/C поверх FreeRTOS (`firmware/qp`, тег `lab5`). Три прошивки збираються з одного репозиторію, мають однаковий командний інтерфейс і виміряні одними сценаріями; результат — у [docs/comparison.md](docs/comparison.md) і [docs/lab5-report.md](docs/lab5-report.md).

## Структура

```
firmware/            прошивка
  Core/              код, згенерований CubeMX (main.c, msp, переривання)
  Drivers/           HAL і CMSIS від ST (без змін)
  platform/inc,src   платформний інтерфейс (plat_*.h) і його реалізація над HAL (plat_*_hal.c); кільце приймача plat_ring.c
  devices/           servo, pots, sdcard; tracker (алгоритм стеження), logger (журнал на SD), perf (статистика часу)
  app/               суперцикл, задачі, самоперевірка, консоль
  rtos/              ЛР4: FreeRTOS (inc/FreeRTOSConfig.h, src/rtos_app.c, kernel/tasks_lr4.c), збірка build_rtos.mk
  qp/                ЛР5: QP/C: активні об'єкти (src/*.c), події (inc/events.h, signals.h), bsp.c, збірка build_qp.mk
  Middlewares/       FreeRTOS-Kernel V11.1.0 і qpc (QP/C v8.1.6), git submodules
  build.mk           підключає шари до Makefile, згенерованого CubeMX
  firmware.ioc       проєкт CubeMX
tests/               хостові тести, підробки (fakes/), вектори з записів (vectors/), soak.sh — довгий прогін на хості
scripts/             перевірка залежностей, запис і декодування VCD, перевірка формату самоперевірки, аналіз пам'яті
tools/               скрипти ЛР3–ЛР5: запуск сценаріїв, звіти вимірювань, перебудова звітів, проходи lr5_pass.sh, варіанти відмов lr5_variants.sh і lr5_fault*.sh
scenarios/           сценарії Wokwi: ЛР2 (boot, console, adc, servo, sdread, nosd) і ЛР3 (s1-idle, s2-nominal, s3-worst, park, calibrate та інші)
docs/                документація (див. нижче), звіти, docs/metrics (звіти вимірювань), docs/captures (записи аналізатора і логи)
docker/Dockerfile    образ зі збірним інструментарієм
diagram.json         схема стенда у Wokwi
wokwi.toml           конфігурація запуску Wokwi
.github/workflows/   CI (GitHub Actions)
```

## Вимоги

- Docker і `make` — збірка прошивки (`make build`).
- `wokwi-cli` і токен у змінній середовища `WOKWI_CLI_TOKEN` — запуск симуляції (`make flash`, `make capture`, `tools/lr3_run.sh`). Токен у репозиторії не зберігається. Тривалість сесії `wokwi-cli` і місячна квота залежать від плану Wokwi; довгі сценарії ЛР3 виконуються по одному.
- `cc` (gcc) і `gcov` — хостові тести й покриття.
- `python3` (лише стандартна бібліотека) — розбір VCD і логів, скрипти ЛР3; `sigrok-cli` — додаткові декодери (необов'язково); PulseView — перегляд записів.

## Команди

| Команда | Дія |
|---|---|
| `make build` | збірка прошивки суперциклу в контейнері (`-Wall -Wextra -Werror` для власного коду) |
| `make build-rtos` | збірка прошивки ЛР4 (FreeRTOS), `firmware/build/rtos/firmware.elf` |
| `make build-qp` | збірка прошивки ЛР5 (QP/C на FreeRTOS), `firmware/build/qp/firmware.elf`; змінні `QP_LTO` (за замовчуванням 1: без LTO прошивка не вміщується в 32 КБ), `QP_BUILD`, `QP_DEFS` (варіанти відмов, лише для експериментів 9.2 і 9.3) |
| `make flash` | симуляція у Wokwi; успіх — рядок `SELFTEST END total=5 passed=5 failed=0` протягом 15 с |
| `make monitor` | симуляція без обмеження за часом, вивід консолі |
| `make test` | хостові тести, 13 запусків: 10 програм драйверів і застосунку (ЛР3–ЛР4), `test_perf` ще раз із `-DPERF_NO_INT64` (32-бітна арифметика збірки QP), `test_tinylibc` (рядкові функції збірки QP, 5529 перевірок) і `test_qp_ao` (49 сценаріїв активних об'єктів на POSIX-порту QP з підробками замість драйверів); у кінці `ALL TESTS PASSED` |
| `make check-deps` | перевірка правил залежностей між шарами (39 файлів: платформа, драйвери, застосунок, `firmware/rtos`; файли `firmware/qp/src` перевіряє пошук із розділу 12 `docs/qp-design.md`) |
| `make check` | `check-deps` і `test` |
| `make coverage` | покриття рядків драйверів і застосунку (gcov), поріг 90 %; зараз 99,33 % (1343 із 1352 рядків, виміряно gcc 13.3; активні об'єкти в цей показник не входять) |
| `make capture NAME=boot` | запис логічного аналізатора за сценарієм `scenarios/boot.yaml` у `docs/captures/boot.vcd`; тайм-аут 5 с симуляції. `NAME=all` запускає кожен файл `scenarios/*.yaml` з цим тайм-аутом і перезаписує `docs/captures/<ім'я>.*`: це були шість сценаріїв ЛР2, а тепер і довгі сценарії ЛР3, яким 5 с не вистачає, тож для ЛР3 користуйтеся командами нижче |
| `make clean` | видалення `firmware/build` |

Сценарії записів ЛР2: `boot`, `console`, `adc`, `servo`, `sdread`, `nosd`. Текстові розшифровки створює `scripts/decode_captures.sh`.

Команди ЛР3 (порядок вимірювань і результати — у [docs/baseline-lab4.md](docs/baseline-lab4.md), розділ 4):

| Команда | Дія |
|---|---|
| `tools/lr3_run.sh <сценарій> [тайм-аут, мс]` | сценарій у Wokwi, журнал UART у `docs/captures/lr3/<сценарій>.serial.log` і звіт `docs/metrics/stats-<сценарій>.txt` (для `park` — перевірка T3) |
| `tools/lr3_capture.sh <сценарій> <loop\|event\|sweep\|flood\|burst> [тайм-аут, мс]` | сценарій із записом аналізатора `docs/captures/lr3/<сценарій>.vcd` і звітом `docs/metrics/analyzer-<сценарій>.txt` |
| `tools/lr3_regen.sh` | перебудова усіх звітів `docs/metrics/` із закомічених логів і записів, без симулятора (близько 2 с; крім `memory.txt` і `soak.txt`) |
| `tests/soak.sh [години]` | години віртуального часу номінального сценарію на справжньому `app.c` з підробками (за секунду); вивід збережено в `docs/metrics/soak.txt` |
| `scripts/lr3_memory.sh` | збірка в Docker з `-fstack-usage` і аналіз пам'яті в `docs/metrics/memory.txt` |

Функціональні сценарії без вимірювань (`track`, `calibrate`, `log`, `stow`, `adc`, `servo`, `console`, `boot`) виконуються напряму, наприклад: `wokwi-cli --timeout 20000 --scenario scenarios/calibrate.yaml --diagram-file scenarios/lr3.diagram.json --serial-log-file docs/captures/lr3/calibrate.serial.log` (перелік і призначення — у розділі «Functional scenarios» файла `docs/tasks.md`).

## Прошивки ЛР4 і ЛР5

| Команда | Дія |
|---|---|
| `bash tools/lr5_refs.sh` | відновлює еталонні збірки super loop і FreeRTOS з їхніх комітів у `firmware/build/ref/loop` і `firmware/build/ref/rtos` тим самим компілятором, що й прошивка ЛР5 (GCC 13.2.1, образ `ubuntu:24.04`) |
| `bash tools/lr5_pass.sh <тег> <elf> [сценарій ...]` | прохід вимірювань (S1–S3, E1, `stow`, `stow-busy`, `flood`, `burst`, `sweep-*`, `load`, `nosd-log`, `park`) для одного ELF; логи в `docs/captures/lr5/<тег>`, звіти в `docs/metrics/lr5/<тег>` (`pass-summary.txt` — результат і хеш ELF) |
| `bash tools/lr5_variants.sh` | збирає образи для сценаріїв 9.2 і 9.3 (м'ютекс замість Bus, блокувальний виклик, довгий RTC-крок, переповнення черги тощо; `tools/lr5_variants.tbl`), розміри в `docs/metrics/lr5/faults/sizes.txt` |
| `bash tools/lr5_fault_set.sh must\|extra` | запускає ці сценарії у Wokwi; логи в `docs/captures/lr5/faults` |

Проєктний документ ЛР5 — [docs/qp-design.md](docs/qp-design.md), діаграми станів, взаємодії і послідовності — [docs/statecharts/](docs/statecharts/README.md).

## Підключення

| Пристрій | Виводи | Інтерфейс |
|---|---|---|
| Потенціометри (датчики освітленості) | `PA0`, `PA1`, `PB1`, `PB2` | АЦП1, канали `IN0`, `IN1`, `IN18`, `IN19` |
| Сервоприводи | `PC6`, `PC7` | ШІМ, `TIM3_CH1`, `TIM3_CH2`, період 20 мс |
| Мікро-SD | `PA5` (SCK), `PA6` (MISO), `PA7` (MOSI), `PB9` (CS) | SPI1, режим 0, програмний CS |
| Консоль і самоперевірка | `PA2` (TX), `PA3` (RX) | USART2, 115200 8N1; передача опитуванням, приймання за перериванням у кільце на 256 байт |
| Кнопка паркування `stow` (подія E1) | `PB5` | вхід із підтяжкою, спадний фронт, переривання EXTI; другий контакт на GND |
| Маркер вимірювання АЦП (службовий) | `PB3` | вихід; канал D7 логічного аналізатора |
| Службові виходи вимірювань ЛР3 | `PB4` (T2), `PB6` (цикл зайнятий), `PB7` (подія) | виходи; канали D1, D0, D2 у `scenarios/lr3.diagram.json` |

Повна таблиця з обґрунтуванням, призначення каналів аналізатора, бюджет живлення й відкриті питання — у [docs/pinout.md](docs/pinout.md).

## Консоль

Після скидання прошивка друкує банер і звіт самоперевірки (формат — [docs/selftest-format.md](docs/selftest-format.md)). Команди консолі: `help`, `selftest`, `adc`, `servo <1|2> <кут>`, `sd init`, `sd read <блок>`, `sd write <блок>`, `track`, `deadband <0..4095>`, `zero <азимут> <нахил>`, `stow`, `resume`, `button`, `log` (`on`, `off`, `flush`, `get <n>`), `time`, `stats` (`reset`), `load <мкс> <мс>`. Формат кожної відповіді — у `docs/selftest-format.md`, формат рядків `STAT` і `EVT` — у [docs/instrumentation.md](docs/instrumentation.md).

## Архітектура

Шари: `app` → `devices` → інтерфейс платформи (`plat_*.h`) ← адаптери над HAL. Драйвери й застосунок не підключають заголовків HAL; правило перевіряє `scripts/check_deps.sh` (команда `make check-deps`, у CI входить до `make check`). Інтерфейс платформи прив'язується на етапі компонування: на платі — адаптери над HAL, на хості — підробки з `tests/fakes/`.

Прошивка — суперцикл: `main()` викликає `app_poll`, який по черзі виконує кнопку (`button_poll`), стеження з датчиками, паркуванням і записом журналу (`track_poll`, кожні 50 мс за абсолютною сіткою) і консоль (`console_poll`). Переривання: кнопка (EXTI, пріоритет 0), приймач USART2 (пріоритет 1) і SysTick (пріоритет 3). Діаграма компонентів, опис циклу, задач і переривань, пам'ять і версії інструментів — у [docs/architecture.md](docs/architecture.md); задачі й дедлайни — у [docs/tasks.md](docs/tasks.md).

## Тести і покриття

Хостові тести (`tests/`) збираються звичайним `cc` без плати й без симулятора: 13 запусків (див. `make test`), 49 сценаріїв активних об'єктів у `test_qp_ao`. Драйвер SD додатково перевірено на байтах, записаних логічним аналізатором (`tests/vectors/`, `test_sd_replay`). Покриття — 99,33 % рядків (1343 із 1352) і 97,74 % гілок при порозі 90 % для рядків (gcc 13.3); код адаптерів над HAL, `Core/` і активних об'єктів (`firmware/qp/src`) у покриття не входить: їх перевіряє `test_qp_ao`. Деталі — у розділі 8 звіту ЛР2 і в розділі 3 `docs/architecture.md`.

## Вимірювання (ЛР3)

Усі часи — час симулятора (Wokwi, ядро 12 МГц); вимірювання робляться лічильником циклів у прошивці й, незалежно, логічним аналізатором за службовими виводами. Сценарії навантаження S1 (простій), S2 (номінальний) і S3 (найгірший), сценарії розділу 6.2 завдання, спосіб відтворення кожного, таблиця підсумкових метрик і гіпотези для ЛР4 — у [docs/baseline-lab4.md](docs/baseline-lab4.md). Збірку кожного результату відновлено за комітом (збірки A–D, розділ 2 того самого файла): банер прошивки не містить git-хеша.

## CI

GitHub Actions виконує на кожен `push` і `pull_request` два завдання: `make check` із `make coverage` (хостові тести, перевірка шарів, поріг покриття) і `make build` у Docker-образі з перевіркою відсутності попереджень компілятора. Файл робочого процесу зберіг назву `lab2.yml`.

## Документація

| Файл | Зміст |
|---|---|
| [docs/PRD.md](docs/PRD.md) | вимоги до продукту і статус кожної з них після ЛР3 |
| [docs/tasks.md](docs/tasks.md) | задачі продукту, їх періоди й дедлайни, сценарії навантаження |
| [docs/hardware-components.md](docs/hardware-components.md) | компоненти й джерела |
| [docs/pinout.md](docs/pinout.md) | розподіл виводів, шини, живлення |
| [docs/architecture.md](docs/architecture.md) | шари, компоненти, суперцикл, переривання, залежності, версії |
| [docs/selftest-format.md](docs/selftest-format.md) | формат виводу самоперевірки й консолі |
| [docs/instrumentation.md](docs/instrumentation.md) | як вимірюється час і пам'ять: лічильник циклів, рядки `STAT` і `EVT`, службові виводи, скрипти |
| [docs/limitations.md](docs/limitations.md) | реєстр обмежень суперциклу (ЛР3) |
| [docs/baseline-lab4.md](docs/baseline-lab4.md) | базова лінія для ЛР4: сценарії, метрики, гіпотези |
| [docs/metrics/](docs/metrics/) | звіти вимірювань (час, пам'ять, запуск, довгий прогін) |
| [docs/captures/](docs/captures/README.md) | записи логічного аналізатора й їх аналіз (ЛР2); записи ЛР3 — у `docs/captures/lr3/` |
| [docs/report.md](docs/report.md) | звіт ЛР1 |
| [docs/report_lr2.md](docs/report_lr2.md) | звіт ЛР2 |
| [docs/lab3-report.md](docs/lab3-report.md) | звіт ЛР3 |
| [docs/rtos-design.md](docs/rtos-design.md) | проєкт прошивки на FreeRTOS (ЛР4) |
| [docs/lab4-report.md](docs/lab4-report.md) | звіт ЛР4 |
| [docs/qp-design.md](docs/qp-design.md) | проєкт прошивки на QP/C: активні об'єкти, пріоритети, події, власники ресурсів, пам'ять |
| [docs/statecharts/](docs/statecharts/README.md) | діаграми станів кожного AO, взаємодії і послідовності S3 (Mermaid і PNG) |
| [docs/comparison.md](docs/comparison.md) | порівняння трьох підходів: super loop, FreeRTOS, QP/C (ЛР5); попереднє порівняння двох — [docs/comparison-lab4.md](docs/comparison-lab4.md) |
| [docs/lab5-report.md](docs/lab5-report.md) | звіт ЛР5 |

## Відомі обмеження

- Після скидання лінія `PB9` (CS) лишається низькою до `plat_spi_init()` (близько 3,85 мс), бо `MX_GPIO_Init()` від CubeMX пише на неї низький рівень. Усунення («GPIO output level: High») свідомо не застосовано, щоб числа аналізу відповідали записам; дефект описано в `docs/captures/analysis.md`.
- Симулятор не моделює перемички плати, кварц `PC14`/`PC15`, струми, ємність вибірки АЦП і якість фронтів. Що саме треба перевірити на обладнанні — у розділах 3.6 і 6.8 звіту ЛР2 і в розділі 6.3 `docs/pinout.md`.
- Межі суперциклу (реакція на кнопку під час запису на SD, джитер задачі стеження, довгі команди, втрата байтів, відмова пристрою, пам'ять) виміряно і описано в [docs/limitations.md](docs/limitations.md); журнал на SD не циркулярний.
- Часові числа ЛР3 — з симулятора; які з них достовірні і як їх перевірити на залізі, сказано в `docs/limitations.md` (розділ «What the simulator could not verify») і у звіті ЛР3.

## Ліцензії

QP/C (`firmware/Middlewares/qpc`, версія 8.1.6, Quantum Leaps) поширюється за подвійною ліцензією: GNU GPL версії 3 або комерційна ліцензія. Для цієї навчальної роботи використано GPLv3, а вихідний код прошивки ЛР5 відкритий. Продукт із закритим кодом потребував би комерційної ліцензії QP (https://www.state-machine.com/licensing). FreeRTOS-Kernel V11.1.0 — ліцензія MIT; HAL і CMSIS від ST — їхні власні ліцензії, файли `LICENSE.txt` лежать у `firmware/Drivers`. Прошивки ЛР3 і ЛР4 не містять коду QP/C.
