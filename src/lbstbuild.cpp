#include "lbstbuild.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>

#define LBMBC_STRINGIFY_INNER(x) #x
#define LBMBC_STRINGIFY(x) LBMBC_STRINGIFY_INNER(x)

namespace {

QString exeSuffix()
{
#ifdef Q_OS_WIN
    return QStringLiteral(".exe");
#else
    return QString();
#endif
}

bool copyFile(const QString &from, const QString &to, QString *error)
{
    QFile in(from);
    if (!in.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1: %2")
                     .arg(from, in.errorString());
        return false;
    }
    const QByteArray data = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        *error = QStringLiteral("cannot read %1: %2")
                     .arg(from, in.errorString());
        return false;
    }

    QFile out(to);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = QStringLiteral("cannot create %1: %2")
                     .arg(to, out.errorString());
        return false;
    }
    if (out.write(data) != data.size()) {
        *error = QStringLiteral("cannot write %1: %2")
                     .arg(to, out.errorString());
        return false;
    }
    return true;
}

bool writeText(const QString &path, const QByteArray &data, QString *error)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = QStringLiteral("cannot create %1: %2")
                     .arg(path, out.errorString());
        return false;
    }
    if (out.write(data) != data.size()) {
        *error = QStringLiteral("cannot write %1: %2")
                     .arg(path, out.errorString());
        return false;
    }
    return true;
}

QString existingIec2c(const QString &candidate)
{
    const QString trimmed = candidate.trimmed();
    if (trimmed.isEmpty())
        return QString();

    QString path = trimmed;
    if (QFileInfo(path).isDir())
        path = QDir(path).filePath(QStringLiteral("iec2c") + exeSuffix());

    if (QFileInfo(path).isFile())
        return QFileInfo(path).absoluteFilePath();
    return QString();
}

} // namespace

lbstbuild::lbstbuild(QObject *parent)
    : QObject(parent)
    , m_build(new lbbuild(this))
{
    connect(m_build.data(), &lbbuild::stageChanged,
            this, &lbstbuild::stageChanged);
    connect(m_build.data(), &lbbuild::outputLine,
            this, &lbstbuild::outputLine);
    connect(m_build.data(), &lbbuild::isPrepareFinished,
            this, &lbstbuild::isPrepareFinished);
    connect(m_build.data(), &lbbuild::isProbeFinished,
            this, &lbstbuild::isProbeFinished);
    connect(m_build.data(), &lbbuild::isLinkFinished,
            this, &lbstbuild::isLinkFinished);
}

lbstbuild::~lbstbuild()
{
    if (m_iecProcess) {
        m_iecProcess->disconnect(this);
        if (m_iecProcess->state() != QProcess::NotRunning)
            m_iecProcess->kill();
        m_iecProcess = nullptr;
    }
}

bool lbstbuild::isBusy() const
{
    return m_phase != Phase::None
           || (m_build && m_build->isBusy());
}

QString lbstbuild::buildDir() const
{
    return m_build ? m_build->buildDir() : QString();
}

QString lbstbuild::arch() const
{
    return m_build ? m_build->arch()
                   : QStringLiteral("xtensa-esp32s3-elf");
}

// --- public API -------------------------------------------------------------

void lbstbuild::prepare(const lbbuild::request &req)
{
    if (m_phase != Phase::None || (m_build && m_build->isBusy())) {
        QTimer::singleShot(0, this, [this]() {
            emit isPrepareFinished(false, QStringLiteral("build is busy"));
        });
        return;
    }

    m_phase = Phase::Iec2c;
    m_request = req;
    m_iecOutput.clear();
    m_iecErrorReported = false;
    m_stTmp.reset();
    m_stDir.clear();
    m_sourceFile = QFileInfo(req.sourceFile).absoluteFilePath();

    emit stageChanged(lbbuild::Stage::Resolving);

    if (!QFileInfo(m_sourceFile).isFile()) {
        failPrepare(QStringLiteral("source file not found: %1")
                        .arg(req.sourceFile));
        return;
    }

    const QString iec2c = findIec2c();
    if (iec2c.isEmpty()) {
        failPrepare(QStringLiteral("iec2c not found; set LBMBC_IEC2C, "
                                   "place iec2c next to lbmbc, or add it to PATH"));
        return;
    }

    QString error;
    if (!prepareResources(&error)) {
        failPrepare(error);
        return;
    }
    if (!startIec2c(iec2c, &error)) {
        failPrepare(error);
        return;
    }
}

