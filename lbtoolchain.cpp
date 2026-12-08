#include "lbtoolchain.h"

#include <cstdio>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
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
#include <QUrl>

#ifdef Q_OS_WIN
#  include <io.h>
#else
#  include <unistd.h>
#endif

namespace {

// --- закреплённая версия ------------------------------------------------

inline QString tcUrl()
{
    return QStringLiteral(
        "https://github.com/espressif/crosstool-NG/releases/download/"
        "esp-13.2.0_20240530/"
        "xtensa-esp-elf-13.2.0_20240530-x86_64-w64-mingw32_hotfix.zip");
}

inline QString tcSha256()
{
    return QStringLiteral(
        "155ee97b531236e6a7c763395c68ca793e55e74d2cb4d38a23057a153e01e7d0");
}

inline QString tcVersion() { return QStringLiteral("esp-13.2.0_20240530"); }
inline QString tcRootDir() { return QStringLiteral("xtensa-esp-elf"); }
inline QString tcGccNeed() { return QStringLiteral("13.2.0"); }

constexpr qint64 tcArchiveSize  = 269831985;   // 257 МиБ
constexpr qint64 tcUnpackedSize = 889452356;   // 848 МиБ

inline QString kArch()
{
    return QStringLiteral("xtensa-esp32s3-elf");
}

// --- состояние ----------------------------------------------------------

// Функция вместо глобального объекта: избегаем статической инициализации
// и предупреждения clazy-non-pod-global-static.
lbtoolchain::progress_fn &progressHook()
{
    static lbtoolchain::progress_fn hook;
    return hook;
}

bool &quietFlag()
{
    static bool quiet = false;
    return quiet;
}

#ifdef Q_OS_WIN
constexpr QChar kPathSep = QLatin1Char(';');
inline bool isTty(FILE *f) { return _isatty(_fileno(f)) != 0; }
#else
constexpr QChar kPathSep = QLatin1Char(':');
inline bool isTty(FILE *f) { return ::isatty(fileno(f)) != 0; }
#endif

QString exeSuffix()
{
#ifdef Q_OS_WIN
    return QStringLiteral(".exe");
#else
    return QString();
#endif
}

void reportProgress(qint64 received, qint64 total)
{
    if (progressHook()) {
        progressHook()(received, total);
        return;
    }
    if (quietFlag() || !isTty(stderr))
        return;

    if (total > 0) {
        const int pct = static_cast<int>(received * 100 / total);
        std::fprintf(stderr, "\r  %3d%%  %lld / %lld MiB",
                     pct,
                     static_cast<long long>(received >> 20),
                     static_cast<long long>(total >> 20));
    } else {
        std::fprintf(stderr, "\r  %lld MiB",
                     static_cast<long long>(received >> 20));
    }
    std::fflush(stderr);
}

void finishProgressLine()
{
    if (!progressHook() && !quietFlag() && isTty(stderr))
        std::fprintf(stderr, "\n");
}

// --- вспомогательное ----------------------------------------------------

QString fileSha256(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return QString();

    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&f))
        return QString();

    return QString::fromLatin1(hash.result().toHex());
}

bool downloadFile(const QUrl &url, const QString &dest, QString *err)
{
    QNetworkAccessManager nam;
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("lbmbc"));
    req.setTransferTimeout(60000);

    QNetworkReply *reply = nam.get(req);

    QFile out(dest);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err)
            *err = QStringLiteral("cannot create %1: %2").arg(dest, out.errorString());
        reply->abort();
        reply->deleteLater();
        return false;
    }

    QEventLoop loop;
    QObject::connect(reply, &QNetworkReply::readyRead, &loop,
                     [&]() { out.write(reply->readAll()); });
    QObject::connect(reply, &QNetworkReply::downloadProgress, &loop,
                     [](qint64 received, qint64 total) {
                         reportProgress(received, total);
                     });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();

    out.write(reply->readAll());
    out.close();
    finishProgressLine();

    const bool ok = (reply->error() == QNetworkReply::NoError);
    if (!ok) {
        if (err) {
            *err = QStringLiteral("download failed: %1").arg(reply->errorString());
            if (reply->error() == QNetworkReply::SslHandshakeFailedError)
                *err += QStringLiteral(" (no Qt TLS backend: make sure the Qt 'tls' "
                                       "plugins are deployed or set QT_PLUGIN_PATH)");
        }
        QFile::remove(dest);
    }
    reply->deleteLater();
    return ok;
}

