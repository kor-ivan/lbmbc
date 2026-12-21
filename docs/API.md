# Программный API `lbmbc_lib`

Справочник по публичному интерфейсу разделяемой библиотеки `lbmbc_lib`, которая собирается вместе с `lbmbc`.

Публичными считаются классы и типы, помеченные `LBMBC_EXPORT` в заголовках каталога `src/`:

- `LBclient` (`src/lbclient.h`)
- `lbtoolchain` (`src/lbtoolchain.h`)
- `lbbuild` (`src/lbbuild.h`)
- `lbstbuild` (`src/lbstbuild.h`)
- `lbupload` (`src/lbupload.h`)
- `lbyaml` (`src/lbyaml.h`)
- `discover` (`src/discover.h`)
- `lbprocess` (`src/lbprocess.h`)
- `FirmwarePackage` (`src/firmwarepackage.h`)
- `lbconsole` (`src/lbconsole.h`)

Остальные заголовки (`lbmodbusclient.h`, `mbclient.h`, `icmp6scanner.h`, `qtyaml.cpp` и т. п.) являются внутренними или вспомогательными: они не экспортируются макросом `LBMBC_EXPORT` и могут меняться без сохранения совместимости.

> API развивается вместе с проектом. Особенно внимательно относитесь к изменениям в `LBclient`: его сигнатуры и состав сигналов согласуются с потребителями библиотеки отдельно.

## Содержание

