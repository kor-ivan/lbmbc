#ifndef LBTOOLCHAIN_H
#define LBTOOLCHAIN_H

#include <QtGlobal>
#include <QString>
#include <functional>

#include "lbmbc_global.h"

/*
 * Управление кросс-компилятором xtensa-esp-elf.
 *
 * Версия закреплена в этом файле и проверяется по sha256 архива и по
 * выводу `gcc --version`. Тулчейн ставится в пользовательский кэш,
 * в репозиторий не попадает.
 */
class LBMBC_EXPORT lbtoolchain
{
public:
    struct status {
        bool    installed = false;
        QString version;      // esp-13.2.0_20240530
        QString gccVersion;   // 13.2.0
        QString binDir;
        QString error;
    };

    using progress_fn = std::function<void(qint64 received, qint64 total)>;

    // Закреплённая версия
    static QString version();      // esp-13.2.0_20240530
    static QString gccNeed();      // 13.2.0

    // Каталоги
    static QString cacheRoot();    // %LOCALAPPDATA%\lbmbc\toolchains
    static QString installDir();   // ...\esp-13.2.0_20240530
    static QString binDir();       // ...\esp-13.2.0_20240530\xtensa-esp-elf\bin
    static QString archivePath();  // ...\esp-13.2.0_20240530-win64.zip

    // Состояние
    static bool   isInstalled();
    static status verify();

    // Установка/удаление
    static bool install(const QString &fromFile = {},
                        const QString &url = {},
                        bool keepArchive = false,
                        QString *err = nullptr);
    static bool remove(QString *err = nullptr);

    // Поиск bin-каталога:
    // explicitDir > LB_TOOLCHAIN_DIR > кэш > ~/.espressif > PATH
    static QString resolve(const QString &explicitDir = {},
                           QString *err = nullptr);

    // Утилиты
    static QString gccPath(const QString &bin, const QString &arch);
    static QString runGccVersion(const QString &bin, const QString &arch);

    // Прогресс скачивания. По умолчанию печатается в stderr,
    // только если stderr — терминал.
    static void setProgress(progress_fn fn);
    static void setQuiet(bool quiet);
};

#endif // LBTOOLCHAIN_H
