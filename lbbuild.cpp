#include "lbbuild.h"
#include "lbtoolchain.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTimer>

namespace {

// Адреса берутся из цели `make size` в plcprog/c/Makefile. Они нужны только
// для измерения размеров сегментов; в образ они не попадают.
constexpr quint32 kProbeText = 0x42880000u;
constexpr quint32 kProbeData = 0x3c7e0000u;
constexpr quint32 kProbeBss  = 0x3c7f0000u;

#ifdef Q_OS_WIN
constexpr QChar kPathSep = QLatin1Char(';');

QString exeSuffix()
{
    return QStringLiteral(".exe");
}
#else
constexpr QChar kPathSep = QLatin1Char(':');

QString exeSuffix()
{
    return QString();
}
#endif

QString hex32(quint32 value)
{
    // Нижний регистр и ровно 8 цифр — как sprintf("0x%08x") в lbupload.
    return QStringLiteral("0x%1").arg(value, 8, 16, QLatin1Char('0'));
}

bool copyResource(const QString &from, const QString &to, QString *error)
{
    QFile in(from);
    if (!in.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open resource %1: %2")
                     .arg(from, in.errorString());
        return false;
    }

    const QByteArray data = in.readAll();
    if (in.error() != QFileDevice::NoError) {
        *error = QStringLiteral("cannot read resource %1: %2")
                     .arg(from, in.errorString());
        return false;
    }

    QFile out(to);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = QStringLiteral("cannot create %1: %2").arg(to, out.errorString());
        return false;
    }
    if (out.write(data) != data.size()) {
        *error = QStringLiteral("cannot write %1: %2").arg(to, out.errorString());
        return false;
    }
    return true;
}

} // namespace

lbbuild::lbbuild(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<lbbuild::sizes>();
    qRegisterMetaType<lbbuild::image>();
}

lbbuild::~lbbuild() = default;

bool lbbuild::isBusy() const
{
    return m_phase != Phase::None;
}

QString lbbuild::buildDir() const
{
    return m_buildDir;
}

QString lbbuild::arch() const
{
    return m_arch;
}

QString lbbuild::normalizeArch(const QString &arch)
{
    const QString a = arch.trimmed().toLower();
    if (a.isEmpty() || a == QLatin1String("esp32s3")
        || a == QLatin1String("lb241") || a == QLatin1String("bcbase3")
        || a == QLatin1String("xtensa-esp32s3-elf")) {
        return QStringLiteral("xtensa-esp32s3-elf");
    }
    if (a == QLatin1String("esp32") || a == QLatin1String("lb340")
        || a == QLatin1String("xtensa-esp32-elf")) {
        return QStringLiteral("xtensa-esp32-elf");
    }
    return QString();
}

// --- публичное API ------------------------------------------------------