- [Подключение библиотеки](#подключение-библиотеки)
- [Общие принципы асинхронного API](#общие-принципы-асинхронного-api)
- [`LBclient`](#lbclient)
- [`lbtoolchain`](#lbtoolchain)
- [`lbbuild`](#lbbuild)
- [`lbstbuild`](#lbstbuild)
- [`lbupload`](#lbupload)
- [`lbyaml`](#lbyaml)
- [`discover`](#discover)
- [`lbprocess`](#lbprocess)
- [`FirmwarePackage`](#firmwarepackage)
- [`lbconsole`](#lbconsole)
- [Ограничения и особенности](#ограничения-и-особенности)

## Подключение библиотеки

При сборке в составе другого CMake-проекта подключите каталог с `lbmbc` и свяжитесь с целью `lbmbc_lib`:

```cmake
add_subdirectory(path/to/lbmbc)
target_link_libraries(my_target PRIVATE lbmbc_lib)
```

Цель `lbmbc_lib` публично передаёт потребителю:

- include-каталог `src/` и каталог сборки (там генерируется `version.h`);
- зависимости Qt (`Core`, `Network`, `SerialBus`, `SerialPort`, `Concurrent`) и `yaml-cpp`.

Подключайте заголовки по имени:

```cpp
#include "lbclient.h"
#include "lbyaml.h"
#include "lbtoolchain.h"
```

На Windows библиотека собирается как `liblbmbc.dll` с импортной библиотекой `liblbmbc.dll.a`; на Linux — как `liblbmbc.so` (имя задаётся свойствами `OUTPUT_NAME`/`PREFIX` цели `lbmbc_lib`).

Текущая команда `cmake --install` устанавливает только саму библиотеку и исполняемый файл `lbmbc`, но не устанавливает заголовки `src/*.h` и не экспортирует CMake-пакет. Для внешнего проекта используйте `add_subdirectory()` либо самостоятельно подключите заголовки и зависимости.

## Общие принципы асинхронного API

- **Цикл событий обязателен.** Длительные операции (сборка, запуск `gcc`/`iec2c`, установка тулчейна, Modbus-запросы, сканирование) выполняются через `QProcess`, `QNetworkAccessManager` и Qt Serial Bus. Результат приходит сигналом; блокирующих `waitForFinished()` и вложенных `QEventLoop` в API нет. Перед завершением приложения нужно дать циклу событий обработать сигналы.
- **Методы запуска.** Публичные слоты и методы вроде `prepare()`, `probe()`, `link()`, `install()`, `verify()`, `remove()`, `run()`, `execute()`, `Execute()` только стартуют операцию. Успех или ошибка сообщаются сигналом.
- **Один экземпляр — одна операция.** Большинство объектов рассчитано на один жизненный цикл. Для повторной операции создавайте новый объект, если в описании класса явно не сказано иное.
- **Владение.** Все классы, кроме `FirmwarePackage`, наследуют `QObject`; у большинства конструктор принимает `QObject *parent` (исключение — `lbconsole`, который принимает `QCoreApplication *a`). Внутренние объекты (`lbupload` → `LBclient`, `lbstbuild` → `lbbuild`, `lbprocess` → `LBclient`) принадлежат родительскому классу. Указатели, возвращаемые `getLBclient()`, являются заимствованными: используйте их только для настройки до запуска.
- **Ошибки.** Для асинхронных операций ошибка передаётся строковым параметром (`error` или `message` — в зависимости от сигнала) либо значением `QModbusDevice::Error` в терминальном сигнале. В `LBclient` проверяйте `error == QModbusDevice::NoError`: кроме стандартных ошибок Qt используются собственные расширенные коды (SHA-контроль, разбор JSON/YAML, ошибка конфигурации и т. п.).
- **Метатипы.** `lbtoolchain::status`, `lbbuild::sizes` и `lbbuild::image` объявлены через `Q_DECLARE_METATYPE` и регистрируются в конструкторах соответствующих классов. При передаче остальных типов через queued-соединения между потоками убедитесь, что метатип зарегистрирован.

## `LBclient`

`src/lbclient.h`

Высокоуровневый асинхронный клиент Logic Box. Работает поверх Modbus TCP или Modbus RTU, формирует запросы Logic Box, проверяет SHA-256 ответа, разбирает JSON, выполняет команды, OTA, чтение конфигурации и загрузку программ.

### Перечисления и константы

```cpp
enum lbConnection {
    NotMaintainTCP,
    MaintainTCP
};
```

- `NotMaintainTCP` — после завершения операции соединение закрывается; это режим по умолчанию.
- `MaintainTCP` — соединение остаётся открытым для серии операций (используется, например, в `lbupload` и `lbprocess`).

```cpp
enum DebugMaskBit {
    none              = 0,
    DebugResponseText = 1 << 0,  // текстовое представление запросов/ответов
    DebugResponseHex  = 1 << 1,  // hex-дамп запросов/ответов
    DebugResultsDiag  = 1 << 2,  // диагностика результатов
    DebugFullStats    = 1 << 3   // SHA-256, byteCount, lenCount
};
```

Строковые константы команд (все имеют тип `static const QString`):

| Константа | Значение | Назначение |
|---|---|---|
| `KeyGet` | `"get"` | Чтение переменных и системных параметров |
| `KeySet` | `"set"` | Запись переменных |
| `KeyForse` | `"force"` | Принудительная установка (имя константы с опечаткой сохранено) |
| `KeyUnforse` | `"unforce"` | Снятие принудительной установки |
| `KeyRestart` | `"restart"` | Перезапуск |
| `KeySettime` | `"settime"` | Установка времени |
| `KeyStats` | `"stats"` | Статистика |
| `KeyGetconf` | `"getconf"` | Получение конфигурации |
| `KeyConf` | `"conf"` | Применение конфигурации из YAML |
| `KeyOta` | `"ota"` | Обновление прошивки |
| `KeyFboot` | `"fboot"` | Загрузка fboot |
| `KeyNofboot` | `"nofboot"` | Удаление fboot |
| `KeyLog` | `"log"` | Чтение лога |
| `KeyFsformat` | `"fsformat"` | Форматирование файловой системы |
| `KeyGetplace` | `"getplace"` | Получение адресов/размеров программы (внутренний сценарий загрузки) |
| `KeyLoad` | `"load"` | Загрузка образа (внутренний сценарий загрузки) |
| `KeyProg` | `"plcprog"` | Фиксация программы (внутренний сценарий загрузки) |

### Структуры

```cpp
struct place {
    quint32 progn = 0;
    quint32 text  = 0x488;
    quint32 data  = 0x1d0;
    quint32 bss   = 0x48;
};
```

Служебное описание размещения программы в памяти PLC, используемое при формировании команды `getplace`.

```cpp
struct program {
    quint32 progn       = 0;
    quint32 textsz      = 0;
    quint32 datasz      = 0;
    quint32 bsssz       = 0;
    quint32 textOffset  = 0;
    quint32 text        = 0;
    quint32 data        = 0;
    quint32 bss         = 0;
    QByteArray textSha;          // SHA-256 образа .text, 32 байта
    QByteArray dataSha;          // SHA-256 образа .data, 32 байта
};
```

Результат операции `getplace`: размеры сегментов, адреса, смещение `.text` и контрольные суммы уже загруженной программы. Передаётся сигналом `isGetPlaceFinished()`.

### Конструкторы

| Конструктор | Описание |
|---|---|
| `explicit LBclient(QObject *parent)` | Пустой клиент; транспорт настраивается позже. |
| `explicit LBclient(QObject *parent, const QStringList postArg, lbConnection conn = NotMaintainTCP)` | Создаёт клиент и сразу задаёт одну команду через `setQueryString(postArg)`. `postArg[0]` — имя команды, остальные элементы — её аргументы. |
| `explicit LBclient(QObject *parent, const std::initializer_list<QStringList> postArg, lbConnection conn = NotMaintainTCP)` | То же для нескольких команд, например `{{"get", "sys.ipaddr"}, {"getconf"}}`. |

Во всех случаях `Execute()` нужно вызвать отдельно после настройки транспорта. Если конструктор со списком аргументов задаёт только одну команду, используйте вариант с `QStringList`.

### Методы

#### Транспорт и конфигурация

| Метод | Описание |
|---|---|
| `bool setTCPaddr(const QString addr, const int port, const QString iface = "")` | Настраивает Modbus TCP (пересоздавая транспорт). `addr` — IPv4 или IPv6-литерал; для любого IPv6-адреса обязателен `iface` (индекс/имя интерфейса, подставляется как scope-id `%25<iface>`). Возвращает `false` при неверном адресе или отсутствии `iface` для IPv6. |
| `bool setSerialAddr(const QString &portName, const int addr, int baudRate = 9600, int dataBits = 8, int parity = false, int stopBits = 1)` | Настраивает Modbus RTU: последовательный порт, адрес slave (`addr`), скорость, биты данных, чётность (`QSerialPort::Parity`: 0/2/3), стоп-биты. Возвращает `true` после создания RTU-клиента. |
| `void setlbHost(const QString host, const QString filename, const QString iface = "")` | Загружает YAML (`conf.yml`) и выбирает хост `host`. Для TCP-клиента берёт `macaddr` из `slot-1` и вызывает `setTCPaddr()` с IPv6 EUI-64. Если уже настроен RTU-клиент, читает `modbus_server.rtu_addr` и `rs485` и при отличии от текущих параметров эмитирует `newRtuSettings()`. Ошибки YAML/адреса выставляются как ошибка устройства. |
| `void setLbConn(lbConnection newLbConn)` | Переключает режим соединения (`NotMaintainTCP`/`MaintainTCP`). |
| `void lbDisconnectDevice()` | Принудительно закрывает текущее соединение. |

#### Команды и выполнение

| Метод | Описание |
|---|---|
| `void setQueryString(const QStringList qstr)` | Заменяет текущую команду. Первый элемент — команда (например, `"get"`), остальные — аргументы. Элементы раскрываются через `lbyaml::expandVar()` (поддерживаются диапазоны вида `di0..15`). В строке команды можно указать слоты через `/`, например `"ota/1"`. |
| `void setQueryString(const std::initializer_list<QStringList> qstr_list)` | Задаёт несколько команд в одном запросе: каждый внутренний `QStringList` — отдельная команда. |
| `void Execute()` | Запускает выполнение подготовленного запроса. Если транспорт не настроен, эмитирует `lbDisconnect()` с `ConfigurationError`. Если у устройства уже есть ошибка, операция завершается через `lbDisconnect()`. Не вызывайте повторно до завершения предыдущей операции. |
| `void setTimeOut(const int t)` | Задаёт таймаут между запросами в миллисекундах, допустимый диапазон `100..10000`. При выходе из диапазона выставляет ошибку устройства `lbConfError` и удаляет таймер. Транспорт должен быть уже настроен. |
| `void setCustomTimeout(int newCustomTimeout)` | Переопределяет таймаут Modbus в миллисекундах для последующих операций. `0` — использовать штатный таймаут выбранной команды. |
| `void setCustomAddr(const int newAddr)` | Меняет адрес Modbus-slave (допустимо `1..254`), используется в RTU-сканировании. |
| `void setSlot(const QStringList slot)` | Задаёт список слотов PLC (строки преобразуются в числа). Если первый элемент равен `0`, список очищается. |
| `void setSlot(const qsizetype slot)` | Задаёт один слот; `0` очищает список. |
| `void setOtaFilename(const QString path)` | Подготавливает прошивку через `FirmwarePackage::prepare()` (в том числе распаковывает `.xz`) и открывает её для команды `ota`/`fboot`. Пустая строка освобождает временный файл и сбрасывает ошибку устройства. |
| `void setMaxOtaTimeOutCount(const int newMaxOtc)` | Задаёт максимальное число повторных ожиданий OTA (`0..10`) для последующих операций. |
| `void setDebugMask(int mask)` | Устанавливает битовую маску `DebugMaskBit` для диагностического вывода. |

#### Состояние и утилиты

| Метод | Описание |
|---|---|
| `QModbusDevice::Error getlbDeviceError()` | Текущая ошибка транспорта/устройства. Вызывайте после настройки соединения. |
| `QString getlbDeviceMessage()` | Текстовое описание текущей ошибки/сообщения устройства. |
| `QString getlbKey()` | Текущая базовая команда (например, `"get"`, `"ota"`). |
| `QList<QStringList> getQueryString() const` | Текущий список команд запроса. |
| `bool getMulpipleRequest() const` | `true`, если последний JSON-ответ содержал несколько корневых ключей (имя метода с опечаткой сохранено). |
| `static QString printResponse(const QModbusResponse localMbResponse, int index, DebugMaskBit mask)` | Форматирует ответ для диагностики. Возвращает пустую строку, если не задан ни `DebugResponseText`, ни `DebugResponseHex`. |
| `static QString printRequest(const QModbusRequest localMbRequest, int index, DebugMaskBit mask)` | Аналогично форматирует запрос. |

### Сигналы

| Сигнал | Когда возникает |
|---|---|
| `void ExecuteCompleted(const QString &lbhost, const QStringList &result, const QString &message, QModbusDevice::Error error)` | Результат обычной команды (`get`, `set`, `stats` и др.) в виде списка строк, а также прогресс `ota`/`fboot` (номер пакета, процент, единица). Может эмитироваться и при ошибке Modbus-ответа — проверяйте `error`. |
| `void ExecuteCompletedJson(const QString &lbhost, const QJsonObject &Qjo, const QString &message, QModbusDevice::Error error)` | Полный JSON-ответ. Для `getconf` объект нормализуется к виду, пригодному для `lbyaml`/YAML. |
| `void ExecuteCompletedStr(const QString &lbstr, const QString &message, QModbusDevice::Error error)` | Строковые данные: части лога, прогресс OTA/fboot, диагностические сообщения. |
| `void ExecuteFinished(const QString &message, QModbusDevice::Error error)` | Терминальный сигнал для специальных алгоритмов (`conf`, `ota`, `log`, `load`, `plcprog` и т. п.) в режиме `MaintainTCP`. |
| `void lbDisconnect(const QString &lbhost, const QString &message, QModbusDevice::Error error)` | Соединение закрыто. В режиме `NotMaintainTCP` это также терминальный сигнал после выполнения команды. При ошибке `error != QModbusDevice::NoError`. |
| `void lbConnected(const QString &lbhost)` | Соединение установлено перед отправкой запросов. |
| `void lbDebugMessage(const QString &message)` | Диагностическая строка, сформированная согласно `debugMask`. |
| `void newRtuSettings(int addr, int baudRate, int dataBits, int parity, int stopBits)` | Новые RTU-параметры из YAML при активном RTU-клиенте (`setlbHost()`). |
| `void isGetPlaceFinished(const LBclient::program &prg, const QString &message, QModbusDevice::Error error)` | Результат внутренней операции `getplace` (используется `lbupload`). |

### Жизненный цикл

1. Настройте транспорт: `setTCPaddr()`, `setSerialAddr()` или `setlbHost()`.
2. При необходимости задайте таймаут, слот, файл прошивки и подключите сигналы.
3. Задайте команду: `setQueryString()` (или конструктором со списком аргументов).
4. Вызовите `Execute()`.
5. Обработайте `ExecuteCompleted*` и терминальный сигнал:
   - для обычных команд в `NotMaintainTCP` после ответа закрывается соединение и приходит `lbDisconnect()`;
   - в `MaintainTCP` соединение остаётся открытым, а для специальных операций приходит `ExecuteFinished()`;
   - при ошибке соединения приходит `lbDisconnect()` с ненулевым `error` (а для ответов Modbus с ошибкой также могут приходить `ExecuteCompleted*` с тем же `error`).

## `lbtoolchain`

`src/lbtoolchain.h`

Управление кросс-компилятором `xtensa-esp-elf`. Версия, URL, SHA-256 и требуемая версия `gcc` берутся из ресурса `:/lbtoolchain/toolchain.json`; поддерживаются платформы `win64` и `linux-x86_64`. Тулчейн устанавливается в пользовательский кэш и не попадает в репозиторий.

### Типы

```cpp
struct status {
    bool    installed = false;
    QString version;      // версия из toolchain.json
    QString gccVersion;   // фактическая версия gcc после verify()
    QString binDir;
    QString error;
};

struct request {
    QString fromFile;     // локальный архив (--from)
    QString url;          // альтернативный URL (--url)
    bool    keepArchive = false; // сохранить скачанный архив в кэше
};

enum class Stage {
    Idle,
    Checking,
    Downloading,
    Hashing,
    Unpacking,
    Validating,
    Committing,
    Done,
    Failed
};
```

`Stage` зарегистрирован через `Q_ENUM(Stage)`.

### Статические методы

| Метод | Описание |
|---|---|
| `static QString version()` | Закреплённая версия тулчейна из `toolchain.json`. |
| `static QString gccNeed()` | Требуемая версия `gcc` (проверяется по `--version`). |
| `static QString cacheRoot()` | Корневой каталог кэша тулчейнов в пользовательском каталоге приложения. |
| `static QString installDir()` | Каталог установленной версии внутри кэша. |
| `static QString binDir()` | Каталог `bin` установленного `xtensa-esp32s3-elf` тулчейна. |
| `static QString archivePath()` | Путь к кэшированному архиву тулчейна для текущей платформы. |
| `static bool isInstalled()` | Дешёвая проверка: есть маркер `.installed.json` и файл `xtensa-esp32s3-elf-gcc` в кэше. Не запускает процесс и не проверяет версию — для строгой проверки используйте `verify()`. |
| `static QString resolve(const QString &explicitDir = {}, QString *err = nullptr)` | Находит каталог `bin` тулчейна в порядке: `explicitDir` → переменная окружения `LB_TOOLCHAIN_DIR` → управляемый кэш → `~/.espressif/tools/xtensa-esp-elf` → `PATH`. В `explicitDir` и `LB_TOOLCHAIN_DIR` можно передать сам `bin/`, корень `xtensa-esp-elf/` или корень распакованного архива. При ошибке возвращает пустую строку и заполняет `*err`. |
| `static QString gccPath(const QString &bin, const QString &arch)` | Возвращает путь к `<arch>-gcc` в каталоге `bin` (с `.exe` на Windows). |

### Методы и слоты

| Метод | Описание |
|---|---|
| `explicit lbtoolchain(QObject *parent = nullptr)` | Создаёт объект и регистрирует метатип `lbtoolchain::status`. |
| `bool isBusy() const` | `true`, пока выполняется `install()` или `verify()`. |
| `void install(const lbtoolchain::request &req)` | Запускает установку. Если `fromFile` и `url` пусты и `isInstalled()` истинно, сразу завершается успехом. С `fromFile` проверяет SHA-256 локального архива; с `url` скачивает архив, проверяет SHA-256 и распаковывает; без них использует URL из `toolchain.json`. После распаковки проверяет наличие `gcc` и его версию, затем атомарно перемещает каталог в кэш. |
| `void verify()` | Проверяет наличие `xtensa-esp32s3-elf-gcc` в кэше и запускает его `--version`, сравнивая версию с `gccNeed()`. Результат — `isVerifyFinished()`. |
| `void remove()` | Удаляет каталог установленной версии и (если тот опустел) `cacheRoot()`. Не трогает настройки приложения. Результат — `isRemoveFinished()`. |

Во время `install()` стадии идут в порядке: `Checking` → (`Downloading` или `Hashing`) → `Unpacking` → `Validating` → `Committing` → `Done`/`Failed`.

### Сигналы

| Сигнал | Описание |
|---|---|
| `void stageChanged(lbtoolchain::Stage stage)` | Смена стадии установки. |
| `void progress(qint64 received, qint64 total)` | Прогресс скачивания или чтения локального архива (байты). |
| `void isInstallFinished(bool ok, const QString &error)` | Завершение `install()`. При ошибке `error` содержит причину. |
| `void isVerifyFinished(const lbtoolchain::status &status)` | Результат `verify()`: `installed`, версии, `binDir`, `error`. |
| `void isRemoveFinished(bool ok, const QString &path, const QString &error)` | Результат `remove()`; `path` — каталог, который пытались удалить. |

Все терминальные сигналы откладываются через `QTimer::singleShot(0)` и приходят из цикла событий. При попытке запустить операцию во время другой активной операции возвращается ошибка `"toolchain is busy"` (через соответствующий сигнал).

## `lbbuild`

`src/lbbuild.h`

Асинхронная сборка C-программы для Logic Box без `make` и Perl. Все необходимые заголовки, `headers.c`, `lbyield.c` и шаблоны линкер-скриптов встроены в ресурсы `:/lbbuild/...`.

### Типы

```cpp
struct request {
    QString   sourceFile;         // пользовательский .c
    QString   arch;               // esp32s3 (по умолчанию) / esp32 / полный triple
    QString   toolchainDir;       // необязательный bin-каталог тулчейна
    QString   buildDir;           // необязательный каталог сборки (должен быть пуст)
    bool      keepBuildDir = false;
    QString   headersSource;      // необязательный свой headers.c
    QStringList extraIncludeDirs; // дополнительные -I
};

struct sizes {
    quint32 text = 0;
    quint32 data = 0;
    quint32 bss  = 0;
};

struct image {
    QByteArray text;             // дополнен нулями до sizes.text
    QByteArray data;             // дополнен нулями до sizes.data
    sizes      sz;
    quint32    textOffset = 0;
    quint32    textAddr   = 0;
    quint32    dataAddr   = 0;
    quint32    bssAddr    = 0;
    QByteArray textSha;          // 32 байта, SHA-256 дополненного образа
    QByteArray dataSha;          // 32 байта
};

enum class Stage {
    Idle,
    Resolving,
    Compiling,
    Archiving,
    Linking,
    Measuring,
    Done,
    Failed
};
```

Особенности `request`:

- `sourceFile` должен иметь расширение `.c` (без учёта регистра) и существовать.
- `arch`: пустая строка означает `esp32s3`. Допустимые значения и алиасы — см. `normalizeArch()`.
- `buildDir`: если каталог существует, он должен быть пустым; иначе `prepare()` завершается ошибкой `build directory is not empty`. Если `buildDir` пуст, создаётся временный каталог `lbmbc-build-XXXXXX`, удаляемый после завершения (кроме случая `keepBuildDir == true`).
- `headersSource` заменяет встроенный `headers.c` (используется ST-пайплайном).
- `extraIncludeDirs` добавляются к флагам компилятора как `-I<dir>`.

### Методы

| Метод | Описание |
|---|---|
| `explicit lbbuild(QObject *parent = nullptr)` | Создаёт сборщик и регистрирует метатипы `sizes` и `image`. |
| `bool isBusy() const` | `true`, пока выполняется `prepare()`, `probe()` или `link()`. |
| `QString buildDir() const` | Текущий каталог сборки (после успешного разрешения пути). |
| `QString arch() const` | Нормализованный triple архитектуры (по умолчанию `xtensa-esp32s3-elf`). |
| `static QString normalizeArch(const QString &arch)` | Приводит `esp32s3`, `lb241`, `bcbase3`, `xtensa-esp32s3-elf` к `xtensa-esp32s3-elf`; `esp32`, `lb340`, `xtensa-esp32-elf` — к `xtensa-esp32-elf`. Пустая строка означает `esp32s3`. Для неподдерживаемого значения возвращает пустую строку. |
| `void prepare(const lbbuild::request &req)` | Слот. Проверяет исходник, архитектуру, тулчейн, готовит каталог сборки и встроенные файлы, компилирует `headers.c`, `lbyield.c` и пользовательский `.c`, удаляет лишние секции через `objcopy` и собирает `objs.a` через `ar`. Результат — `isPrepareFinished()`. |
| `void probe()` | Слот. Требует успешного `prepare()`. Линкует с фиктивными адресами и читает размеры `.text`/`.data`/`.bss` из `map.txt`, выравнивая их (`.text` — по 4 байта, `.data`/`.bss` — по 8 байт). Результат — `isProbeFinished()`. |
| `void link(quint32 textAddr, quint32 dataAddr, quint32 bssAddr, quint32 textOffset, quint32 textExtra = 0)` | Слот. Требует успешного `probe()`. Линкует по реальным адресам из `getplace`, формирует `text.bin`/`data.bin`, дополняет их нулями до зарезервированных размеров и считает SHA-256. `textExtra` добавляет резерв к `.text` (используется для обхода ограничения изменения размера программы). Результат — `isLinkFinished()`. |

Если `prepare()`, `probe()` или `link()` вызваны во время активной операции, соответствующий сигнал завершения приходит с ошибкой `"build is busy"`. Вызов `probe()` без `prepare()` даёт ошибку `"prepare() must be called first"`, `link()` без `probe()` — `"probe() must be called first"`.

### Сигналы

| Сигнал | Описание |
|---|---|
| `void stageChanged(lbbuild::Stage stage)` | Текущая стадия сборки. |
| `void outputLine(const QString &line)` | Строки вывода компилятора/линкера (предупреждения и информационные сообщения). Диагностика упавшего процесса приходит в тексте ошибки терминального сигнала. |
| `void isPrepareFinished(bool ok, const QString &error)` | Завершение `prepare()`. |
| `void isProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error)` | Завершение `probe()`; при успехе содержит размеры сегментов. |
| `void isLinkFinished(bool ok, const lbbuild::image &img, const QString &error)` | Завершение `link()`; при успехе содержит готовый образ и SHA-256. |

## `lbstbuild`

`src/lbstbuild.h`

Обёртка над `lbbuild` для IEC 61131-3 Structured Text. Наследует те же типы запроса/результата (`lbbuild::request`, `lbbuild::sizes`, `lbbuild::image`, `lbbuild::Stage`) и сигналы, но перед C-сборкой выполняет:

1. копирование runtime-ресурсов `:/lbst/include` и `:/lbst/lib` во временный каталог `lbmbc-st-XXXXXX`;
2. запуск `iec2c -T out -I lib -c -O l <source>`;
3. проверку наличия `POUS.h`/`POUS.c` и ровно одного `PROGRAM` в `POUS.h`;
4. генерацию `headers.c` с `theader`/`dheader` и `merged.c` из `POUS.h` + `POUS.c`;
5. вызов `lbbuild::prepare()` для `merged.c` с дополнительными include-каталогами ST runtime.

### Методы

| Метод | Описание |
|---|---|
| `explicit lbstbuild(QObject *parent = nullptr)` | Создаёт внутренний `lbbuild` и пробрасывает его сигналы. |
| `bool isBusy() const` | `true` во время работы `iec2c` или внутреннего `lbbuild`. |
| `QString buildDir() const` | Каталог сборки внутреннего `lbbuild`. |
| `QString arch() const` | Нормализованный triple архитектуры. |
| `void prepare(const lbbuild::request &req)` | Слот. Запускает ST-пайплайн; `sourceFile` может иметь любое расширение (выбор ST-режима — на стороне вызывающего). Поля `headersSource` и `extraIncludeDirs` из `req` перезаписываются сгенерированными ST-файлами. Успешный `isPrepareFinished()` означает, что `iec2c` отработал, а `merged.c` скомпилирован и заархивирован. |
| `void probe()` | Слот. Пробрасывает вызов внутреннему `lbbuild::probe()`. |
| `void link(quint32 textAddr, quint32 dataAddr, quint32 bssAddr, quint32 textOffset, quint32 textExtra = 0)` | Слот. Пробрасывает вызов внутреннему `lbbuild::link()`. |

### Сигналы

Сигналы полностью совпадают с `lbbuild`:

- `stageChanged(lbbuild::Stage)`
- `outputLine(const QString &)`
- `isPrepareFinished(bool ok, const QString &error)`
- `isProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error)`
- `isLinkFinished(bool ok, const lbbuild::image &img, const QString &error)`

### Поиск `iec2c`

`lbstbuild` ищет `iec2c` в порядке:

1. переменная окружения `LBMBC_IEC2C` (файл или каталог);
2. каталог рядом с исполняемым файлом приложения (`lbmbc`);
3. путь `LBMBC_IEC2C_PATH`, заданный при сборке CMake;
4. `QStandardPaths::findExecutable("iec2c")`, то есть `PATH`.

Если `iec2c` не найден или завершился с ошибкой, приходит `isPrepareFinished(false, error)` с текстом ошибки и выводом `iec2c`.

## `lbupload`

`src/lbupload.h`

Высокоуровневый сценарий `build` / `upload` / `uploadall`. Объединяет выбор исходника и архитектуры (в том числе из YAML), выбор C- или ST-сборщика, получение адресов через `getplace`, линковку, проверку SHA-256 и загрузку образа в PLC.

### Типы

```cpp
enum class Mode {
    Build,
    Upload,
    UploadAll
};

struct request {
    QString sourceFile;      // пусто — взять progN/file из YAML
    QString arch;            // пусто — из YAML или esp32s3
    QString toolchainDir;
    QString buildDir;
    bool    keepBuildDir = false;
    bool    compileOnly = false;
    bool    st = false;      // принудительно считать исходник ST
    QString prog;            // номер программы (строка), пусто — 0
    QString yamlFile;        // путь к conf.yml
    QString yamlHost;        // имя PLC в YAML
    QString progPath;        // база для относительных путей progN/file
};
```

### Методы

| Метод | Описание |
|---|---|
| `explicit lbupload(QObject *parent = nullptr)` | Создаёт объект и внутренний `LBclient` в режиме `MaintainTCP` с предварительно заданной командой `getplace`. |
| `LBclient *getLBclient() const` | Возвращает заимствованный указатель на внутренний клиент. Используйте **до** `run()` только для настройки соединения (`setTCPaddr`, `setSerialAddr`, `setlbHost`, `setTimeOut`, `setDebugMask`, подключение сигналов отладки). Не вызывайте `Execute()` и не меняйте строку запроса — этим управляет `lbupload`. |
| `void setProgPath(const QString &path)` | Задаёт базовый каталог для относительных путей `progN/file` из YAML (совместимость со старым API). |
| `void run(Mode mode, const lbupload::request &req)` | Запускает асинхронный сценарий. `Build` собирает и измеряет программу (при `compileOnly` останавливается после `prepare()`), `Upload` дополнительно загружает одну программу, `UploadAll` последовательно загружает программы выбранного хоста из YAML. Результат — `finished(code)`. |

### Особенности `run()`

- **Выбор исходника.** Если `req.sourceFile` пуст, загружается YAML `req.yamlFile`, выбирается хост `req.yamlHost`, номер программы `req.prog` и путь через `lbyaml::getProg()`. Если при этом пуст `req.arch`, архитектура определяется через `lbyaml::getArch()` (ошибка определения завершает сценарий). Если `req.sourceFile` задан явно, пустой `req.arch` означает `esp32s3`.
- **ST-режим.** Включается для расширения `.st` (без учёта регистра) или принудительно флагом `req.st`.
- **`compileOnly`.** Учитывается только в режиме `Build`; для `Upload`/`UploadAll` игнорируется.
- **`UploadAll`.** Если `req.prog` пуст, выбираются все включённые (`enable`) программы из `taskN`/`on_stop` выбранного хоста без дублей; выключенные пропускаются с сообщением. Если `req.prog` задан, это список номеров через `/` (например, `1/3/7`). При ненулевом `buildDir` для каждой программы используется подкаталог `progN`. При ошибке загрузка останавливается и `finished()` получает ненулевой код.
- **Загрузка (`Upload`).** Сначала выполняется сборка и `probe()`, затем через `getplace` запрашиваются адреса и размеры, выполняется `link()` с реальными адресами, проверяются SHA-256. Если SHA-256 совпадают с уже загруженной программой PLC, загрузка пропускается (`already uploaded`). Если PLC вернул SHA-256 и они отличаются, один раз применяется обход `same_size_workaround` с резервом `+4` байта к `.text`. Затем образ отправляется командами `load` и `plcprog`.
- **Одноразовость.** После `finished()` внутренние сборщик, YAML и `LBclient` освобождаются. Не переиспользуйте один экземпляр `lbupload` для следующего `run()` — создавайте новый.

### Сигналы

| Сигнал | Описание |
|---|---|
| `void outputLine(const QString &line)` | Строки журнала сборки/загрузки (`building`, `arch`, `compiling...`, размеры, статус, ошибки). |
| `void finished(int code)` | Терминальный сигнал; `0` — успех, ненулевой код — ошибка. Эмитируется один раз после завершения сценария. |

## `lbyaml`

`src/lbyaml.h`

Разбор и сопровождение конфигурации Logic Box (`conf.yml`). Поддерживает выбор хоста, преобразование YAML ↔ JSON, извлечение переменных, задач, программ, архитектуры и RTU-настроек.

### Перечисления и структуры

```cpp
enum YamlMode {
    file,
    data
};

enum outputFormat {
    raw,
    retainY
};
```

```cpp
struct lbvar {
    QList<QStringList> var;
    QList<QStringList> var_out;
    bool    multisource = false;
    bool    retain = false;
    QString init;
};

struct lbvarstat {
    int quantity = 0;
    QStringList mustMultisource;
    QStringList handlingVar;
    QStringList noaddedForte;
};

struct lbhost {
    QString mac;
    int line;
};

struct progstr {
    quint32 num = 0;
    bool    enable = false;
    QString path;
};

struct tasks {
    quint32 period = 0;
    quint32 maxrun = 0;
    progstr prg;
};
```

`static constexpr quint32 OnStopTaskKey = 0xFFFFFFFFu` — ключ задачи `on_stop` в `getTasks()`.

### Конструктор и ошибки

| Метод | Описание |
|---|---|
| `explicit lbyaml(const QString filename, YamlMode mode = file, QObject *parent = nullptr)` | Загружает YAML из файла (`file`) или из строки (`data`). Ошибки открытия/парсинга не выбрасываются: они сохраняются в `getErr()` и дублируются в `qDebug()`. Проверяйте `getErr() == lbyaml::NoError` перед дальнейшей работой. |
| `void setConfig(const QString filename, YamlMode mode = file)` | Повторно загружает конфигурацию из файла или строки. |
| `QString getErr() const` | Текущая ошибка или `lbyaml::NoError`. |
| `static const QString NoError` | Строка `"No error"`. |

### Хост и JSON/YAML

| Метод | Описание |
|---|---|
| `void setlbhost(QString h)` | Выбирает хост для последующих операций (`getlbJson`, `getArch`, `getProg`, `getVarStat`, `getRtuSettings`, `getTasks` и др.). |
| `QString getlbhost() const` | Возвращает выбранный хост. |
| `QByteArray getlbJson()` | Преобразует узел выбранного хоста в компактный JSON. При наличии `slot-1` в верхний уровень добавляется поле `"hostname"`. |
| `QJsonObject getlbJsonObject()` | То же в виде `QJsonObject`. |
| `static void printlbconf(const QJsonObject &kqbo)` | Печатает JSON в виде YAML в `stdout`. |
| `static QString getlbconf(const QJsonObject &kqbo, outputFormat f = raw, const int maxLevelYamlObject = 2, const YAML::EmitterStyle::value styleYamlArray = YAML::EmitterStyle::Flow)` | Преобразует JSON в строку YAML. `retainY` нормализует одиночный массив `retain` к строке `"y"`. `maxLevelYamlObject` задаёт глубину, после которой вложенные объекты выводятся flow-стилем; `styleYamlArray` — стиль массивов. |
| `QString getFormattedYaml(outputFormat f = raw)` | Возвращает отформатированный YAML для выбранного хоста (через `getlbJsonObject()`/`getlbconf()`). |

### MAC и IPv6

| Метод | Описание |
|---|---|
| `static bool isValidMacAddress(const QString &mac)` | Проверяет формат `AA:BB:CC:DD:EE:FF` или `AABBCCDDEEFF` (без учёта регистра). |
| `static QString MacToIPv6(QString mac)` | Строит link-local IPv6-адрес EUI-64 (`fe80::...`) из MAC: инвертирует бит U/L и вставляет `ff:fe`. Для неверного MAC возвращает пустую строку. |
| `QString getlbmac(const QJsonObject &kqbo)` | Извлекает `slot-1.macaddr` из JSON; если поля нет — возвращает `"empty"`. |
| `QString getIPv6fromYaml()` | Возвращает IPv6 для MAC выбранного хоста (см. `getlbmac()` и `MacToIPv6()`). |

### Файлы программ и архитектура

| Метод | Описание |
|---|---|
| `void setProgPath(const QString &path)` | Задаёт базовый каталог для относительных путей `progN/file`. Пустая строка означает каталог приложения (`QCoreApplication::applicationDirPath()`); если он недоступен — текущий каталог. |
| `QString getProgPath() const` | Текущее значение базового каталога. |
| `QString getArch(QString *error = nullptr) const` | Определяет архитектуру по атрибуту `module` в слотах выбранного хоста: `LB340*` → `esp32`, `LB241*` или `bcbase*` → `esp32s3`. Если найдены оба типа — ошибка несовместимости; если ни одного — ошибка определения. Пустая строка и текст ошибки в `*error`. |
| `QString getProg(int num, QString *error = nullptr) const` | Ищет `prog<num>` в секциях `taskN` и `on_stop` выбранного хоста, проверяет наличие `file` и конфликты одинаковых определений и возвращает абсолютный нормализованный путь. При ошибке — пустая строка и текст в `*error`. Номер отрицательный считается ошибкой. |

### Хосты, переменные и задачи

| Метод | Описание |
|---|---|
| `QMultiMap<QString, QString> getallhost()` | Возвращает пары «имя хоста → MAC-адрес» для всех хостов верхнего уровня. |
| `QMultiMap<QString, lbhost> getallhostline()` | Возвращает хосты с MAC и номером строки (`YAML::Mark::line`). |
| `static QStringList expandVar(const QString &key, bool *point = nullptr)` | Раскрывает диапазоны переменных: `di0..15` → `di0, di1, ... di15`; для битовой записи `mw0.0..15` возвращает базовое имя `mw0` и устанавливает `*point = true`. Если диапазонов нет, возвращает исходный ключ. |
| `lbvarstat getVarStat()` | Разбирает секции `var`/`var_out` выбранного хоста в `lbVarMap` и возвращает статистику: количество переменных, `mustMultisource`, `handlingVar`, `noaddedForte`. После вызова `getLbVarMap()` содержит разобранные переменные. |
| `QMap<QString, lbvar> getLbVarMap() const` | Возвращает накопленную карту переменных (заполняется `getVarStat()`). |
| `void implementLbVarMap(const QMap<QString, lbyaml::lbvar> &updatedMap)` | Применяет изменения переменных к выбранному хосту в памяти: записывает/удаляет `multisource` и `retain` (`"y"`), сохраняет существующий `init` или добавляет `"0"`, удаляет переменную без опций и пустую секцию `var`. Файл на диске не изменяется — для получения текста используйте `getFormattedYaml()`. |
| `QMap<quint32, QList<tasks>> getTasks()` | Разбирает `taskN` и `on_stop` выбранного хоста. Ключ — номер задачи, для `on_stop` — `OnStopTaskKey`. Длительности `period`/`maxrun` понимают единицы `ms` (по умолчанию), `us`/`µs`, `ns`, `s`/`sec`, `m`/`min`. Флаг `enable` понимает `y`, `yes`, `true`, `1`, `on`, `enable`, `enabled`. Пути к файлам разрешаются с учётом `progPath`. |
| `bool getRtuSettings(int &addr, int &baudRate, int &dataBits, int &parity, int &stopBits, const QString &slot = QStringLiteral("slot-1"))` | Читает `modbus_server.rtu_addr` и `rs485` (`speed`, `bits`, `parity`, `stop_bits`) из указанного слота выбранного хоста. `parity`: `0` — None, `2` — Even, `3` — Odd (`QSerialPort::Parity`). Возвращает `false`, если данных нет или они некорректны; выходные параметры в этом случае не изменяются. |

## `discover`

`src/discover.h`

Асинхронный поиск Logic Box в сети: ICMPv6 multicast (link-local) и последовательный Modbus RTU-поиск по диапазону адресов.

> После эмиссии `discoverCompleted()` объект вызывает `this->deleteLater()` и не предназначен для повторного использования. Не удаляйте его вручную в обработчике сигнала.

### Типы

```cpp
struct ModbusRtuSettings {
    QString portName;
    int addr     = -1;
    int baudRate = 9600;
    int dataBits = 8;
    int parity   = 0;
    int stopBits = 1;
};

struct lbinfo {
    QString name = "noname";
    QString type = "unknown";
    QString ipv4 = "unknown";
    QString mac  = "unknown";
    QList<float> delay;       // задержки ответа, мс
    QList<QString> ifindex;   // интерфейсы или порты, откуда пришёл ответ
    bool btn = false;         // признак свежего нажатия кнопки (btnage < 60)
    ModbusRtuSettings rtuSettings;
    QString toString() const;
};

enum discoverError {
    NoError,
    SomeError
};
```

Для `lbinfo` также поддерживается вывод через `operator<<(QDebug, const discover::lbinfo &)`.

### Методы

| Метод | Описание |
|---|---|
| `explicit discover(QObject *parent = nullptr)` | Создаёт объект поиска. |
| `void execute(int ifindex = 0)` | Запускает ICMPv6-поиск. `ifindex == 0` — все подходящие интерфейсы (up, не loopback, есть IPv6); иначе используется интерфейс с указанным индексом. Для найденных устройств дополнительно запрашиваются `sys.ipaddr`, `sys.devtype`, `sys.macaddr` и `getconf`. Результат — `discoverCompleted()`. |
| `void executeRtu(const QList<ModbusRtuSettings> &rtuConfig, const int startAddr, const int endAddr, const int timeOut)` | Запускает последовательный поиск по адресам `startAddr..endAddr` для заданных конфигураций портов. Проверяет порядок адресов и верхнюю границу `254`, таймаут `100..10000` мс и доступность порта. Результат — `discoverCompleted()`. Реализация проверяет доступность только последнего порта из `rtuConfig`. |
| `int getWaitingTime() const` | Текущее время ожидания ICMPv6-поиска, мс (по умолчанию `1000`). |
| `void setWaitingTime(int newWaitingTime)` | Задаёт время ожидания для новых сканеров ICMPv6. |
| `static QList<QNetworkInterface> getlbIfDiscover()` | Возвращает интерфейсы, пригодные для ICMPv6-поиска: активные, не loopback, с IPv6-адресом. |
| `static QString addColonsToMac(const QString &mac)` | Преобразует 12-символьный MAC без разделителей в `AA:BB:CC:DD:EE:FF`. Строку другой длины возвращает без изменений. |
| `static QList<QSerialPortInfo> getlbSerialDiscover()` | Возвращает доступные последовательные порты, имеющие Vendor ID (отфильтровывает виртуальные/встроенные порты без VID). |

### Сигналы

| Сигнал | Описание |
|---|---|
| `void discoverCompleted(const QMap<QString, discover::lbinfo> &DiscoverMap, discover::discoverError error, const QString errorStr)` | Финальный результат поиска: карта устройств и признак ошибки. После этого объект удаляется через `deleteLater()`. |
| `void icmpResponseReceived(const QString &ipv6, const int &delay, const int &ifindex)` | Получен ICMPv6-ответ от устройства. |
| `void rtuResponseReceived(const discover::lbinfo &inf)` | Найдено устройство при RTU-поиске. |
| `void SendingRtuResponse(const discover::ModbusRtuSettings &rtu)` | Началась отправка запроса на очередной RTU-адрес/порт (удобно для индикации прогресса). |

## `lbprocess`

`src/lbprocess.h`

Сценарии работы со слотами PLC: сканирование (`scan`), автоматическое обновление прошивки всех/выбранных слотов (`autoota`) и перезагрузка всех слотов (`restartall`).

> Как и `lbupload`, объект одноразовый: после `finished()` внутренний `LBclient` удаляется. Создавайте новый экземпляр для следующего запуска.

### Типы

```cpp
enum processMode {
    scan,
    autoota,
    restartall
};

enum Strategy {
    onlyXZ,
    onlyBin,
    firstXZ,
    firstBin
};

enum stage {
    setBustab,
    logBustab,
    getSysvar,
    ota,
    reboot
};

struct scaninfo {
    QString devtype = "unknown";
    QString mac = "unknown";
    QString version = "unknown";
    QStringList data;
    bool master = false;
};
```

`Strategy` определяет поиск файла прошивки в каталоге `otaPath`:

- `onlyXZ` — только `<devtype>.bin.xz`;
- `onlyBin` — только `<devtype>.bin`;
- `firstXZ` — `.bin.xz`, иначе `.bin`;
- `firstBin` — `.bin`, иначе `.bin.xz`.

### Методы

| Метод | Описание |
|---|---|
| `explicit lbprocess(QObject *parent = nullptr, Strategy strat = onlyXZ)` | Создаёт объект и внутренний `LBclient` в режиме `MaintainTCP`. |
| `void run(processMode m = scan, const QStringList var = {})` | Запускает сценарий. Для `scan` дополнительно читает перечисленные системные переменные `var` и сохраняет их в `scaninfo::data`; `devtype` и `version` читаются всегда. Для `autoota` и `restartall` используется список слотов из `setPreOtaSlot()` (если он не задан — все найденные слоты). Результат — `finished(code)`. |
| `LBclient *getLBclient() const` | Заимствованный указатель на внутренний клиент. Настройте соединение (`setTCPaddr`/`setSerialAddr`/`setlbHost`, таймауты) **до** вызова `run()`. Не вызывайте `Execute()` и не переопределяйте строку запроса вручную. |
| `void setOtaPath(const QString &newOtaPath)` | Задаёт каталог с файлами прошивок `<devtype>.bin`/`.bin.xz`; при непустом значении добавляет разделитель каталога. |
| `void setNumOfVarRetries(int newNumOfVarRetries)` | Число повторных попыток чтения переменных слота (по умолчанию `3`). |
| `void setPreOtaSlot(const QStringList &otaslots)` | Ограничивает набор слотов для `autoota`/`restartall`. Строки преобразуются в целые числа; при ошибке разбора выставляется флаг невалидности, эмитируется `outMessage()`, а последующий `run()` завершается ошибкой. |

### Сигналы

| Сигнал | Описание |
|---|---|
| `void outMessage(const QString &lbstr, const QString &message, QModbusDevice::Error error)` | Информационные сообщения и ошибки сценария. |
| `void outOta(const QString &lbhost, const QStringList &result, const QString &message, QModbusDevice::Error error)` | Прогресс/результат OTA по слотам. |
| `void scanCompleted(const QMap<qsizetype, lbprocess::scaninfo> &scan)` | Результат сканирования слотов (ключ — номер слота/ранга). Эмитируется до завершения `scan`/`autoota`/`restartall` после сбора информации о слотах. |
| `void finished(int code)` | Завершение операции: `0` — успех, ненулевой код — ошибка. |

## `FirmwarePackage`

`src/firmwarepackage.h`

Статические утилиты подготовки и проверки файлов прошивки. Не является `QObject`.

### Типы

```cpp
enum class ImageType {
    Unknown = 0,
    Esp32,
    Stm32
};

struct Result {
    QString path;
    QString error;
    bool temporary = false;

    bool isOk() const;  // error.isEmpty() && !path.isEmpty()
};
```

### Методы

| Метод | Описание |
|---|---|
| `static Result prepare(const QString &sourcePath)` | Проверяет наличие файла. Если расширение `.xz` (без учёта регистра), распаковывает его во временный `lbcfg-firmware-<uuid>.bin`, проверяет, что результат похож на образ ESP32/STM32, и возвращает `temporary = true`. Для обычного `.bin` возвращает абсолютный путь без распаковки и без проверки содержимого (`temporary = false`); для проверки используйте `isValidImage()`. При ошибке возвращает `error` и пустой `path`. |
| `static bool remove(const Result &result)` | Удаляет только временный файл, созданный `prepare()` (`temporary == true`). Исходные файлы пользователя не удаляются. Возвращает `true`, если файла нет или он успешно удалён. |
| `static void cleanup(const Result &result)` | Совместимая обёртка над `remove()`. |
| `static ImageType detectImageType(const QString &path)` | Определяет тип образа: ESP32 — по первому байту `0xE9`; STM32 — по правдоподобной таблице векторов Cortex-M (начальный SP в диапазоне SRAM, Thumb-бит у reset-вектора и адрес во внутренней flash). |
| `static bool isValidImage(const QString &path)` | `detectImageType(path) != ImageType::Unknown`. |

Для `.xz` ограничение распаковки — 256 МиБ; при ошибке декодирования или невалидном образе временный файл удаляется.

## `lbconsole`

`src/lbconsole.h`

Реализация CLI `lbmbc`: разбор аргументов `QCoreApplication`, выполнение команд и вывод результатов. Обычно используется только из `src/main.cpp`, но класс экспортируется.

| Метод/сигнал | Описание |
|---|---|
| `explicit lbconsole(QCoreApplication *a = nullptr)` | Создаёт обработчик CLI. |
| `void implement()` | Разбирает аргументы приложения и запускает выбранную команду/операцию. Для асинхронных операций подключает сигналы и по завершении эмитирует `lbQuit()`. |
| `void lbQuit()` | Сигнал запроса завершения приложения; подключён в конструкторе `lbconsole` к `QCoreApplication::exit()` с накопленным кодом возврата. |

## Ограничения и особенности

- В `src/lbclient.h` объявлен метод `setlbiface(const QString &newLbiface)`, но в текущей реализации его определения нет — не используйте его в новом коде.
- Имена `LBclient::KeyForse`, `LBclient::KeyUnforse` и `LBclient::getMulpipleRequest()` содержат исторические опечатки; в API они сохранены как есть.
- `lbupload` и `lbprocess` являются одноразовыми объектами: после сигнала `finished` их внутренний `LBclient` освобождается.
- `discover` самостоятельно вызывает `deleteLater()` после `discoverCompleted()`.
- `lbbuild::request::buildDir` должен быть пустым каталогом или ещё не существовать; автоматическая безопасная очистка каталога пока не реализована.
- Временный каталог ST (`lbstbuild`) и временный каталог C-сборки (`lbbuild`) создаются в системном каталоге временных файлов. `lbbuild` сохраняет свой временный каталог при `keepBuildDir == true`; ST-каталог удаляется после завершения `lbstbuild`.
- `cmake --install` не устанавливает заголовки публичного API и не предоставляет CMake-пакет для `find_package()`.
