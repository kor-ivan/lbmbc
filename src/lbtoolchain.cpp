#include "lbtoolchain.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>

namespace {

// --- закреплённая версия ------------------------------------------------

// Ключ платформы в секции "platforms" файла toolchain.json.
QString platformKey()
{
#ifdef Q_OS_WIN
    return QStringLiteral("win64");
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    return QStringLiteral("linux-x86_64");
#else
    return QString();
#endif
}

struct ToolchainConfig {
    QString url;
    QString sha256;
    QString archiveExt;
    QString version;
    QString rootDir;
    QString gccNeed;
    qint64 archiveSize = 0;
    qint64 unpackedSize = 0;
};

ToolchainConfig loadToolchainConfig()
{
    ToolchainConfig config;

    QFile file(QStringLiteral(":/lbtoolchain/toolchain.json"));
    if (!file.open(QIODevice::ReadOnly))
        return config;

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return config;

    const QJsonObject obj = doc.object();
    config.version = obj.value(QStringLiteral("version")).toString();
    config.rootDir = obj.value(QStringLiteral("rootDir")).toString();
    config.gccNeed = obj.value(QStringLiteral("gccNeed")).toString();

    const QString platform = platformKey();
    if (platform.isEmpty())
        return config;

    const QJsonObject p = obj.value(QStringLiteral("platforms")).toObject()
                             .value(platform).toObject();
    config.url = p.value(QStringLiteral("url")).toString();
    config.sha256 = p.value(QStringLiteral("sha256")).toString();
    config.archiveExt = p.value(QStringLiteral("archiveExt")).toString();
    config.archiveSize = static_cast<qint64>(p.value(QStringLiteral("archiveSize")).toDouble());
    config.unpackedSize = static_cast<qint64>(p.value(QStringLiteral("unpackedSize")).toDouble());
    return config;
}

const ToolchainConfig &tc()
{
    static const ToolchainConfig config = loadToolchainConfig();
    return config;
}

// Размер порции при чтении локального архива: не блокируем цикл событий
// дольше, чем на несколько миллисекунд.
constexpr qint64 tcHashChunk = 4 * 1024 * 1024;

inline QString kArch()
{
    return QStringLiteral("xtensa-esp32s3-elf");
}

#ifdef Q_OS_WIN
constexpr QChar kPathSep = QLatin1Char(';');
#else
constexpr QChar kPathSep = QLatin1Char(':');
#endif

QString exeSuffix()
{
#ifdef Q_OS_WIN
    return QStringLiteral(".exe");
#else
    return QString();
#endif
}

// Возвращает bin-каталог, если в нём есть компилятор.
// Понимает три раскладки: сам bin/, корень xtensa-esp-elf/ и
// корень распакованного архива (в нём лежит xtensa-esp-elf/).
QString normalizeBin(const QString &dir)
{
    if (dir.isEmpty())
        return QString();

    const QString gccName = kArch() + QStringLiteral("-gcc") + exeSuffix();

    const QString candidates[] = {
        dir,
        dir + QStringLiteral("/bin"),
        dir + QStringLiteral("/xtensa-esp-elf/bin"),
    };

    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate + QLatin1Char('/') + gccName))
            return QDir(candidate).absolutePath();
    }

    return QString();
}

// Аргументы tar для распаковки архива по расширению.
// Windows-архив (.zip) распаковывает bsdtar, Linux-архив (.tar.xz) — GNU tar.
QStringList unpackArgs(const QString &archive, const QString &target)
{
    const QString lower = archive.toLower();
    QString flag = QStringLiteral("-xf");
    if (lower.endsWith(QStringLiteral(".tar.xz")))
        flag = QStringLiteral("-xJf");
    else if (lower.endsWith(QStringLiteral(".tar.gz")))
        flag = QStringLiteral("-xzf");
    else if (lower.endsWith(QStringLiteral(".tar.bz2")))
        flag = QStringLiteral("-xjf");

    return {flag,
            QDir::toNativeSeparators(archive),
            QStringLiteral("-C"),
            QDir::toNativeSeparators(target)};
}

} // namespace

// --- жизненный цикл -----------------------------------------------------