bool unpackZip(const QString &archive, const QString &dest, QString *err)
{
    if (!QDir().mkpath(dest)) {
        if (err)
            *err = QStringLiteral("cannot create %1").arg(dest);
        return false;
    }

    QProcess p;
    p.setProgram(QStringLiteral("tar"));
    p.setArguments({QStringLiteral("-xf"),
                    QDir::toNativeSeparators(archive),
                    QStringLiteral("-C"),
                    QDir::toNativeSeparators(dest)});
    p.start();

    if (!p.waitForStarted(15000)) {
        if (err)
            *err = QStringLiteral("cannot start tar: %1").arg(p.errorString());
        return false;
    }
    p.waitForFinished(-1);

    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        const QString se = QString::fromLocal8Bit(p.readAllStandardError()).trimmed();
        if (err)
            *err = QStringLiteral("tar failed (%1): %2").arg(p.exitCode()).arg(se);
        return false;
    }
    return true;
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

} // namespace

// --- публичное API ------------------------------------------------------

QString lbtoolchain::version()  { return tcVersion(); }
QString lbtoolchain::gccNeed()  { return tcGccNeed(); }

QString lbtoolchain::cacheRoot()
{
    // AppConfigLocation с organizationName=LogicBox и applicationName=lbmbc
    // даёт %LOCALAPPDATA%\LogicBox\lbmbc на Windows — рядом с настройками.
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
    return cacheRoot() + QLatin1Char('/') + tcVersion();
}

QString lbtoolchain::binDir()
{
    return installDir() + QLatin1Char('/') + tcRootDir() + QStringLiteral("/bin");
}

QString lbtoolchain::archivePath()
{
#ifdef Q_OS_WIN
    const QString platform = QStringLiteral("win64");
#else
    const QString platform = QStringLiteral("linux-x86_64");
#endif
    return cacheRoot() + QLatin1Char('/') + tcVersion()
           + QLatin1Char('-') + platform + QStringLiteral(".zip");
}

QString lbtoolchain::gccPath(const QString &bin, const QString &arch)
{
    return bin + QLatin1Char('/') + arch + QStringLiteral("-gcc") + exeSuffix();
}

QString lbtoolchain::runGccVersion(const QString &bin, const QString &arch)
{
    const QString gcc = gccPath(bin, arch);
    if (!QFileInfo::exists(gcc))
        return QString();

    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"),
               QDir::toNativeSeparators(bin) + kPathSep
                   + env.value(QStringLiteral("PATH")));
    p.setProcessEnvironment(env);
    p.setProgram(gcc);
    p.setArguments({QStringLiteral("--version")});
    p.start();

    if (!p.waitForFinished(20000)) {
        p.kill();
        return QString();
    }
    if (p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)
        return QString();

    return QString::fromLocal8Bit(p.readAllStandardOutput()).trimmed();
}

lbtoolchain::status lbtoolchain::verify()
{
    status st;
    st.version = tcVersion();
    st.binDir  = binDir();

    const QString gcc = gccPath(st.binDir, kArch());
    if (!QFileInfo::exists(gcc)) {
        st.error = QStringLiteral("not installed: %1").arg(gcc);
        return st;
    }

    const QString out = runGccVersion(st.binDir, kArch());
    if (out.isEmpty()) {
        st.error = QStringLiteral("cannot run %1").arg(gcc);
        return st;
    }

    static const QRegularExpression re(QStringLiteral("\\)\\s+(\\d+(?:\\.\\d+)+)"));
    const QRegularExpressionMatch m = re.match(out);
    st.gccVersion = m.hasMatch() ? m.captured(1) : QString();

    if (st.gccVersion.isEmpty()) {
        st.error = QStringLiteral("cannot parse gcc version from: %1")
                       .arg(out.section(QLatin1Char('\n'), 0, 0));
        return st;
    }
    if (st.gccVersion != tcGccNeed()) {
        st.error = QStringLiteral("wrong gcc version: %1 (expected %2)")
                       .arg(st.gccVersion, tcGccNeed());
        return st;
    }

    st.installed = true;
    return st;
}

bool lbtoolchain::isInstalled()
{
    return verify().installed;
}