void lbbuild::prepare(const lbbuild::request &req)
{
    if (m_phase != Phase::None) {
        QTimer::singleShot(0, this, [this]() {
            emit isPrepareFinished(false, QStringLiteral("build is busy"));
        });
        return;
    }

    reset();
    m_phase = Phase::Prepare;
    emit stageChanged(Stage::Resolving);

    QString error;
    if (!resolve(req, &error)) {
        finishPrepare(false, error);
        return;
    }
    if (!writeInputs(req, &error)) {
        finishPrepare(false, error);
        return;
    }

    emit stageChanged(Stage::Compiling);

    QStringList cflags = {
        QStringLiteral("-I./include"),
        QStringLiteral("-g"),
        QStringLiteral("-Wall"),
        QStringLiteral("-fno-function-sections"),
        QStringLiteral("-fno-data-sections"),
        QStringLiteral("-mtext-section-literals"),
        QStringLiteral("-mlongcalls"),
        QStringLiteral("-Os"),
        QStringLiteral("-mauto-litpools"),
        QStringLiteral("-Wno-unused-function"),
    };
    for (const QString &dir : req.extraIncludeDirs) {
        if (!dir.isEmpty())
            cflags << (QStringLiteral("-I") + dir);
    }
    const QStringList removeSections = {
        QStringLiteral("--remove-section=.xt.lit"),
        QStringLiteral("--remove-section=.xt.prop"),
        QStringLiteral("--remove-section=.comment"),
        QStringLiteral("--remove-section=.xtensa.info"),
    };

    QList<task> tasks;

    const auto addTool = [&](const QString &source, const QString &object) {
        task compile;
        compile.program = m_gcc;
        compile.label = QStringLiteral("gcc %1").arg(QFileInfo(source).fileName());
        compile.stage = Stage::Compiling;
        compile.args = cflags;
        compile.args << QStringLiteral("-c") << source
                     << QStringLiteral("-o") << object;
        tasks << compile;

        task strip;
        strip.program = m_objcopy;
        strip.label = QStringLiteral("objcopy %1").arg(QFileInfo(object).fileName());
        strip.args = removeSections;
        strip.args << object;
        tasks << strip;
    };

    addTool(m_buildDir + QStringLiteral("/src/headers.c"),
            m_buildDir + QStringLiteral("/headers.o"));
    addTool(m_buildDir + QStringLiteral("/src/lbyield.c"),
            m_buildDir + QStringLiteral("/lbyield.o"));
    addTool(m_sourceFile,
            m_buildDir + QStringLiteral("/compiled.o"));

    task archive;
    archive.program = m_ar;
    archive.label = QStringLiteral("ar objs.a");
    archive.stage = Stage::Archiving;
    archive.quiet = true;
    archive.args = {
        QStringLiteral("r"),
        m_buildDir + QStringLiteral("/objs.a"),
        m_buildDir + QStringLiteral("/headers.o"),
        m_buildDir + QStringLiteral("/lbyield.o"),
        m_buildDir + QStringLiteral("/compiled.o"),
    };
    tasks << archive;

    run(tasks);
}

void lbbuild::probe()
{
    if (m_phase != Phase::None) {
        QTimer::singleShot(0, this, [this]() {
            emit isProbeFinished(false, sizes{},
                                 QStringLiteral("build is busy"));
        });
        return;
    }
    if (!m_prepared) {
        QTimer::singleShot(0, this, [this]() {
            emit isProbeFinished(false, sizes{},
                                 QStringLiteral("prepare() must be called first"));
        });
        return;
    }

    m_phase = Phase::Probe;

    QString error;
    if (!writeLinkerScript(kProbeText, kProbeData, kProbeBss, &error)) {
        fail(error);
        return;
    }

    run(linkTasks());
}

void lbbuild::link(quint32 textAddr, quint32 dataAddr,
                   quint32 bssAddr, quint32 textOffset,
                   quint32 textExtra)
{
    if (m_phase != Phase::None) {
        QTimer::singleShot(0, this, [this]() {
            emit isLinkFinished(false, image{},
                                QStringLiteral("build is busy"));
        });
        return;
    }
    if (!m_probed) {
        QTimer::singleShot(0, this, [this]() {
            emit isLinkFinished(false, image{},
                                QStringLiteral("probe() must be called first"));
        });
        return;
    }

    m_phase = Phase::Link;
    m_linkText = textAddr;
    m_linkData = dataAddr;
    m_linkBss = bssAddr;
    m_linkOffset = textOffset;
    m_linkTextExtra = textExtra;

    QString error;
    if (!writeLinkerScript(textAddr, dataAddr, bssAddr, &error)) {
        fail(error);
        return;
    }

    run(linkTasks());
}

// --- подготовка ---------------------------------------------------------