lbtoolchain::lbtoolchain(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<lbtoolchain::status>();
}

lbtoolchain::~lbtoolchain()
{
    cleanInstallArtifacts();
    delete m_hash;
}

bool lbtoolchain::isBusy() const
{
    return m_operation != Operation::None;
}

// --- публичное API ------------------------------------------------------

QString lbtoolchain::version()  { return tc().version; }
QString lbtoolchain::gccNeed()  { return tc().gccNeed; }

QString lbtoolchain::cacheRoot()
{
    // AppConfigLocation с organizationName=LogicBox и applicationName=lbmbc
    // даёт %LOCALAPPDATA%\LogicBox\lbmbc на Windows и
    // ~/.config/LogicBox/lbmbc на Linux — рядом с настройками.
    QString base = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (base.isEmpty())
            base = QDir::homePath() + QStringLiteral("/.local/share");
        base += QStringLiteral("/LogicBox/lbmbc");
    }
    return QDir::cleanPath(base + QStringLiteral("/toolchains"));
}

QString lbtoolchain::installDir()
{
    return cacheRoot() + QLatin1Char('/') + tc().version;
}

QString lbtoolchain::binDir()
{
    return installDir() + QLatin1Char('/') + tc().rootDir + QStringLiteral("/bin");
}

QString lbtoolchain::archivePath()
{
    const QString platform = platformKey();
    QString ext = tc().archiveExt;
    if (ext.isEmpty())
        ext = QStringLiteral(".zip");
    return cacheRoot() + QLatin1Char('/') + tc().version
           + QLatin1Char('-')
           + (platform.isEmpty() ? QStringLiteral("unknown") : platform)
           + ext;
}

QString lbtoolchain::gccPath(const QString &bin, const QString &arch)
{
    return bin + QLatin1Char('/') + arch + QStringLiteral("-gcc") + exeSuffix();
}

bool lbtoolchain::isInstalled()
{
    // Дешёвая проверка: маркер + наличие компилятора.
    // Строгая проверка версии — это verify().
    return QFileInfo::exists(installDir() + QStringLiteral("/.installed.json"))
           && QFileInfo::exists(gccPath(binDir(), kArch()));
}

QString lbtoolchain::resolve(const QString &explicitDir, QString *err)
{
    // 1. явно заданный каталог
    if (!explicitDir.isEmpty()) {
        const QString bin = normalizeBin(explicitDir);
        if (!bin.isEmpty())
            return bin;
        if (err)
            *err = QStringLiteral("no %1-gcc in %2").arg(kArch(), explicitDir);
        return QString();
    }

    // 2. переменная окружения
    const QString env = qEnvironmentVariable("LB_TOOLCHAIN_DIR");
    if (!env.isEmpty()) {
        const QString bin = normalizeBin(env);
        if (!bin.isEmpty())
            return bin;
        if (err)
            *err = QStringLiteral("LB_TOOLCHAIN_DIR is set but contains no %1-gcc: %2")
                       .arg(kArch(), env);
        return QString();
    }

    // 3. управляемый кэш
    const QString cached = normalizeBin(binDir());
    if (!cached.isEmpty())
        return cached;

    // 4. установка ESP-IDF
    const QString espRoot = QDir::homePath()
                            + QStringLiteral("/.espressif/tools/xtensa-esp-elf");
    const QDir esp(espRoot);
    const QStringList versions = esp.entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                               QDir::Name);
    for (const QString &v : versions) {
        const QString bin = normalizeBin(espRoot + QLatin1Char('/') + v
                                         + QStringLiteral("/xtensa-esp-elf/bin"));
        if (!bin.isEmpty())
            return bin;
    }

    // 5. PATH
    const QString exe = QStandardPaths::findExecutable(kArch() + QStringLiteral("-gcc"));
    if (!exe.isEmpty())
        return QFileInfo(exe).absolutePath();

    if (err)
        *err = QStringLiteral("toolchain not found; run: lbmbc toolchain install");
    return QString();
}

// --- установка ----------------------------------------------------------