void lbstbuild::probe()
{
    if (m_build)
        m_build->probe();
}

void lbstbuild::link(quint32 textAddr, quint32 dataAddr,
                     quint32 bssAddr, quint32 textOffset,
                     quint32 textExtra)
{
    if (m_build)
        m_build->link(textAddr, dataAddr, bssAddr, textOffset, textExtra);
}

// --- iec2c ------------------------------------------------------------------

QString lbstbuild::findIec2c()
{
    QString path = existingIec2c(qEnvironmentVariable("LBMBC_IEC2C"));
    if (!path.isEmpty())
        return path;

    path = existingIec2c(QDir(QCoreApplication::applicationDirPath())
                             .filePath(QStringLiteral("iec2c") + exeSuffix()));
    if (!path.isEmpty())
        return path;

#ifdef LBMBC_IEC2C_PATH
    path = existingIec2c(
        QString::fromLatin1(LBMBC_STRINGIFY(LBMBC_IEC2C_PATH)));
    if (!path.isEmpty())
        return path;
#endif

    path = QStandardPaths::findExecutable(QStringLiteral("iec2c"));
    if (!path.isEmpty() && QFileInfo(path).isFile())
        return QFileInfo(path).absoluteFilePath();

    return QString();
}

bool lbstbuild::prepareResources(QString *error)
{
    m_stTmp.reset(new QTemporaryDir(
        QDir::tempPath() + QStringLiteral("/lbmbc-st-XXXXXX")));
    if (!m_stTmp->isValid()) {
        *error = QStringLiteral("cannot create a temporary ST directory in %1")
                     .arg(QDir::tempPath());
        return false;
    }
    m_stDir = m_stTmp->path();

    const QString includeDir = m_stDir + QStringLiteral("/include");
    const QString libDir = m_stDir + QStringLiteral("/lib");
    const QString outDir = m_stDir + QStringLiteral("/out");
    if (!QDir().mkpath(includeDir) || !QDir().mkpath(libDir)
        || !QDir().mkpath(outDir)) {
        *error = QStringLiteral("cannot create ST directories in %1").arg(m_stDir);
        return false;
    }

    const auto copyDir = [error](const QString &resourceDir,
                                 const QString &targetDir) {
        const QDir dir(resourceDir);
        const QStringList files = dir.entryList(QDir::Files);
        if (files.isEmpty()) {
            *error = QStringLiteral("ST runtime resources missing: %1")
                         .arg(resourceDir);
            return false;
        }
        const QDir target(targetDir);
        for (const QString &name : files) {
            if (!copyFile(dir.filePath(name), target.filePath(name), error))
                return false;
        }
        return true;
    };

    if (!copyDir(QStringLiteral(":/lbst/include"), includeDir))
        return false;
    if (!copyDir(QStringLiteral(":/lbst/lib"), libDir))
        return false;
    return true;
}

bool lbstbuild::startIec2c(const QString &iec2c, QString *error)
{
    m_iecProcess = new QProcess(this);
    connect(m_iecProcess, &QProcess::readyReadStandardOutput,
            this, &lbstbuild::onIecReadyRead);
    connect(m_iecProcess, &QProcess::readyReadStandardError,
            this, &lbstbuild::onIecReadyRead);
    connect(m_iecProcess,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &lbstbuild::onIecFinished);
    connect(m_iecProcess, &QProcess::errorOccurred,
            this, &lbstbuild::onIecErrorOccurred);

    m_iecProcess->setWorkingDirectory(m_stDir);
    m_iecProcess->setProgram(iec2c);
    m_iecProcess->setArguments({
        QStringLiteral("-T"), m_stDir + QStringLiteral("/out"),
        QStringLiteral("-I"), m_stDir + QStringLiteral("/lib"),
        QStringLiteral("-c"),
        QStringLiteral("-O"), QStringLiteral("l"),
        m_sourceFile,
    });
    m_iecProcess->start();
    Q_UNUSED(error);
    return true;
}