bool lbbuild::resolve(const request &req, QString *error)
{
    m_sourceFile = QFileInfo(req.sourceFile).absoluteFilePath();
    if (!QFileInfo(m_sourceFile).isFile()) {
        *error = QStringLiteral("source file not found: %1").arg(req.sourceFile);
        return false;
    }
    if (QFileInfo(m_sourceFile).suffix().compare(QLatin1String("c"),
                                                 Qt::CaseInsensitive) != 0) {
        *error = QStringLiteral("expected a .c source file: %1").arg(req.sourceFile);
        return false;
    }
    if (!req.headersSource.isEmpty()
        && !QFileInfo(req.headersSource).isFile()) {
        *error = QStringLiteral("headers source not found: %1").arg(req.headersSource);
        return false;
    }

    const QString arch =
        normalizeArch(req.arch.isEmpty() ? QStringLiteral("esp32s3") : req.arch);
    if (arch.isEmpty()) {
        *error = QStringLiteral("unsupported architecture: %1").arg(req.arch);
        return false;
    }
    m_arch = arch;

    QString resolveError;
    const QString bin = lbtoolchain::resolve(req.toolchainDir, &resolveError);
    if (bin.isEmpty()) {
        *error = resolveError.isEmpty()
                     ? QStringLiteral("toolchain not found")
                     : resolveError;
        return false;
    }
    m_toolBin = bin;

    m_gcc = tool(QStringLiteral("gcc"));
    m_objcopy = tool(QStringLiteral("objcopy"));
    m_ar = tool(QStringLiteral("ar"));

    const QStringList required = {m_gcc, m_objcopy, m_ar};
    for (const QString &path : required) {
        if (!QFileInfo::exists(path)) {
            *error = QStringLiteral("missing tool: %1").arg(path);
            return false;
        }
    }

    if (req.buildDir.isEmpty()) {
        m_tmpDir.reset(new QTemporaryDir(
            QDir::tempPath() + QStringLiteral("/lbmbc-build-XXXXXX")));
        m_tmpDir->setAutoRemove(!req.keepBuildDir);
        if (!m_tmpDir->isValid()) {
            *error = QStringLiteral("cannot create a temporary build directory in %1")
                         .arg(QDir::tempPath());
            return false;
        }
        m_buildDir = m_tmpDir->path();
        return true;
    }

    const QDir dir(req.buildDir);
    if (dir.exists()) {
        const QStringList entries = dir.entryList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        if (!entries.isEmpty()) {
            *error = QStringLiteral("build directory is not empty: %1")
                         .arg(req.buildDir);
            return false;
        }
    } else if (!QDir().mkpath(req.buildDir)) {
        *error = QStringLiteral("cannot create build directory: %1").arg(req.buildDir);
        return false;
    }
    m_buildDir = QDir(req.buildDir).absolutePath();
    return true;
}

bool lbbuild::writeInputs(const request &req, QString *error)
{
    const QString include = m_buildDir + QStringLiteral("/include");
    const QString src = m_buildDir + QStringLiteral("/src");
    if (!QDir().mkpath(include) || !QDir().mkpath(src)) {
        *error = QStringLiteral("cannot create build subdirectories in %1")
                     .arg(m_buildDir);
        return false;
    }

    const QString headersSource = req.headersSource.isEmpty()
                                      ? QStringLiteral(":/lbbuild/src/headers.c")
                                      : req.headersSource;
    if (!copyResource(headersSource, src + QStringLiteral("/headers.c"), error))
        return false;

    struct file {
        const char *resource;
        QString target;
    };
    const file files[] = {
        { ":/lbbuild/include/logicbox.h",
          include + QStringLiteral("/logicbox.h") },
        { ":/lbbuild/include/lbyield.h",
          include + QStringLiteral("/lbyield.h") },
        { ":/lbbuild/include/plcprog_c_glue.h",
          include + QStringLiteral("/plcprog_c_glue.h") },
        { ":/lbbuild/src/lbyield.c",
          src + QStringLiteral("/lbyield.c") },
    };

    for (const file &f : files) {
        if (!copyResource(QString::fromLatin1(f.resource), f.target, error))
            return false;
    }
    return true;
}