bool lbtoolchain::install(const QString &fromFile, const QString &url,
                          bool keepArchive, QString *err)
{
#ifndef Q_OS_WIN
    Q_UNUSED(fromFile);
    Q_UNUSED(url);
    Q_UNUSED(keepArchive);
    if (err)
        *err = QStringLiteral("toolchain install is implemented for Windows only");
    return false;
#else
    const auto fail = [err](const QString &m) {
        if (err)
            *err = m;
        return false;
    };

    if (fromFile.isEmpty() && url.isEmpty() && isInstalled())
        return true;

    const QString dir = installDir();
    const QString tmp = dir + QStringLiteral(".tmp");
    const QString zip = archivePath();

    if (!QDir().mkpath(cacheRoot()))
        return fail(QStringLiteral("cannot create %1").arg(cacheRoot()));

    const QStorageInfo si(cacheRoot());
    const qint64 need = tcArchiveSize + tcUnpackedSize + (64LL << 20);
    if (si.isValid() && si.bytesAvailable() >= 0 && si.bytesAvailable() < need)
        return fail(QStringLiteral("not enough disk space in %1: need %2 MiB, have %3 MiB")
                        .arg(cacheRoot())
                        .arg(need >> 20)
                        .arg(si.bytesAvailable() >> 20));

    // остатки прошлой попытки
    QDir(tmp).removeRecursively();
    QFile::remove(zip);
    QFile::remove(zip + QStringLiteral(".part"));

    // архив: локальный или скачанный
    bool downloaded = false;
    QString archive = fromFile;

    if (archive.isEmpty()) {
        archive = zip + QStringLiteral(".part");
        if (!downloadFile(QUrl(url.isEmpty() ? tcUrl() : url), archive, err))
            return false;
        downloaded = true;
    } else if (!QFileInfo::exists(archive)) {
        return fail(QStringLiteral("archive not found: %1").arg(archive));
    }

    // контрольная сумма
    const QString got = fileSha256(archive);
    if (got.compare(tcSha256(), Qt::CaseInsensitive) != 0) {
        if (downloaded)
            QFile::remove(archive);
        return fail(QStringLiteral("sha256 mismatch: expected %1, got %2")
                        .arg(tcSha256(), got));
    }

    // распаковка
    if (!unpackZip(archive, tmp, err)) {
        QDir(tmp).removeRecursively();
        if (downloaded)
            QFile::remove(archive);
        return false;
    }

    // проверка раскладки
    const QString tmpBin = tmp + QLatin1Char('/') + tcRootDir() + QStringLiteral("/bin");
    if (!QFileInfo::exists(gccPath(tmpBin, kArch()))) {
        QDir(tmp).removeRecursively();
        if (downloaded)
            QFile::remove(archive);
        return fail(QStringLiteral("unexpected archive layout, no %1")
                        .arg(gccPath(tmpBin, kArch())));
    }

    // проверка версии
    const QString verOut = runGccVersion(tmpBin, kArch());
    if (!verOut.contains(tcGccNeed())) {
        QDir(tmp).removeRecursively();
        if (downloaded)
            QFile::remove(archive);
        return fail(QStringLiteral("unexpected gcc version: %1")
                        .arg(verOut.section(QLatin1Char('\n'), 0, 0)));
    }

    // маркер
    QJsonObject mark;
    mark.insert(QStringLiteral("version"), tcVersion());
    mark.insert(QStringLiteral("sha256"), tcSha256());
    mark.insert(QStringLiteral("gcc"), tcGccNeed());
    mark.insert(QStringLiteral("installedAt"),
                QDateTime::currentDateTimeUtc().toString(Qt::ISODate));

    QFile mf(tmp + QStringLiteral("/.installed.json"));
    if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        mf.write(QJsonDocument(mark).toJson(QJsonDocument::Indented));
        mf.close();
    }

    // финальное перемещение
    if (QDir(dir).exists())
        QDir(dir).removeRecursively();
    if (!QDir().rename(tmp, dir))
        return fail(QStringLiteral("cannot rename %1 to %2").arg(tmp, dir));

    // архив больше не нужен
    if (keepArchive) {
        if (downloaded)
            QFile::rename(archive, zip);
    } else {
        if (downloaded)
            QFile::remove(archive);
        QFile::remove(zip);
    }

    return true;
#endif
}

bool lbtoolchain::remove(QString *err)
{
    const QString dir = installDir();
    if (QDir(dir).exists() && !QDir(dir).removeRecursively()) {
        if (err)
            *err = QStringLiteral("cannot remove %1").arg(dir);
        return false;
    }

    // Убираем опустевший каталог toolchains, но не .../lbmbc целиком:
    // это AppConfigLocation приложения, там лежат его настройки.
    QDir root(cacheRoot());
    if (root.exists()) {
        const QStringList left = root.entryList(QDir::AllEntries | QDir::NoDotAndDotDot
                                                | QDir::Hidden | QDir::System);
        if (left.isEmpty())
            root.rmdir(cacheRoot());
    }

    return true;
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

void lbtoolchain::setProgress(progress_fn fn)
{
    progressHook() = std::move(fn);
}

void lbtoolchain::setQuiet(bool quiet)
{
    quietFlag() = quiet;
}