void lbtoolchain::install(const lbtoolchain::request &req)
{
    if (m_operation != Operation::None) {
        QTimer::singleShot(0, this, [this]() {
            emit isInstallFinished(false, QStringLiteral("toolchain is busy"));
        });
        return;
    }

    const QString platform = platformKey();
    if (platform.isEmpty() || tc().url.isEmpty()) {
        QTimer::singleShot(0, this, [this, platform]() {
            emit isInstallFinished(false,
                platform.isEmpty()
                    ? QStringLiteral("toolchain install is not supported on this platform")
                    : QStringLiteral("toolchain config has no entry for platform %1")
                          .arg(platform));
        });
        return;
    }

    m_request         = req;
    m_operation       = Operation::Install;
    m_step            = ProcessStep::None;
    m_downloaded      = false;
    m_processReported = false;

    m_dir           = installDir();
    m_tmp           = m_dir + QStringLiteral(".tmp");
    m_cachedArchive = archivePath();

    emit stageChanged(Stage::Checking);

    if (req.fromFile.isEmpty() && req.url.isEmpty() && isInstalled()) {
        QTimer::singleShot(0, this, [this]() {
            m_operation = Operation::None;
            emit stageChanged(Stage::Done);
            emit isInstallFinished(true, QString());
        });
        return;
    }

    if (!QDir().mkpath(cacheRoot())) {
        const QString msg = QStringLiteral("cannot create %1").arg(cacheRoot());
        QTimer::singleShot(0, this, [this, msg]() { installFailed(msg); });
        return;
    }

    const QStorageInfo si(cacheRoot());
    const qint64 need = tc().archiveSize + tc().unpackedSize + (64LL << 20);
    if (si.isValid() && si.bytesAvailable() >= 0 && si.bytesAvailable() < need) {
        const QString msg =
            QStringLiteral("not enough disk space in %1: need %2 MiB, have %3 MiB")
                .arg(cacheRoot())
                .arg(need >> 20)
                .arg(si.bytesAvailable() >> 20);
        QTimer::singleShot(0, this, [this, msg]() { installFailed(msg); });
        return;
    }

    // остатки прошлой попытки; источник --from не трогаем
    QDir(m_tmp).removeRecursively();
    QFile::remove(m_cachedArchive + QStringLiteral(".part"));

    if (req.fromFile.isEmpty()) {
        QFile::remove(m_cachedArchive);
        startDownload();
        return;
    }

    if (!QFileInfo::exists(req.fromFile)) {
        const QString msg = QStringLiteral("archive not found: %1").arg(req.fromFile);
        QTimer::singleShot(0, this, [this, msg]() { installFailed(msg); });
        return;
    }

    startLocalHash();
}

void lbtoolchain::startDownload()
{
    emit stageChanged(Stage::Downloading);

    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    if (!m_hash)
        m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_hash->reset();

    m_archive = m_cachedArchive + QStringLiteral(".part");
    m_downloadFile = new QFile(m_archive);
    if (!m_downloadFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        const QString msg = QStringLiteral("cannot create %1: %2")
                                .arg(m_archive, m_downloadFile->errorString());
        QTimer::singleShot(0, this, [this, msg]() { installFailed(msg); });
        return;
    }

    QNetworkRequest request{QUrl(m_request.url.isEmpty() ? tc().url : m_request.url)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("lbmbc"));
    request.setTransferTimeout(60000);

    m_reply = m_nam->get(request);
    connect(m_reply, &QNetworkReply::readyRead,
            this, &lbtoolchain::onDownloadReadyRead);
    connect(m_reply, &QNetworkReply::downloadProgress,
            this, &lbtoolchain::progress);
    connect(m_reply, &QNetworkReply::finished,
            this, &lbtoolchain::onDownloadFinished);
}

void lbtoolchain::onDownloadReadyRead()
{
    if (!m_reply || !m_downloadFile)
        return;

    const QByteArray data = m_reply->readAll();
    if (data.isEmpty())
        return;

    if (m_downloadFile->write(data) != data.size()) {
        const QString msg = QStringLiteral("cannot write %1: %2")
                                .arg(m_archive, m_downloadFile->errorString());
        installFailed(msg);
        return;
    }
    if (m_hash)
        m_hash->addData(data);
}

