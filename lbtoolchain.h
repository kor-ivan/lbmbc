#ifndef LBTOOLCHAIN_H
#define LBTOOLCHAIN_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QMetaType>
#include <QProcess>

#include "lbmbc_global.h"

class QCryptographicHash;
class QFile;
class QNetworkAccessManager;
class QNetworkReply;

/*
 * Управление кросс-компилятором xtensa-esp-elf.
 *
 * Версия закреплена в ресурсе :/lbtoolchain/toolchain.json и проверяется
 * по sha256 архива и по выводу `gcc --version`. Тулчейн ставится в
 * пользовательский кэш, в репозиторий не попадает.
 *
 * Все длительные операции (скачивание, распаковка, запуск gcc) выполняются
 * асинхронно: публичные слоты только запускают работу, результат приходит
 * сигналом. Блокирующих waitForFinished()/QEventLoop внутри нет.
 */
class LBMBC_EXPORT lbtoolchain : public QObject
{
    Q_OBJECT
public:
    struct status {
        bool    installed = false;
        QString version;      // esp-13.2.0_20240530
        QString gccVersion;   // 13.2.0
        QString binDir;
        QString error;
    };

    struct request {
        QString fromFile;     // локальный архив (--from)
        QString url;          // альтернативный URL (--url)
        bool    keepArchive = false;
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
    Q_ENUM(Stage)

    explicit lbtoolchain(QObject *parent = nullptr);
    ~lbtoolchain() override;

    // Закреплённая версия
    static QString version();      // esp-13.2.0_20240530
    static QString gccNeed();      // 13.2.0

    // Каталоги
    static QString cacheRoot();
    static QString installDir();
    static QString binDir();
    static QString archivePath();

    // Состояние: дешёвая проверка маркера и наличия gcc (без запуска процесса).
    static bool isInstalled();

    // Поиск bin-каталога:
    // explicitDir > LB_TOOLCHAIN_DIR > кэш > ~/.espressif > PATH
    static QString resolve(const QString &explicitDir = {},
                           QString *err = nullptr);

    // Утилиты
    static QString gccPath(const QString &bin, const QString &arch);

    bool isBusy() const;

public slots:
    void install(const lbtoolchain::request &req);
    void verify();
    void remove();

signals:
    void stageChanged(lbtoolchain::Stage stage);
    void progress(qint64 received, qint64 total);

    void isInstallFinished(bool ok, const QString &error);
    void isVerifyFinished(const lbtoolchain::status &status);
    void isRemoveFinished(bool ok, const QString &path, const QString &error);

private slots:
    void onDownloadReadyRead();
    void onDownloadFinished();
    void onHashStep();
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessError(QProcess::ProcessError error);

private:
    enum class Operation { None, Install, Verify };
    enum class ProcessStep { None, Unpack, ValidateGcc, VerifyGcc };

    void startDownload();
    void startLocalHash();
    void startUnpacking();
    void startProcess(ProcessStep step, const QString &program,
                      const QStringList &args,
                      const QString &pathPrefix = QString());
    void commitInstall();

    void finishInstall(bool ok, const QString &error);
    void installFailed(const QString &message);
    void cleanInstallArtifacts();
    void finishVerify(const status &st);

    Operation   m_operation = Operation::None;
    ProcessStep m_step = ProcessStep::None;

    request m_request;
    status  m_status;

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply         *m_reply = nullptr;
    QProcess              *m_process = nullptr;
    QCryptographicHash    *m_hash = nullptr;
    QFile                 *m_downloadFile = nullptr;
    QFile                 *m_hashFile = nullptr;

    QString m_dir;
    QString m_tmp;
    QString m_cachedArchive;
    QString m_archive;
    bool    m_downloaded = false;
    bool    m_processReported = false;
};

Q_DECLARE_METATYPE(lbtoolchain::status)

#endif // LBTOOLCHAIN_H