void lbstbuild::onIecReadyRead()
{
    if (!m_iecProcess)
        return;
    m_iecOutput += m_iecProcess->readAllStandardOutput();
    m_iecOutput += m_iecProcess->readAllStandardError();
}

void lbstbuild::onIecErrorOccurred(QProcess::ProcessError error)
{
    if (m_phase != Phase::Iec2c || m_iecErrorReported)
        return;
    if (error != QProcess::FailedToStart)
        return;

    m_iecErrorReported = true;
    const QString reason = m_iecProcess
                               ? m_iecProcess->errorString()
                               : QString();
    failPrepare(QStringLiteral("cannot start iec2c: %1").arg(reason));
}

void lbstbuild::onIecFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_phase != Phase::Iec2c || !m_iecProcess)
        return;

    m_iecOutput += m_iecProcess->readAllStandardOutput();
    m_iecOutput += m_iecProcess->readAllStandardError();

    const bool failed = exitStatus != QProcess::NormalExit || exitCode != 0;
    if (failed) {
        QString message = QStringLiteral("iec2c failed");
        if (exitStatus != QProcess::NormalExit)
            message += QStringLiteral(" (crashed)");
        else
            message += QStringLiteral(" (exit code %1)").arg(exitCode);
        const QString output = QString::fromLocal8Bit(m_iecOutput).trimmed();
        if (!output.isEmpty())
            message += QStringLiteral(": ") + output;
        failPrepare(message);
        return;
    }

    const QStringList lines = QString::fromLocal8Bit(m_iecOutput).split(QLatin1Char('\n'));
    for (QString line : lines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (!line.trimmed().isEmpty())
            emit outputLine(line);
    }

    cleanupIecProcess();

    QString error;
    if (!generateHeaders(&error)) {
        failPrepare(error);
        return;
    }
    if (!writeMerged(&error)) {
        failPrepare(error);
        return;
    }
    if (!startBuild(&error)) {
        failPrepare(error);
        return;
    }
}

void lbstbuild::cleanupIecProcess()
{
    if (!m_iecProcess)
        return;
    QProcess *process = m_iecProcess;
    m_iecProcess = nullptr;
    process->disconnect(this);
    process->deleteLater();
}

// --- generated files --------------------------------------------------------