void lbtoolchain::onDownloadFinished()
{
    if (!m_reply)
        return;

    QNetworkReply *reply = m_reply;
    m_reply = nullptr;

    if (reply->error() == QNetworkReply::NoError) {
        const QByteArray tail = reply->readAll();
        if (m_downloadFile && !tail.isEmpty()) {
            m_downloadFile->write(tail);
            if (m_hash)
                m_hash->addData(tail);
        }
    }
    if (m_downloadFile) {
        m_downloadFile->close();
        delete m_downloadFile;
        m_downloadFile = nullptr;
    }

    const QNetworkReply::NetworkError netError = reply->error();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    if (netError != QNetworkReply::NoError) {
        QString msg = QStringLiteral("download failed: %1").arg(errorString);
        if (netError == QNetworkReply::SslHandshakeFailedError)
            msg += QStringLiteral(" (no Qt TLS backend: make sure the Qt 'tls' "
                                  "plugins are deployed or set QT_PLUGIN_PATH)");
        installFailed(msg);
        return;
    }

    const QString got = m_hash
                            ? QString::fromLatin1(m_hash->result().toHex())
                            : QString();
    if (got.compare(tc().sha256, Qt::CaseInsensitive) != 0) {
        // m_archive указывает на .part, помечаем как скачанный, чтобы
        // cleanInstallArtifacts() удалил недокачанный файл.
        m_downloaded = true;
        installFailed(QStringLiteral("sha256 mismatch: expected %1, got %2")
                          .arg(tc().sha256, got));
        return;
    }

    m_downloaded = true;
    emit stageChanged(Stage::Unpacking);
    startUnpacking();
}

void lbtoolchain::startLocalHash()
{
    emit stageChanged(Stage::Hashing);

    if (!m_hash)
        m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_hash->reset();

    m_archive = m_request.fromFile;
    m_hashFile = new QFile(m_archive);
    if (!m_hashFile->open(QIODevice::ReadOnly)) {
        const QString msg = QStringLiteral("cannot open %1: %2")
                                .arg(m_archive, m_hashFile->errorString());
        QTimer::singleShot(0, this, [this, msg]() { installFailed(msg); });
        return;
    }

    QTimer::singleShot(0, this, &lbtoolchain::onHashStep);
}

void lbtoolchain::onHashStep()
{
    if (!m_hashFile || !m_hash)
        return;

    const qint64 total = m_hashFile->size();
    const QByteArray chunk = m_hashFile->read(tcHashChunk);

    if (!chunk.isEmpty()) {
        m_hash->addData(chunk);
        emit progress(m_hashFile->pos(), total);
        QTimer::singleShot(0, this, &lbtoolchain::onHashStep);
        return;
    }

    const bool readError = m_hashFile->error() != QFileDevice::NoError;
    const QString readErrorString = m_hashFile->errorString();
    m_hashFile->close();
    delete m_hashFile;
    m_hashFile = nullptr;

    if (readError) {
        installFailed(QStringLiteral("cannot read %1: %2")
                          .arg(m_archive, readErrorString));
        return;
    }

    const QString got = QString::fromLatin1(m_hash->result().toHex());
    if (got.compare(tc().sha256, Qt::CaseInsensitive) != 0) {
        installFailed(QStringLiteral("sha256 mismatch: expected %1, got %2")
                          .arg(tc().sha256, got));
        return;
    }

    emit stageChanged(Stage::Unpacking);
    startUnpacking();
}

void lbtoolchain::startUnpacking()
{
    if (!QDir().mkpath(m_tmp)) {
        installFailed(QStringLiteral("cannot create %1").arg(m_tmp));
        return;
    }

    startProcess(ProcessStep::Unpack,
                 QStringLiteral("tar"),
                 unpackArgs(m_archive, m_tmp));
}

