#ifndef LBBUILD_H
#define LBBUILD_H

#include <QByteArray>
#include <QMetaType>
#include <QObject>
#include <QProcess>
#include <QScopedPointer>
#include <QString>
#include <QStringList>

#include "lbmbc_global.h"

class QTemporaryDir;

/*
 * Сборка C-программы для Logic Box PLC без make и без Perl.
 *
 * Шаги повторяют plcprog/c/Makefile:
 *   prepare() — компилирует headers.c, lbyield.c и пользовательский .c,
 *               снимает лишние секции objcopy и собирает objs.a;
 *   probe()   — линкует с фиктивными адресами и читает размеры сегментов
 *               из map.txt (аналог `make size`);
 *   link()    — линкует по реальным адресам из GETPLACE, режет text.bin и
 *               data.bin, дополняет их нулями и считает SHA-256.
 *
 * Адресация сегментов задаётся прошивкой, поэтому размеры нужно узнать до
 * финальной линковки: GETPLACE резервирует место ровно под эти размеры.
 *
 * Все процессы (gcc, objcopy, ar) запускаются асинхронно через QProcess;
 * публичные слоты только стартуют работу, результат приходит сигналом.
 * Пользовательский вывод принадлежит вызывающему: библиотека отдаёт
 * строки через outputLine().
 *
 * Все необходимые исходники (headers.c, lbyield.c и заголовки из include/)
 * и шаблоны
 * линкер-скриптов вшиты в библиотеку как Qt-ресурсы, поэтому logicbox
 * в рантайме не нужен — только тулчейн и сам .c файл.
 */
class LBMBC_EXPORT lbbuild : public QObject
{
    Q_OBJECT
public:
    struct request {
        QString sourceFile;      // пользовательский .c
        QString arch;            // esp32s3 (по умолчанию) / esp32 / полный triple
        QString toolchainDir;    // необязательный bin-каталог тулчейна
        QString buildDir;        // необязательный каталог сборки (должен быть пуст)
        bool    keepBuildDir = false; // не удалять временный каталог
        QString headersSource;   // необязательный свой headers.c; пусто => встроенный C-заголовок
        QStringList extraIncludeDirs; // дополнительные -I для компиляции
    };

    struct sizes {
        quint32 text = 0;
        quint32 data = 0;
        quint32 bss  = 0;
    };

    struct image {
        QByteArray text;         // дополнен нулями до sizes.text
        QByteArray data;         // дополнен нулями до sizes.data
        sizes      sz;
        quint32    textOffset = 0;
        quint32    textAddr = 0;
        quint32    dataAddr = 0;
        quint32    bssAddr  = 0;
        QByteArray textSha;      // 32 байта, SHA-256 дополненного образа
        QByteArray dataSha;      // 32 байта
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
    Q_ENUM(Stage)

    explicit lbbuild(QObject *parent = nullptr);
    ~lbbuild() override;

    bool isBusy() const;
    QString buildDir() const;
    QString arch() const;

    // esp32s3, esp32, lb241, lb340 и полные triple приводятся к triple.
    // Пустая строка — архитектура не поддерживается.
    static QString normalizeArch(const QString &arch);

public slots:
    void prepare(const lbbuild::request &req);
    void probe();
    // textExtra добавляет резерв в .text (same-size workaround):
    // образ дополняется нулями до sizes.text + textExtra.
    void link(quint32 textAddr, quint32 dataAddr,
              quint32 bssAddr, quint32 textOffset, quint32 textExtra = 0);

signals:
    void stageChanged(lbbuild::Stage stage);
    void outputLine(const QString &line);

    void isPrepareFinished(bool ok, const QString &error);
    void isProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error);
    void isLinkFinished(bool ok, const lbbuild::image &img, const QString &error);

private slots:
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    enum class Phase { None, Prepare, Probe, Link };

    struct task {
        QString     program;
        QStringList args;
        QString     label;
        Stage       stage = Stage::Idle;
        bool        quiet = false;
    };

    bool resolve(const request &req, QString *error);
    bool writeInputs(const request &req, QString *error);
    bool writeLinkerScript(quint32 text, quint32 data, quint32 bss, QString *error);
    bool readSizes(sizes *out, QString *error);
    bool readImage(image *out, QString *error);
    QList<task> linkTasks() const;

    void run(const QList<task> &tasks);
    void startNext();
    void tasksFinished();
    void fail(const QString &message);

    void finishPrepare(bool ok, const QString &error);
    void finishProbe(bool ok, const sizes &sz, const QString &error);
    void finishLink(bool ok, const image &img, const QString &error);

    void reset();
    QString tool(const QString &name) const;

    Phase       m_phase = Phase::None;
    QList<task> m_tasks;
    int         m_taskIndex = 0;
    task        m_currentTask;
    QString     m_output;
    bool        m_processReported = false;

    QProcess                 *m_process = nullptr;
    QScopedPointer<QTemporaryDir> m_tmpDir;

    QString m_buildDir;
    QString m_sourceFile;
    QString m_arch = QStringLiteral("xtensa-esp32s3-elf");
    QString m_toolBin;
    QString m_gcc;
    QString m_objcopy;
    QString m_ar;

    bool    m_prepared = false;
    bool    m_probed = false;

    sizes   m_sizes;
    quint32 m_linkText = 0;
    quint32 m_linkData = 0;
    quint32 m_linkBss  = 0;
    quint32 m_linkOffset = 0;
    quint32 m_linkTextExtra = 0;
};

Q_DECLARE_METATYPE(lbbuild::sizes)
Q_DECLARE_METATYPE(lbbuild::image)

#endif // LBBUILD_H
