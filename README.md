# lbmbc

Консольный клиент и инструмент сборки/загрузки программ для **Logic Box PLC** на C++/Qt 6.

`lbmbc` объединяет в одной утилите:

- работу с Logic Box по Modbus TCP/RTU: чтение и запись переменных, конфигурация, OTA, логи, сканирование, диагностика;
- сборку программ на C для целевых архитектур Xtensa (`esp32s3`, `esp32`);
- сборку программ на IEC 61131-3 Structured Text (ST) через `iec2c` из matiec;
- упаковку, линковку, замер размеров и загрузку готовых программ в PLC;
- управление тулчейном `xtensa-esp-elf` и работу с конфигурациями YAML.

Текущая версия: **0.3.0**.

## Содержание

- [Возможности](#возможности)
- [Требования](#требования)
- [Сборка](#сборка)
  - [Клонирование репозитория](#клонирование-репозитория)
  - [Windows (Qt Creator / MinGW / Ninja)](#windows-qt-creator--mingw--ninja)
  - [Linux](#linux)
- [Быстрый старт](#быстрый-старт)
- [Команды CLI](#команды-cli)
  - [Общие опции](#общие-опции)
  - [Команды для работы с PLC](#команды-для-работы-с-plc)
  - [Диагностика и сеть](#диагностика-и-сеть)
  - [Работа с YAML](#работа-с-yaml)
  - [Тулчейн](#тулчейн)
- [Сборка и загрузка программ](#сборка-и-загрузка-программ)
  - [C-программы](#c-программы)
  - [ST-программы](#st-программы)
  - [Архитектуры](#архитектуры)
  - [Флаги build/upload](#флаги-buildupload)
  - [Загрузка всех программ из YAML](#загрузка-всех-программ-из-yaml)
- [Поддержка IEC 61131-3 ST](#поддержка-iec-61131-3-st)
  - [Встроенные функциональные блоки](#встроенные-функциональные-блоки)
  - [Стандартные функции](#стандартные-функции)
  - [Собственные FUNCTION_BLOCK](#собственные-function_block)
  - [Где искать реализацию](#где-искать-реализацию)
  - [Поиск iec2c](#поиск-iec2c)
- [Структура проекта](#структура-проекта)
- [Программный API (`lbmbc_lib`)](#программный-api-lbmbc_lib)
- [Архитектура и алгоритмы работы](#архитектура-и-алгоритмы-работы)
- [Проверка](#проверка)
- [Известные особенности и ограничения](#известные-особенности-и-ограничения)
- [Сторонние компоненты](#сторонние-компоненты)

## Возможности

- **Modbus-клиент**: TCP и RTU, discovery через ICMPv6 и RTU-поиск, чтение/запись регистров, статистика, конфигурация, OTA, логи.
- **Сборка C-программ**: компиляция `xtensa-esp-elf-gcc`, архивирование, линковка по linker-скрипту Logic Box, расчёт размеров `.text`/`.data`/`.bss`.
- **Сборка ST-программ**: транспиляция IEC 61131-3 ST в C через `iec2c`, подключение ST runtime, генерация `headers.c`/`merged.c`, дальнейшая сборка по тому же алгоритму.
- **Пользовательские FUNCTION_BLOCK**: поддерживаются в исходном `.st`-файле наравне с `PROGRAM`.
- **Загрузка в PLC**: `upload` для одной программы и `uploadall` для последовательной сборки/загрузки программ из YAML.
- **Управление тулчейном**: автоматическая загрузка и установка `xtensa-esp-elf` с проверкой версии и SHA-256.
- **Работа с YAML**: разбор `conf.yml`, вывод хостов, задач, переменных и тестовая проверка конфигурации.

## Требования

### Общие

- **CMake** >= 3.16
- **Компилятор C++17** с поддержкой Qt
- **Qt** (рекомендуется Qt 6): модули `Core`, `Network`, `SerialBus`, `SerialPort`, `Concurrent`
- **Git**
- Инициализированные git-сабмодули `external/yaml-cpp`, `external/xz`, `external/matiec`

### Windows

- Qt 6 MinGW 64-bit
- MinGW-w64 (например, `C:\Qt\Tools\mingw1310_64`)
- CMake
- Ninja
- Доступ к сети при первой конфигурации: `WinFlexBison` загружается через `FetchContent`

### Linux

- `gcc`/`g++`
- `bison` и `flex`
- Qt 6 development packages
- Ninja или Make

## Сборка

### Клонирование репозитория

```bash
git clone <repository-url> lbmbc
cd lbmbc
git submodule update --init --recursive
```

### Windows (Qt Creator / MinGW / Ninja)

Пример конфигурации и сборки Debug:

```powershell
$env:PATH='C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;C:\Qt\6.8.0\mingw_64\bin;'+$env:PATH

& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' `
    -S . `
    -B 'build\Desktop_Qt_6_8_0_MinGW_64_bit-Debug' `
    -G Ninja `
    -DCMAKE_BUILD_TYPE=Debug `
    -DCMAKE_PREFIX_PATH='C:\Qt\6.8.0\mingw_64'

& 'C:\Qt\Tools\CMake_64\bin\cmake.exe' `
    --build 'build\Desktop_Qt_6_8_0_MinGW_64_bit-Debug' `
    --target lbmbc -j 4
```

`iec2c.exe` собирается из `external/matiec` и кладётся в корень каталога сборки рядом с `lbmbc.exe`.

### Linux

Пример для Ninja:

```bash
sudo apt-get update
sudo apt-get install -y bison flex cmake ninja-build git \
    qt6-base-dev qt6-serialbus-dev qt6-serialport-dev

git submodule update --init --recursive

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target lbmbc -j
```

После сборки `lbmbc` и `iec2c` находятся в каталоге сборки.

## Быстрый старт

```bash
# Справка по всем командам и опциям
lbmbc --help

# Поиск Logic Box в сети
lbmbc discover

# Состояние тулчейна и его установка
lbmbc toolchain status
lbmbc toolchain install

# Проверить ST-программу без линковки и загрузки
lbmbc build path/to/program.st --compile-only

# Собрать C-программу под ESP32-S3
lbmbc build path/to/program.c --arch esp32s3

# Собрать и загрузить программу в PLC
lbmbc upload path/to/program.st --ip 192.168.1.50:502

# Собрать и загрузить все программы хоста из YAML
lbmbc uploadall --host plc1 --yaml conf.yml
```

## Команды CLI

### Общие опции

| Опция | Назначение |
|---|---|
| `-i, --ip <host:port>` | IP-адрес или Modbus slave (по умолчанию `127.0.0.1:502`) |
| `-t, --time <time>` | Таймаут между запросами (по умолчанию `1s`) |
| `-f, --func <func>` | Функция Modbus: `01`, `02`, `03`, `04` |
| `--id, --servaddr <addr>` | Адрес Modbus-сервера (по умолчанию `1`) |
| `-a, --addr <addr>` | Начальный адрес регистра (по умолчанию `0`) |
| `-q, --quant <quant>` | Количество регистров (по умолчанию `10`) |
| `-w, --write <value>` | Записать значение в регистр/катушку по адресу `--addr` |
| `-n, --host <plcNNN>` | Имя хоста из `conf.yml` |
| `-y, --yaml <conf.yml>` | Путь к конфигурационному файлу Logic Box |
| `-m, --mac <mac>` | MAC-адрес Logic Box |
| `-p, --port <port>` | Последовательный порт для Modbus RTU (например, `COM3`) |
| `-b, --baud <spec>` | Параметры RTU: `addr/[baud]/[dataBits]/[parity]/[stopBits]` |
| `--prog <num[/num...]>` | Номер программы; для `uploadall` — список через `/` |
| `--prog-path <dir>` | Базовый каталог для относительных путей `progN/file` из YAML |
| `--fw, --file <path>` | Путь к прошивке или другому файлу |
| `-s, --slots <a/b/...>` | Слоты для прошивки |
| `--strat <number>` | Стратегия поиска файла прошивки: `0` только XZ, `1` только BIN, `2` сначала XZ, `3` сначала BIN |
| `--if, --eth <idx>` | Индекс сетевого интерфейса для ICMPv6 discovery |
| `--ext` | Расширенный вывод анализа переменных YAML |
| `--debug <mask>` | Битовая маска отладочного вывода (`1` текст, `2` hex, `4` JSON, `8` статистика) |

### Команды для работы с PLC

| Команда | Описание |
|---|---|
| `get` | Чтение переменных/данных Logic Box |
| `set` | Запись переменной Logic Box |
| `force` | Принудительная установка переменной |
| `unforce` | Снятие принудительной установки |
| `restart` | Перезапуск Logic Box |
| `settime` | Установка времени |
| `stats` | Статистика Logic Box |
| `getconf` | Получение конфигурации |
| `conf` | Применение конфигурации |
| `ota` | Обновление прошивки |
| `fboot` | Загрузка fboot |
| `nofboot` | Удаление fboot |
| `log` | Запрос лога (`log`, `log a10f` и т. п.) |
| `fsformat` | Форматирование файловой системы PLC |
| `scan` | Чтение конфигурации всех модулей PLC |

### Диагностика и сеть

| Команда | Описание |
|---|---|
| `discover` | Поиск Logic Box через ICMPv6 или RTU-поиск |
| `ifconfig` | Сетевые интерфейсы, доступные для ICMPv6 |
| `comconfig` | Доступные последовательные порты и USB-адаптеры |
| `mactoip` | Преобразование MAC-адреса в IPv6 по EUI-64 |
| `autoota` | Автоматическая загрузка прошивки во все модули PLC |

### Работа с YAML

| Команда | Описание |
|---|---|
| `gethosts` | Вывод имён PLC и MAC-адресов из YAML |
| `getvar` | Анализ переменных YAML для выбранного хоста |
| `gettasks` | Вывод задач и программ из YAML |
| `test` | Проверка YAML: `test --host NAME --prog N [--prog-path DIR] [--yaml conf.yml]` |

Пример конфигурации `conf.yml`:

```yaml
plc1:
  macaddr: f4:12:fa:dd:c6:1f
  var:
    START: 0
  task0:
    period: 10ms
    maxrun: 15ms
    prog1: {enable: y, file: "examples/01-oscillator.st"}
  on_stop:
    maxrun: 100ms
    prog991: {enable: y, file: "examples/01-onstop.st"}
```

### Тулчейн

| Команда | Описание |
|---|---|
| `toolchain status` | Показать версию, каталог кэша и состояние установленного тулчейна |
| `toolchain install` | Установить `xtensa-esp-elf` (скачать или взять локальный архив) |
| `toolchain path` | Вывести путь к `bin` установленного тулчейна |
| `toolchain remove` | Удалить установленный тулчейн |

```bash
lbmbc toolchain install
lbmbc toolchain install --from /path/to/toolchain.zip
lbmbc toolchain install --url https://example.com/toolchain.tar.xz --keep-archive
```

Для сборки без установки в управляемый кэш можно указать каталог `bin` вручную:

```bash
lbmbc build program.c --toolchain-dir /path/to/xtensa-esp-elf/bin
```

## Сборка и загрузка программ

### C-программы

Любой файл, кроме `.st`, по умолчанию считается C-программой. Для сборки используется `xtensa-esp-elf-gcc` с параметрами Logic Box, затем `ar` и линковка по встроенному linker-скрипту.

```bash
lbmbc build examples/01-oscillator.c --arch esp32s3
lbmbc build examples/01-oscillator.c --compile-only
lbmbc upload examples/01-oscillator.c --host plc1 --yaml conf.yml
```

### ST-программы

ST-режим включается автоматически для файлов с расширением `.st` без учёта регистра. Флаг `--st` включает ST-режим принудительно для файла с любым расширением.

```bash
lbmbc build examples/01-oscillator.st --compile-only
lbmbc build examples/01-oscillator.ST
lbmbc build path/to/source.txt --st
lbmbc upload examples/03-snake.st --ip 192.168.1.50:502
```

### Архитектуры

Опция `--arch` принимает сокращённые имена или полный triple:

| Значение | Целевой компилятор |
|---|---|
| `esp32s3`, `lb241`, `bcbase3`, `xtensa-esp32s3-elf` | `xtensa-esp32s3-elf` |
| `esp32`, `lb340`, `xtensa-esp32-elf` | `xtensa-esp32-elf` |

По умолчанию используется `esp32s3`.

### Флаги build/upload

| Флаг | Назначение |
|---|---|
| `--arch <arch>` | Целевая архитектура |
| `--st` | Принудительно трактовать исходник как ST |
| `--build-dir <dir>` | Постоянный каталог сборки (должен быть пустым или не существовать) |
| `--compile-only` | Остановиться после компиляции и архивирования, без линковки |
| `--keep-build-dir` | Сохранить временный каталог сборки |
| `--toolchain-dir <dir>` | Использовать указанный каталог `bin` тулчейна |
| `--prog <N>` | Номер программы для загрузки |
| `--prog-path <dir>` | Базовый каталог для относительно заданных файлов из YAML |
| `--yaml <conf.yml>` | Файл конфигурации YAML |
| `--host <name>` | Имя PLC в YAML |

### Загрузка всех программ из YAML

`uploadall` последовательно собирает и загружает все программы указанного хоста. Можно выбрать конкретные программы списком через `/`:

```bash
lbmbc uploadall --host plc1 --yaml conf.yml
lbmbc uploadall --host plc1 --prog 1/3/7 --yaml conf.yml
```

При ошибке на одной из программ последовательность останавливается с ненулевым кодом возврата.

## Поддержка IEC 61131-3 ST

Алгоритм работы ST полностью реализован в `lbstbuild`:

1. runtime-ресурсы из `resources/lbst/` копируются во временный каталог `%TEMP%\lbmbc-st-XXXXXX`;
2. запускается `iec2c` с библиотекой `lib` и выходным каталогом `out`;
3. из `POUS.h` и `POUS.c` генерируются `headers.c` и `merged.c`;
4. `lbbuild` компилирует и линкует результат как обычную C-программу.

### Встроенные функциональные блоки

Описания и интерфейсы лежат в `resources/lbst/lib/`:

| Файл | FUNCTION_BLOCK |
|---|---|
| `bistable.txt` | `SR`, `RS` |
| `edge_detection.txt` | `R_TRIG`, `F_TRIG` |
| `counter.txt` | `CTU`, `CTD`, `CTUD` и варианты `_DINT`, `_LINT`, `_UDINT`, `_ULINT` |
| `timer.txt` | `TP`, `TON`, `TOF` |
| `derivative_st.txt` | `DERIVATIVE` |
| `hysteresis_st.txt` | `HYSTERESIS` |
| `integral_st.txt` | `INTEGRAL` |
| `pid_st.txt` | `PID` |
| `ramp_st.txt` | `RAMP` |
| `rtc.txt` | `RTC` |
| `sema.txt` | `SEMA` |

Точка входа библиотеки — `resources/lbst/lib/ieclib.txt`, которая подключает `standard_functions.txt` и `standard_FB.txt`.

### Стандартные функции

Список стандартных функций IEC 61131-3 и их сигнатуры находятся в `resources/lbst/lib/standard_functions.txt`. Скомпилированные C-реализации — в `resources/lbst/include/iec_std_functions.h`.

### Собственные FUNCTION_BLOCK

Пользовательский `FUNCTION_BLOCK` можно объявить прямо в `.st`-файле рядом с `PROGRAM` — `iec2c` сгенерирует для него C-код, а `lbstbuild` включит его в `merged.c`. Ограничение текущей сборки: в файле должен быть ровно один `PROGRAM`.

```st
FUNCTION_BLOCK MyFB
  VAR_INPUT
    X : INT;
  END_VAR
  VAR_OUTPUT
    Y : INT;
  END_VAR
  Y := X * 2;
END_FUNCTION_BLOCK

PROGRAM Main
  VAR
    fb : MyFB;
    v : INT;
  END_VAR
  fb(X := 1);
  v := fb.Y;
END_PROGRAM
```

### Где искать реализацию

- **ST-описания библиотеки**: `resources/lbst/lib/*.txt` — интерфейсы и исходные тексты стандартных FB и функций, которые читает `iec2c`.
- **C-реализация стандартных FB**: `resources/lbst/include/iec_std_FB.h` (с EN/ENO) и `resources/lbst/include/iec_std_FB_no_ENENO.h`.
- **C-реализация стандартных функций**: `resources/lbst/include/iec_std_functions.h`.
- **Общий ST runtime**: `resources/lbst/include/iec_std_lib.h`, `iec_types.h`, `iec_types_all.h`, `accessor.h`, `iec_glue.h`.
- **Исходники matiec**: `external/matiec/`.

Важно: библиотечные FB в `standard_FB.txt` подключены с `{disable code generation}`, поэтому `iec2c` не генерирует для них C-код из ST-описания. Исполняемая реализация встроенных FB берётся из `iec_std_FB.h`. При изменении алгоритма встроенного FB нужно синхронно менять и C-реализацию, и ST-описание.

### Поиск iec2c

`lbstbuild` ищет `iec2c` в таком порядке:

1. переменная окружения `LBMBC_IEC2C` (файл или каталог);
2. каталог рядом с `lbmbc.exe`;
3. путь `LBMBC_IEC2C_PATH`, заданный CMake;
4. `PATH` (`QStandardPaths::findExecutable("iec2c")`).

## Структура проекта

```text
.
├── CMakeLists.txt
├── cmake/
│   ├── GenerateVersion.cmake
│   ├── version.h.in
│   └── matiec/
│       └── CMakeLists.txt        # host-сборка iec2c из external/matiec
├── docs/
│   └── API.md                    # справочник по программному API lbmbc_lib
├── src/
│   ├── main.cpp
│   ├── lbconsole.*               # CLI, разбор аргументов, команды
│   ├── lbupload.*                # build/upload/uploadall
│   ├── lbbuild.*                 # универсальный C-сборщик
│   ├── lbstbuild.*               # алгоритм работы ST (iec2c, headers.c, merged.c)
│   ├── lbtoolchain.*             # управление xtensa-esp-elf
│   ├── lbyaml.*, qtyaml.cpp      # работа с YAML
│   ├── lbclient.*                # высокоуровневый клиент Logic Box
│   ├── lbmodbusclient.*          # Modbus-клиент
│   ├── mbclient.*                # низкоуровневый Modbus
│   ├── discover.*, icmp6scanner.*# ICMPv6/RTU discovery
│   ├── lbprocess.*               # scan/autoota/restartall по слотам PLC
│   ├── firmwarepackage.*         # работа с пакетами прошивок
│   └── lbmbc_global.h
├── resources/
│   ├── lbbuild.qrc
│   ├── lbstbuild.qrc
│   ├── lbtoolchain.qrc
│   ├── lbbuild/                  # C-ресурсы: заголовки, lbyield, linker scripts
│   ├── lbst/                     # ST runtime: include/*.h, lib/*.txt
│   └── lbtoolchain/
│       └── toolchain.json
├── external/
│   ├── matiec/                   # submodule
│   ├── xz/                       # submodule
│   └── yaml-cpp/                 # submodule
└── build/                        # каталоги сборки (не коммитятся)
```

`resources/*.qrc` встроены в библиотеку `lbmbc_lib`; во время работы ресурсы доступны по путям `:/lbbuild/...`, `:/lbst/...`, `:/lbtoolchain/...`.

## Программный API (`lbmbc_lib`)

Вся логика проекта вынесена в разделяемую библиотеку `lbmbc_lib` (в Debug-сборке Windows это `liblbmbc.dll` и импортная библиотека `liblbmbc.dll.a`). Публичные заголовки лежат в `src/`, экспортируемые классы помечены `LBMBC_EXPORT` (макрос из `src/lbmbc_global.h`).

| Класс | Назначение |
|---|---|
| `LBclient` | Асинхронный клиент Logic Box: Modbus TCP/RTU, команды, конфигурация, OTA, прошивка |
| `lbtoolchain` | Установка, проверка, удаление и поиск тулчейна `xtensa-esp-elf` |
| `lbbuild` | Сборка C-программ: `prepare()` → `probe()` → `link()` |
| `lbstbuild` | Сборка ST-программ через `iec2c` с тем же интерфейсом, что у `lbbuild` |
| `lbupload` | Высокоуровневые сценарии `build`, `upload`, `uploadall` |
| `lbyaml` | Разбор `conf.yml`, хосты, задачи, переменные, архитектура и пути программ |
| `discover` | Поиск Logic Box через ICMPv6 и Modbus RTU |
| `lbprocess` | Сканирование слотов, автоматическая OTA и перезагрузка всех слотов |
| `FirmwarePackage` | Подготовка XZ/BIN-прошивок и проверка типа образа |
| `lbconsole` | Реализация CLI (`implement()`), используется из `main.cpp` |

Общие принципы:

- **Асинхронность.** Методы только запускают работу, а результат приходит сигналом (`isPrepareFinished`, `isLinkFinished`, `isInstallFinished`, `finished` и т. п.). Блокирующих `waitForFinished()` / локальных `QEventLoop` в API нет — нужен работающий цикл событий Qt.
- **Владение.** Большинство классов наследуют `QObject` и принимают родителя; `lbupload` владеет своим `LBclient`, `lbstbuild` — своим `lbbuild`, `lbprocess` — своим `LBclient`. Указатель из `getLBclient()` можно использовать только для настройки соединения до `run()`.
- **Один экземпляр на операцию.** `lbupload` и `lbprocess` после сигнала `finished` освобождают внутренний клиент и не предназначены для повторного запуска.
- **Ошибки.** Ошибки асинхронных операций передаются строковым параметром (`error`/`message`) или `QModbusDevice::Error` в сигналах; для `LBclient` проверяйте `error == QModbusDevice::NoError`, так как используются и собственные расширенные коды.

Пример использования `LBclient`:

```cpp
#include <QCoreApplication>
#include <QDebug>
#include "lbclient.h"

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    LBclient client(&app);
    client.setLbConn(LBclient::NotMaintainTCP);
    if (!client.setTCPaddr("127.0.0.1", 502))
        return 1;

    client.setQueryString(QStringList{LBclient::KeyGet,
                                      "sys.devtype", "sys.version"});

    QObject::connect(&client, &LBclient::ExecuteCompletedJson, &app,
        [&app](const QString &, const QJsonObject &obj,
               const QString &msg, QModbusDevice::Error err) {
            if (err == QModbusDevice::NoError)
                qDebug() << obj;
            else
                qWarning() << msg;
            app.quit();
        });

    QObject::connect(&client, &LBclient::lbDisconnect, &app,
        [&app](const QString &, const QString &msg, QModbusDevice::Error err) {
            if (err != QModbusDevice::NoError)
                qWarning() << msg;
            app.quit();
        });

    client.Execute();
    return app.exec();
}
```

Полный справочник по публичным классам, структурам, сигналам и жизненному циклу смотрите в [`docs/API.md`](docs/API.md).

## Архитектура и алгоритмы работы

### C-программа

1. `lbbuild` готовит каталог сборки и копирует C-ресурсы.
2. Компилирует исходник и вспомогательные файлы через `xtensa-esp-elf-gcc`.
3. Архивирует объектные файлы.
4. Линкует образ по linker-скрипту Logic Box с учётом адресов `.text`/`.data`/`.bss`.
5. Считает размеры и формирует `.theader`-образ для загрузки.

### ST-программа

1. `lbstbuild` копирует `resources/lbst/{include,lib}` во временный каталог.
2. Запускает `iec2c -T out -I lib -c -O l <source>`.
3. Проверяет наличие `POUS.h`/`POUS.c` и единственного `PROGRAM`.
4. Генерирует `headers.c` с `theader`/`dheader` и `merged.c` из `POUS.h` + `POUS.c`.
5. Передаёт результат в `lbbuild` с additional include-каталогами ST runtime.

### Загрузка

`lbupload` получает информацию о слотах/программе через `getplace`, собирает и линкует образ под свободные адреса и отправляет его в PLC по протоколу `load`. `uploadall` проходит по программам выбранного хоста из YAML.

## Проверка

Запускать из каталога сборки. На Windows:

```powershell
$env:QT_ASSUME_STDERR_HAS_CONSOLE='1'

.\lbmbc.exe build <path>\01-oscillator.st --compile-only
.\lbmbc.exe build <path>\01-oscillator.c --compile-only
```

Полезные проверки:

- `01-oscillator.st`, `03-snake.st` — полная сборка;
- пользовательский `FUNCTION_BLOCK` + `PROGRAM` — полная сборка;
- `--st` на файле без расширения `.st`;
- `.ST` в верхнем регистре;
- ошибка парсера `iec2c` и файл с двумя `PROGRAM` — ненулевой код возврата и вывод ошибки;
- файл с расширением не `.c`/`.st` без `--st` — ошибка `expected a .c source file`;
- live `upload`/`uploadall` — только при наличии доступного устройства.

## Известные особенности и ограничения

- `--build-dir DIR`: при непустом каталоге сборка завершается ошибкой `build directory is not empty`. Планируется безопасная очистка только известных артефактов `lbmbc` при отсутствии посторонних файлов.
- `--keep-build-dir` действует только на временный каталог по умолчанию (`%TEMP%\lbmbc-build-XXXXXX`).
- Временный ST-каталог: `%TEMP%\lbmbc-st-XXXXXX` (удаляется после завершения сборки).
- В ST-программе допускается ровно один `PROGRAM`.
- `cmake --install` пока не устанавливает `iec2c`; при поставке `lbmbc`/`lbcfg` `iec2c` должен лежать рядом с исполняемыми файлами или в общем `bin/`.
- `cmake --install` устанавливает только библиотеку `lbmbc_lib` и исполняемый файл `lbmbc`, но не заголовки `src/*.h` и не экспортирует CMake-пакет. Для использования API подключайте проект через `add_subdirectory()` или настраивайте include-пути вручную.
- Тулчейн `xtensa-esp-elf` ставится в пользовательский кэш; можно использовать `--toolchain-dir` или системный `PATH`.

## Сторонние компоненты

- [`matiec`](https://github.com/it-npc/matiec) — компилятор IEC 61131-3 (`iec2c`) и ST runtime-библиотека.
- [`yaml-cpp`](https://github.com/kor-ivan/yaml-cpp) — разбор YAML.
- [`xz`](https://github.com/kor-ivan/xz) — работа с XZ-архивами прошивок.
- Qt 6 / Qt 5 — библиотеки Qt.