void lbtoolchain::startProcess(ProcessStep step, const QString &program,
                               const QStringList &args, const QString &pathPrefix)
{
    m_step = step;
    m_processReported = false;

    if (!m_process) {
        m_process = new QProcess(this);
        connect(m_process, &QProcess::finished,
                this, &lbtoolchain::onProcessFinished);
        connect(m_process, &QProcess::errorOccurred,
                this, &lbtoolchain::onProcessError);
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!pathPrefix.isEmpty()) {
        env.insert(QStringLiteral("PATH"),
                   QDir::toNativeSeparators(pathPrefix) + kPathSep
                       + env.value(QStringLiteral("PATH")));
    }
    m_process->setProcessEnvironment(env);
    m_process->setProgram(program);
    m_process->setArguments(args);
    m_process->start();
}

void lbtoolchain::onProcessError(QProcess::ProcessError error)
{
    // остальные ошибки приходят вместе с finished()
    if (m_processReported || error != QProcess::FailedToStart)
        return;

    m_processReported = true;
    const ProcessStep step = m_step;
    m_step = ProcessStep::None;

    const QString msg = QStringLiteral("cannot start %1: %2")
                            .arg(m_process ? m_process->program() : QString(),
                                 m_process ? m_process->errorString() : QString());

    if (step == ProcessStep::VerifyGcc) {
        m_status.installed = false;
        m_status.error = msg;
        finishVerify(m_status);
        return;
    }
    installFailed(msg);
}

void lbtoolchain::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_processReported || !m_process)
        return;

    m_processReported = true;
    const ProcessStep step = m_step;
    m_step = ProcessStep::None;

    const QByteArray out = m_process->readAllStandardOutput();
    const QByteArray err = m_process->readAllStandardError();

    switch (step) {
    case ProcessStep::Unpack: {
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            installFailed(QStringLiteral("tar failed (%1): %2")
                              .arg(exitCode)
                              .arg(QString::fromLocal8Bit(err).trimmed()));
            return;
        }

        const QString tmpBin = m_tmp + QLatin1Char('/') + tc().rootDir
                               + QStringLiteral("/bin");
        const QString gcc = gccPath(tmpBin, kArch());
        if (!QFileInfo::exists(gcc)) {
            installFailed(QStringLiteral("unexpected archive layout, no %1").arg(gcc));
            return;
        }

        emit stageChanged(Stage::Validating);
        startProcess(ProcessStep::ValidateGcc, gcc,
                     {QStringLiteral("--version")}, tmpBin);
        break;
    }

    case ProcessStep::ValidateGcc: {
        const QString verOut = QString::fromLocal8Bit(out).trimmed();
        if (exitStatus != QProcess::NormalExit || exitCode != 0
            || !verOut.contains(tc().gccNeed)) {
            installFailed(QStringLiteral("unexpected gcc version: %1")
                              .arg(verOut.section(QLatin1Char('\n'), 0, 0)));
            return;
        }
        commitInstall();
        break;
    }

    case ProcessStep::VerifyGcc: {
        m_status.installed = false;

        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            m_status.error = QStringLiteral("cannot run %1")
                                 .arg(gccPath(m_status.binDir, kArch()));
        } else {
            const QString verOut = QString::fromLocal8Bit(out).trimmed();
            static const QRegularExpression re(
                QStringLiteral("\\)\\s+(\\d+(?:\\.\\d+)+)"));
            const QRegularExpressionMatch m = re.match(verOut);
            m_status.gccVersion = m.hasMatch() ? m.captured(1) : QString();

            if (m_status.gccVersion.isEmpty()) {
                m_status.error = QStringLiteral("cannot parse gcc version from: %1")
                                     .arg(verOut.section(QLatin1Char('\n'), 0, 0));
            } else if (m_status.gccVersion != tc().gccNeed) {
                m_status.error = QStringLiteral("wrong gcc version: %1 (expected %2)")
                                     .arg(m_status.gccVersion, tc().gccNeed);
            } else {
                m_status.installed = true;
            }
        }
        finishVerify(m_status);
        break;
    }

    default:
        break;
    }
}