bool lbbuild::writeLinkerScript(quint32 text, quint32 data, quint32 bss,
                                QString *error)
{
    const QString resource =
        QStringLiteral(":/lbbuild/linker-%1.ld.in").arg(m_arch);
    QFile in(resource);
    if (!in.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("cannot open resource %1: %2")
                     .arg(resource, in.errorString());
        return false;
    }

    QString script = QString::fromUtf8(in.readAll());
    script.replace(QStringLiteral("%TEXT_START%"), hex32(text));
    script.replace(QStringLiteral("%DATA_START%"), hex32(data));
    script.replace(QStringLiteral("%BSS_START%"), hex32(bss));

    const QString target = m_buildDir + QStringLiteral("/linker-script.ld");
    QFile out(target);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = QStringLiteral("cannot create %1: %2").arg(target, out.errorString());
        return false;
    }
    const QByteArray bytes = script.toUtf8();
    if (out.write(bytes) != bytes.size()) {
        *error = QStringLiteral("cannot write %1: %2").arg(target, out.errorString());
        return false;
    }
    return true;
}

QList<lbbuild::task> lbbuild::linkTasks() const
{
    QList<task> tasks;

    task link;
    link.program = m_gcc;
    link.label = QStringLiteral("link");
    link.stage = Stage::Linking;
    link.args = {
        QStringLiteral("-T"), m_buildDir + QStringLiteral("/linker-script.ld"),
        QStringLiteral("-nostartfiles"),
        QStringLiteral("-u"), QStringLiteral("headers"),
        QStringLiteral("-Xlinker"),
        QStringLiteral("-Map=") + m_buildDir + QStringLiteral("/map.txt"),
        m_buildDir + QStringLiteral("/headers.o"),
        m_buildDir + QStringLiteral("/objs.a"),
        QStringLiteral("-lm"),
        QStringLiteral("-lc"),
        QStringLiteral("-o"), m_buildDir + QStringLiteral("/compiled.elf"),
    };
    tasks << link;

    task text;
    text.program = m_objcopy;
    text.label = QStringLiteral("objcopy text.bin");
    text.args = {
        QStringLiteral("-O"), QStringLiteral("binary"),
        QStringLiteral("--only-section=.theader"),
        QStringLiteral("--only-section=.text"),
        m_buildDir + QStringLiteral("/compiled.elf"),
        m_buildDir + QStringLiteral("/text.bin"),
    };
    tasks << text;

    task data;
    data.program = m_objcopy;
    data.label = QStringLiteral("objcopy data.bin");
    data.args = {
        QStringLiteral("-O"), QStringLiteral("binary"),
        QStringLiteral("--only-section=.data"),
        QStringLiteral("--only-section=.rodata*"),
        m_buildDir + QStringLiteral("/compiled.elf"),
        m_buildDir + QStringLiteral("/data.bin"),
    };
    tasks << data;

    return tasks;
}

// --- процессы -----------------------------------------------------------

void lbbuild::run(const QList<task> &tasks)
{
    m_tasks = tasks;
    m_taskIndex = 0;
    m_output.clear();
    startNext();
}

void lbbuild::startNext()
{
    if (m_taskIndex >= m_tasks.size()) {
        tasksFinished();
        return;
    }

    m_currentTask = m_tasks.at(m_taskIndex);
    m_output.clear();
    m_processReported = false;

    if (m_currentTask.stage != Stage::Idle)
        emit stageChanged(m_currentTask.stage);

    if (!m_process) {
        m_process = new QProcess(this);
        connect(m_process, &QProcess::finished,
                this, &lbbuild::onProcessFinished);
        connect(m_process, &QProcess::errorOccurred,
                this, &lbbuild::onProcessError);
    }

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("PATH"),
               QDir::toNativeSeparators(m_toolBin) + kPathSep
                   + env.value(QStringLiteral("PATH")));

    m_process->setProcessEnvironment(env);
    m_process->setWorkingDirectory(m_buildDir);
    m_process->setProgram(m_currentTask.program);
    m_process->setArguments(m_currentTask.args);
    m_process->start();
}

void lbbuild::onProcessError(QProcess::ProcessError error)
{
    // Ошибки уже запущенного процесса приходят вместе с finished().
    if (m_processReported || error != QProcess::FailedToStart)
        return;

    m_processReported = true;
    fail(QStringLiteral("cannot start %1: %2")
             .arg(m_currentTask.program,
                  m_process ? m_process->errorString() : QString()));
}