bool lbstbuild::generateHeaders(QString *error)
{
    const QString outDir = m_stDir + QStringLiteral("/out");
    const QString pousHPath = outDir + QStringLiteral("/POUS.h");
    const QString pousCPath = outDir + QStringLiteral("/POUS.c");

    if (!QFileInfo(pousHPath).isFile() || !QFileInfo(pousCPath).isFile()) {
        *error = QStringLiteral("iec2c did not produce POUS.h and POUS.c");
        return false;
    }

    QFile pousHFile(pousHPath);
    if (!pousHFile.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1: %2")
                     .arg(pousHPath, pousHFile.errorString());
        return false;
    }
    const QString pousH = QString::fromUtf8(pousHFile.readAll());

    QFile pousCFile(pousCPath);
    if (!pousCFile.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1: %2")
                     .arg(pousCPath, pousCFile.errorString());
        return false;
    }
    const QString pousC = QString::fromUtf8(pousCFile.readAll());

    static const QRegularExpression programRe(
        QStringLiteral("^//\\s*PROGRAM\\s+([A-Za-z_][A-Za-z0-9_]*)\\s*$"),
        QRegularExpression::MultilineOption);
    QStringList programs;
    QRegularExpressionMatchIterator it = programRe.globalMatch(pousH);
    while (it.hasNext())
        programs << it.next().captured(1);

    if (programs.isEmpty()) {
        *error = QStringLiteral("no PROGRAM found in POUS.h");
        return false;
    }
    if (programs.size() > 1) {
        *error = QStringLiteral("expected exactly one PROGRAM in POUS.h, "
                                "found %1: %2")
                     .arg(programs.size())
                     .arg(programs.join(QStringLiteral(", ")));
        return false;
    }

    const QString prog = programs.constFirst();
    static const QRegularExpression functionRe(
        QStringLiteral("\\bvoid\\s+([A-Za-z_][A-Za-z0-9_]*)_(init|body)__\\s*\\("));
    bool haveInit = false;
    bool haveBody = false;
    QRegularExpressionMatchIterator fnIt = functionRe.globalMatch(pousC);
    while (fnIt.hasNext()) {
        const QRegularExpressionMatch match = fnIt.next();
        if (match.captured(1) != prog)
            continue;
        if (match.captured(2) == QLatin1String("init"))
            haveInit = true;
        else
            haveBody = true;
    }
    if (!haveInit || !haveBody) {
        *error = QStringLiteral("POUS.c has no %1_init__/%1_body__ functions")
                     .arg(prog);
        return false;
    }

    const QString content = QStringLiteral(
        "#include \"iec_glue.h\"           /* for struct dheader */\n"
        "#include \"POUS.h\"               /* for `%1' (e.g. %1) */\n"
        "\n"
        "struct theader __attribute__((section(\".theader\"))) header = {\n"
        "    .magic = IEC_GLUE_MAGIC,\n"
        "    .objsz = sizeof(%1),\n"
        "    .init = (void*)%1_init__,      /* obj types not known to plcprog.c ... */\n"
        "    .run = (void*)%1_body__,        /* ... have to cast to void* */\n"
        "};\n"
        "\n"
        "/* .data segment header with pointers to firmware functions callable\n"
        "   from IEC program.  No init here.  The header is filled with actual\n"
        "   pointers to functions in plcprog.c when loading .data of an IEC\n"
        "   program in RAM */\n"
        "struct dheader __attribute__((section(\".dheader\"))) dheader;\n"
        "\n"
        "/* iec_glue.h arranged for this fn to be called by users\n"
        "   of __CURRENT_TIME (timer.txt and rtc.txt FBs) */\n"
        "IEC_TIMESPEC\n"
        "iec_glue_get_current_time_call ()\n"
        "{\n"
        "    return dheader.get_current_time();\n"
        "}\n").arg(prog);

    const QString headersPath = m_stDir + QStringLiteral("/headers.c");
    if (!writeText(headersPath, content.toUtf8(), error))
        return false;
    return true;
}

bool lbstbuild::writeMerged(QString *error)
{
    const QString outDir = m_stDir + QStringLiteral("/out");
    QFile hFile(outDir + QStringLiteral("/POUS.h"));
    if (!hFile.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1: %2")
                     .arg(hFile.fileName(), hFile.errorString());
        return false;
    }
    QFile cFile(outDir + QStringLiteral("/POUS.c"));
    if (!cFile.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open %1: %2")
                     .arg(cFile.fileName(), cFile.errorString());
        return false;
    }

    QByteArray merged = hFile.readAll();
    merged += '\n';
    merged += cFile.readAll();

    const QString mergedPath = m_stDir + QStringLiteral("/merged.c");
    return writeText(mergedPath, merged, error);
}

bool lbstbuild::startBuild(QString *error)
{
    lbbuild::request req = m_request;
    req.sourceFile = m_stDir + QStringLiteral("/merged.c");
    req.headersSource = m_stDir + QStringLiteral("/headers.c");
    req.extraIncludeDirs = QStringList{
        m_stDir + QStringLiteral("/include"),
        m_stDir + QStringLiteral("/out"),
    };

    m_phase = Phase::None;
    m_build->prepare(req);
    Q_UNUSED(error);
    return true;
}

void lbstbuild::failPrepare(const QString &error)
{
    m_phase = Phase::None;
    cleanupIecProcess();
    emit stageChanged(lbbuild::Stage::Failed);
    QTimer::singleShot(0, this, [this, error]() {
        emit isPrepareFinished(false, error);
    });
}