void lbtoolchain::commitInstall()
{
    emit stageChanged(Stage::Committing);

    QJsonObject mark;
    mark.insert(QStringLiteral("version"), tc().version);
    mark.insert(QStringLiteral("platform"), platformKey());
    mark.insert(QStringLiteral("sha256"), tc().sha256);
    mark.insert(QStringLiteral("gcc"), tc().gccNeed);
    mark.insert(QStringLiteral("installedAt"),
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QFile marker(m_tmp + QStringLiteral("/.installed.json"));
    if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        marker.write(QJsonDocument(mark).toJson(QJsonDocument::Indented));
        marker.close();
    }

    // финальное перемещение
    if (QDir(m_dir).exists())
        QDir(m_dir).removeRecursively();
    if (!QDir().rename(m_tmp, m_dir)) {
        installFailed(QStringLiteral("cannot rename %1 to %2").arg(m_tmp, m_dir));
        return;
    }

    // архив больше не нужен
    if (m_request.keepArchive) {
        if (m_downloaded)
            QFile::rename(m_archive, m_cachedArchive);
    } else {
        if (m_downloaded)
            QFile::remove(m_archive);
        QFile::remove(m_cachedArchive);
    }

    finishInstall(true, QString());
}

void lbtoolchain::finishInstall(bool ok, const QString &error)
{
    m_operation = Operation::None;
    emit stageChanged(ok ? Stage::Done : Stage::Failed);

    QTimer::singleShot(0, this, [this, ok, error]() {
        emit isInstallFinished(ok, error);
    });
}

void lbtoolchain::installFailed(const QString &message)
{
    cleanInstallArtifacts();
    finishInstall(false, message);
}

void lbtoolchain::cleanInstallArtifacts()
{
    if (m_reply) {
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
    if (m_downloadFile) {
        m_downloadFile->close();
        delete m_downloadFile;
        m_downloadFile = nullptr;
    }
    if (m_hashFile) {
        m_hashFile->close();
        delete m_hashFile;
        m_hashFile = nullptr;
    }

    if (!m_tmp.isEmpty())
        QDir(m_tmp).removeRecursively();

    if (m_downloaded) {
        if (!m_archive.isEmpty())
            QFile::remove(m_archive);
        m_downloaded = false;
    } else if (!m_cachedArchive.isEmpty()) {
        QFile::remove(m_cachedArchive + QStringLiteral(".part"));
    }

    m_step = ProcessStep::None;
}

// --- проверка -----------------------------------------------------------

void lbtoolchain::verify()
{
    if (m_operation != Operation::None) {
        status st;
        st.version = tc().version;
        st.binDir  = binDir();
        st.error   = QStringLiteral("toolchain is busy");
        QTimer::singleShot(0, this, [this, st]() {
            emit isVerifyFinished(st);
        });
        return;
    }

    m_operation = Operation::Verify;
    m_status = status{};
    m_status.version = tc().version;
    m_status.binDir  = binDir();

    const QString gcc = gccPath(m_status.binDir, kArch());
    if (!QFileInfo::exists(gcc)) {
        m_status.error = QStringLiteral("not installed: %1").arg(gcc);
        finishVerify(m_status);
        return;
    }

    startProcess(ProcessStep::VerifyGcc, gcc,
                 {QStringLiteral("--version")}, m_status.binDir);
}

void lbtoolchain::finishVerify(const status &st)
{
    m_operation = Operation::None;
    QTimer::singleShot(0, this, [this, st]() {
        emit isVerifyFinished(st);
    });
}

// --- удаление -----------------------------------------------------------

void lbtoolchain::remove()
{
    if (m_operation != Operation::None) {
        const QString dir = installDir();
        QTimer::singleShot(0, this, [this, dir]() {
            emit isRemoveFinished(false, dir, QStringLiteral("toolchain is busy"));
        });
        return;
    }

    const QString dir = installDir();
    QString error;

    if (QDir(dir).exists() && !QDir(dir).removeRecursively()) {
        error = QStringLiteral("cannot remove %1").arg(dir);
    } else {
        // Убираем опустевший каталог toolchains, но не .../lbmbc целиком:
        // это AppConfigLocation приложения, там лежат его настройки.
        QDir root(cacheRoot());
        if (root.exists()) {
            const QStringList left =
                root.entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                               | QDir::Hidden | QDir::System);
            if (left.isEmpty())
                root.rmdir(cacheRoot());
        }
    }

    QTimer::singleShot(0, this, [this, dir, error]() {
        emit isRemoveFinished(error.isEmpty(), dir, error);
    });
}