void lbbuild::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_processReported || !m_process)
        return;

    m_processReported = true;

    const QByteArray out = m_process->readAllStandardOutput();
    const QByteArray err = m_process->readAllStandardError();

    const auto emitLines = [this](const QByteArray &data) {
        const QList<QByteArray> lines = data.split('\n');
        for (QByteArray line : lines) {
            if (line.endsWith('\r'))
                line.chop(1);
            if (!line.trimmed().isEmpty())
                emit outputLine(QString::fromLocal8Bit(line));
        }
    };
    const bool failed = exitStatus != QProcess::NormalExit || exitCode != 0;

    // Диагностику упавшего процесса отдаём в терминальном сигнале, чтобы
    // не печатать одну и ту же ошибку дважды. Предупреждения успешной
    // компиляции показываем сразу.
    if (!m_currentTask.quiet && !failed) {
        emitLines(out);
        emitLines(err);
    }

    m_output = QString::fromLocal8Bit(err).trimmed();
    if (m_output.isEmpty())
        m_output = QString::fromLocal8Bit(out).trimmed();

    if (failed) {
        QString message = QStringLiteral("%1 failed").arg(m_currentTask.label);
        if (!m_output.isEmpty())
            message += QStringLiteral(": ") + m_output;
        fail(message);
        return;
    }

    ++m_taskIndex;
    startNext();
}

void lbbuild::tasksFinished()
{
    switch (m_phase) {
    case Phase::Prepare:
        m_prepared = true;
        emit stageChanged(Stage::Done);
        finishPrepare(true, QString());
        break;
    case Phase::Probe: {
        emit stageChanged(Stage::Measuring);
        sizes sz;
        QString error;
        if (!readSizes(&sz, &error)) {
            fail(error);
            return;
        }
        m_sizes = sz;
        m_probed = true;
        emit stageChanged(Stage::Done);
        finishProbe(true, sz, QString());
        break;
    }
    case Phase::Link:
        emit stageChanged(Stage::Measuring);
        {
            image img;
            QString error;
            if (!readImage(&img, &error)) {
                fail(error);
                return;
            }
            emit stageChanged(Stage::Done);
            finishLink(true, img, QString());
        }
        break;
    default:
        break;
    }
}

void lbbuild::fail(const QString &message)
{
    const Phase phase = m_phase;
    m_phase = Phase::None;
    m_tasks.clear();
    m_taskIndex = 0;
    emit stageChanged(Stage::Failed);

    switch (phase) {
    case Phase::Prepare:
        finishPrepare(false, message);
        break;
    case Phase::Probe:
        finishProbe(false, sizes{}, message);
        break;
    case Phase::Link:
        finishLink(false, image{}, message);
        break;
    default:
        break;
    }
}

// --- результаты ---------------------------------------------------------

bool lbbuild::readSizes(sizes *out, QString *error)
{
    const QString path = m_buildDir + QStringLiteral("/map.txt");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        *error = QStringLiteral("cannot open %1: %2").arg(path, file.errorString());
        return false;
    }

    // Интересуют только строки верхнего уровня:
    // .text           0x0000000042880000      0x4b8
    // Вложенные секции в map.txt имеют отступ.
    static const QRegularExpression re(
        QStringLiteral("^\\.(text|data|bss)\\s+\\S+\\s+(0x[0-9a-fA-F]+)$"));

    bool haveText = false;
    bool haveData = false;
    bool haveBss = false;

    const QStringList lines =
        QString::fromUtf8(file.readAll()).split(QLatin1Char('\n'));

    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        const QRegularExpressionMatch match = re.match(line);
        if (!match.hasMatch())
            continue;

        bool ok = false;
        const quint32 value = match.captured(2).mid(2).toUInt(&ok, 16);
        if (!ok) {
            *error = QStringLiteral("cannot parse %1 in %2").arg(line, path);
            return false;
        }

        const QString section = match.captured(1);
        if (section == QLatin1String("text") && !haveText) {
            out->text = value;
            haveText = true;
        } else if (section == QLatin1String("data") && !haveData) {
            out->data = value;
            haveData = true;
        } else if (section == QLatin1String("bss") && !haveBss) {
            out->bss = value;
            haveBss = true;
        }
    }

    if (!haveText || !haveData || !haveBss) {
        QStringList missing;
        if (!haveText)
            missing << QStringLiteral(".text");
        if (!haveData)
            missing << QStringLiteral(".data");
        if (!haveBss)
            missing << QStringLiteral(".bss");
        *error = QStringLiteral("cannot find %1 in %2")
                     .arg(missing.join(QStringLiteral(", ")), path);
        return false;
    }

    // Как в lbupload: границы сегментов выравниваются.
    out->text = (out->text + 3u) & ~3u;
    out->data = (out->data + 7u) & ~7u;
    out->bss  = (out->bss  + 7u) & ~7u;
    return true;
}

bool lbbuild::readImage(image *out, QString *error)
{
    const auto readPadded = [this, error](const QString &name, quint32 want,
                                          QByteArray *dst) {
        const QString path = m_buildDir + QLatin1Char('/') + name;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("cannot open %1: %2")
                         .arg(path, file.errorString());
            return false;
        }
        QByteArray data = file.readAll();
        if (quint32(data.size()) > want) {
            *error = QStringLiteral("%1 is %2 bytes, but only %3 reserved")
                         .arg(name)
                         .arg(data.size())
                         .arg(want);
            return false;
        }
        data.append(QByteArray(static_cast<int>(want) - data.size(), '\0'));
        *dst = data;
        return true;
    };

    out->sz = m_sizes;
    out->sz.text += m_linkTextExtra;
    out->textAddr = m_linkText;
    out->dataAddr = m_linkData;
    out->bssAddr = m_linkBss;
    out->textOffset = m_linkOffset;

    if (!readPadded(QStringLiteral("text.bin"), out->sz.text, &out->text))
        return false;
    if (!readPadded(QStringLiteral("data.bin"), out->sz.data, &out->data))
        return false;

    out->textSha = QCryptographicHash::hash(out->text, QCryptographicHash::Sha256);
    out->dataSha = QCryptographicHash::hash(out->data, QCryptographicHash::Sha256);
    return true;
}

// --- завершение ---------------------------------------------------------

void lbbuild::finishPrepare(bool ok, const QString &error)
{
    m_phase = Phase::None;
    QTimer::singleShot(0, this, [this, ok, error]() {
        emit isPrepareFinished(ok, error);
    });
}

void lbbuild::finishProbe(bool ok, const sizes &sz, const QString &error)
{
    m_phase = Phase::None;
    QTimer::singleShot(0, this, [this, ok, sz, error]() {
        emit isProbeFinished(ok, sz, error);
    });
}

void lbbuild::finishLink(bool ok, const image &img, const QString &error)
{
    m_phase = Phase::None;
    QTimer::singleShot(0, this, [this, ok, img, error]() {
        emit isLinkFinished(ok, img, error);
    });
}

void lbbuild::reset()
{
    m_tasks.clear();
    m_taskIndex = 0;
    m_output.clear();
    m_currentTask = task{};
    m_buildDir.clear();
    m_sourceFile.clear();
    m_toolBin.clear();
    m_gcc.clear();
    m_objcopy.clear();
    m_ar.clear();
    m_arch = QStringLiteral("xtensa-esp32s3-elf");
    m_tmpDir.reset();
    m_sizes = sizes{};
    m_linkText = 0;
    m_linkData = 0;
    m_linkBss = 0;
    m_linkOffset = 0;
    m_linkTextExtra = 0;
    m_prepared = false;
    m_probed = false;
}

QString lbbuild::tool(const QString &name) const
{
    return m_toolBin + QLatin1Char('/') + m_arch + QLatin1Char('-')
           + name + exeSuffix();
}
