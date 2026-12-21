#include "lbupload.h"
#include "lbstbuild.h"

#include "lbyaml.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

lbupload::lbupload(QObject *parent)
    : QObject{parent}
    , m_client(new LBclient(this, QStringList{LBclient::KeyGetplace}, LBclient::MaintainTCP))
{}

lbupload::~lbupload() = default;

void lbupload::setProgPath(const QString &path)
{
    m_progPath = path;
}

void lbupload::emitLine(const QString &line)
{
    emit outputLine(line);
}

bool lbupload::resolveRequest(const request &req, lbbuild::request *out, QString *error)
{
    m_prog = 0;
    if (!req.prog.isEmpty()) {
        bool ok = false;
        const int value = req.prog.toInt(&ok);
        if (!ok || value < 0) {
            *error = QStringLiteral("invalid program number: %1").arg(req.prog);
            return false;
        }
        m_prog = static_cast<quint32>(value);
    }

    if (!req.progPath.isEmpty())
        m_progPath = req.progPath;

    QString source = req.sourceFile;
    QString arch = req.arch;

    if (source.isEmpty()) {
        const QString yamlFile = req.yamlFile;
        const QString yamlHost = req.yamlHost;

        m_yaml = new lbyaml(yamlFile, lbyaml::file, this);
        if (m_yaml->getErr() != lbyaml::NoError) {
            *error = m_yaml->getErr();
            return false;
        }
        if (!yamlHost.isEmpty())
            m_yaml->setlbhost(yamlHost);
        if (!m_progPath.isEmpty())
            m_yaml->setProgPath(m_progPath);

        QString yamlError;
        source = m_yaml->getProg(static_cast<int>(m_prog), &yamlError);
        if (source.isEmpty()) {
            *error = yamlError;
            return false;
        }

        if (arch.isEmpty()) {
            arch = m_yaml->getArch(&yamlError);
            if (arch.isEmpty()) {
                *error = yamlError;
                return false;
            }
        }
    }

    if (arch.isEmpty())
        arch = QStringLiteral("esp32s3");
    const QString normalized = lbbuild::normalizeArch(arch);
    if (normalized.isEmpty()) {
        *error = QStringLiteral("unsupported architecture: %1").arg(arch);
        return false;
    }

    out->sourceFile = source;
    out->arch = normalized;
    out->toolchainDir = req.toolchainDir;
    out->buildDir = req.buildDir;
    out->keepBuildDir = req.keepBuildDir;
    return true;
}

void lbupload::setupClient()
{
    m_client->setAlglbplace();

    connect(m_client, &LBclient::isGetPlaceFinished,
            this, &lbupload::onGetPlaceFinished);
    connect(m_client, &LBclient::ExecuteFinished,
            this, &lbupload::onExecuteFinished);
    connect(m_client, &LBclient::lbDisconnect,
            this, &lbupload::onClientDisconnect);
}

void lbupload::run(Mode mode, const lbupload::request &req)
{
    if (mode == Mode::UploadAll) {
        if (!prepareBatch(req))
            return;
        if (!m_clientSetup) {
            setupClient();
            m_clientSetup = true;
        }
        startNextBatch();
        return;
    }

    m_batchMode = false;
    beginProgram(mode, req);
}

bool lbupload::prepareBatch(const request &req)
{
    m_batchMode = true;
    m_batchRequest = req;
    m_batchQueue.clear();
    m_batchIndex = 0;
    m_batchTotal = 0;

    if (!req.progPath.isEmpty())
        m_progPath = req.progPath;

    if (req.yamlHost.isEmpty()) {
        finish(1, QStringLiteral("error: host is not set (use --host)"));
        return false;
    }

    lbyaml yaml(req.yamlFile, lbyaml::file);
    if (yaml.getErr() != lbyaml::NoError) {
        finish(1, QStringLiteral("error: ") + yaml.getErr());
        return false;
    }
    yaml.setlbhost(req.yamlHost);
    if (!m_progPath.isEmpty())
        yaml.setProgPath(m_progPath);

    QList<quint32> progs;
    QSet<quint32> seen;

    if (req.prog.isEmpty()) {
        const QMap<quint32, QList<lbyaml::tasks>> tasks = yaml.getTasks();
        for (auto it = tasks.cbegin(); it != tasks.cend(); ++it) {
            for (const lbyaml::tasks &task : it.value()) {
                const quint32 num = task.prg.num;
                if (seen.contains(num))
                    continue;
                seen.insert(num);
                if (!task.prg.enable) {
                    emitLine(QStringLiteral("skipping disabled prog%1").arg(num));
                    continue;
                }
                progs.append(num);
            }
        }
    } else {
        const QStringList parts = req.prog.split(QLatin1Char('/'));
        for (const QString &part : parts) {
            const QString value = part.trimmed();
            bool ok = false;
            const int parsed = value.toInt(&ok);
            if (value.isEmpty() || !ok || parsed < 0) {
                finish(1, QStringLiteral("error: invalid program number: %1").arg(value));
                return false;
            }
            const quint32 num = static_cast<quint32>(parsed);
            if (seen.contains(num))
                continue;
            seen.insert(num);
            progs.append(num);
        }
    }

    if (progs.isEmpty()) {
        finish(1, QStringLiteral("error: no programs to upload for host %1")
                      .arg(req.yamlHost));
        return false;
    }

    for (const quint32 num : progs) {
        QString progError;
        const QString source = yaml.getProg(static_cast<int>(num), &progError);
        if (source.isEmpty()) {
            finish(1, QStringLiteral("error: ") + progError);
            return false;
        }
    }

    m_batchQueue = progs;
    m_batchTotal = progs.size();
    return true;
}

void lbupload::startNextBatch()
{
    if (m_batchQueue.isEmpty()) {
        finish(0);
        return;
    }

    const quint32 prog = m_batchQueue.takeFirst();
    ++m_batchIndex;
    emitLine(QStringLiteral("=== uploadall: prog%1 (%2/%3) ===")
                 .arg(prog)
                 .arg(m_batchIndex)
                 .arg(m_batchTotal));

    request req = m_batchRequest;
    req.prog = QString::number(prog);
    if (!req.buildDir.isEmpty())
        req.buildDir = QDir(req.buildDir).absoluteFilePath(QStringLiteral("prog%1").arg(prog));

    beginProgram(Mode::Upload, req);
}

void lbupload::beginProgram(Mode mode, const lbupload::request &req)
{
    m_mode = mode;
    m_done = false;
    m_lastStage = lbbuild::Stage::Idle;
    m_textExtra = 0;
    m_sizes = {};
    m_prg = {};

    lbbuild::request buildReq;
    QString error;
    if (!resolveRequest(req, &buildReq, &error)) {
        finish(1, QStringLiteral("error: ") + error);
        return;
    }

    m_compileOnly = (mode == Mode::Build && req.compileOnly);
    m_showBuildDir = !req.buildDir.isEmpty() || req.keepBuildDir;

    emitLine(QStringLiteral("building: %1").arg(buildReq.sourceFile));
    emitLine(QStringLiteral("arch    : %1").arg(buildReq.arch));

    if (mode == Mode::Upload) {
        if (!m_clientSetup) {
            setupClient();
            m_clientSetup = true;
        }
        m_client->setQueryString({LBclient::KeyGetplace});
        m_client->setAlglbplace();
    }

    const QString suffix = QFileInfo(buildReq.sourceFile).suffix();
    const bool useSt = req.st
                       || suffix.compare(QLatin1String("st"),
                                         Qt::CaseInsensitive) == 0;

    if (useSt) {
        m_stBuilder = new lbstbuild(this);
        connect(m_stBuilder, &lbstbuild::outputLine,
                this, &lbupload::onBuilderOutput);
        connect(m_stBuilder, &lbstbuild::stageChanged,
                this, &lbupload::onStageChanged);
        connect(m_stBuilder, &lbstbuild::isPrepareFinished,
                this, &lbupload::onPrepareFinished);
        connect(m_stBuilder, &lbstbuild::isProbeFinished,
                this, &lbupload::onProbeFinished);
        if (mode == Mode::Upload) {
            connect(m_stBuilder, &lbstbuild::isLinkFinished,
                    this, &lbupload::onLinkFinished);
        }
        m_stBuilder->prepare(buildReq);
    } else {
        m_builder = new lbbuild(this);
        connect(m_builder, &lbbuild::outputLine, this, &lbupload::onBuilderOutput);
        connect(m_builder, &lbbuild::stageChanged, this, &lbupload::onStageChanged);
        connect(m_builder, &lbbuild::isPrepareFinished, this, &lbupload::onPrepareFinished);
        connect(m_builder, &lbbuild::isProbeFinished, this, &lbupload::onProbeFinished);
        if (mode == Mode::Upload) {
            connect(m_builder, &lbbuild::isLinkFinished,
                    this, &lbupload::onLinkFinished);
        }

        m_builder->prepare(buildReq);
    }
}

void lbupload::finish(int code, const QString &message)
{
    if (m_done)
        return;

    if (!message.isEmpty())
        emitLine(message);

    if (m_builder) {
        m_builder->disconnect(this);
        m_builder->deleteLater();
        m_builder = nullptr;
    }
    if (m_stBuilder) {
        m_stBuilder->disconnect(this);
        m_stBuilder->deleteLater();
        m_stBuilder = nullptr;
    }
    if (m_yaml) {
        m_yaml->deleteLater();
        m_yaml = nullptr;
    }

    if (m_batchMode && code == 0 && !m_batchQueue.isEmpty()) {
        startNextBatch();
        return;
    }

    m_done = true;

    if (m_batchMode) {
        if (code == 0)
            emitLine(QStringLiteral("uploadall: completed %1 program(s)").arg(m_batchTotal));
        else if (m_batchIndex > 0)
            emitLine(QStringLiteral("uploadall: stopped at prog%1 (error code %2)")
                         .arg(m_prog)
                         .arg(code));
    }

    if (m_client) {
        m_client->disconnect(this);
        m_client->deleteLater();
        m_client = nullptr;
    }
    m_clientSetup = false;

    emit finished(code);
}

void lbupload::onBuilderOutput(const QString &line)
{
    if (m_done)
        return;
    emitLine(line);
}

QString lbupload::builderBuildDir() const
{
    if (m_stBuilder)
        return m_stBuilder->buildDir();
    if (m_builder)
        return m_builder->buildDir();
    return QString();
}

void lbupload::probeBuilder()
{
    if (m_stBuilder)
        m_stBuilder->probe();
    else if (m_builder)
        m_builder->probe();
}

void lbupload::linkBuilder(quint32 textAddr, quint32 dataAddr,
                           quint32 bssAddr, quint32 textOffset,
                           quint32 textExtra)
{
    if (m_stBuilder) {
        m_stBuilder->link(textAddr, dataAddr, bssAddr, textOffset, textExtra);
    } else if (m_builder) {
        m_builder->link(textAddr, dataAddr, bssAddr, textOffset, textExtra);
    }
}

void lbupload::onStageChanged(lbbuild::Stage stage)
{
    if (m_done || stage == m_lastStage)
        return;
    m_lastStage = stage;

    switch (stage) {
    case lbbuild::Stage::Compiling:
        emitLine(QStringLiteral("compiling..."));
        break;
    case lbbuild::Stage::Archiving:
        emitLine(QStringLiteral("archiving..."));
        break;
    case lbbuild::Stage::Linking:
        emitLine(QStringLiteral("linking..."));
        break;
    case lbbuild::Stage::Measuring:
        emitLine(QStringLiteral("measuring..."));
        break;
    default:
        break;
    }
}

void lbupload::onPrepareFinished(bool ok, const QString &error)
{
    if (m_done)
        return;
    if (!ok) {
        finish(1, QStringLiteral("error: ") + error);
        return;
    }

    if (m_showBuildDir)
        emitLine(QStringLiteral("build   : %1").arg(builderBuildDir()));

    if (m_compileOnly) {
        finish(0);
        return;
    }

    probeBuilder();
}

void lbupload::onProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error)
{
    if (m_done)
        return;
    if (!ok) {
        finish(1, QStringLiteral("error: ") + error);
        return;
    }

    emitLine(QStringLiteral("compiled successfully"));
    emitLine(QStringLiteral("sizes   : text=%1 data=%2 bss=%3 (0x%4/0x%5/0x%6)")
                 .arg(QString::number(sz.text),
                      QString::number(sz.data),
                      QString::number(sz.bss),
                      QString::number(sz.text, 16),
                      QString::number(sz.data, 16),
                      QString::number(sz.bss, 16)));

    if (m_mode == Mode::Build) {
        finish(0);
        return;
    }

    m_sizes = sz;
    m_client->setLbPlace(m_prog, m_sizes.text, m_sizes.data, m_sizes.bss);
    m_client->Execute();
}

void lbupload::onGetPlaceFinished(const LBclient::program &prg, const QString &message,
                                  const QModbusDevice::Error error)
{
    if (m_done)
        return;
    if (error != QModbusDevice::NoError) {
        finish(1, message);
        return;
    }

    emitLine(QStringLiteral("Status: %1 %2")
                 .arg(static_cast<int>(error))
                 .arg(message));
    emitLine(QStringLiteral("prg[%1] | sizes(t/d/b): %2 / %3 / %4 | offset: 0x%5 | "
                            "addr(t/d/b): 0x%6 / 0x%7 / 0x%8")
                 .arg(QString::number(prg.progn),
                      QString::number(prg.textsz),
                      QString::number(prg.datasz),
                      QString::number(prg.bsssz),
                      QString::number(prg.textOffset, 16),
                      QString::number(prg.text, 16),
                      QString::number(prg.data, 16),
                      QString::number(prg.bss, 16)));
    if (!prg.textSha.isEmpty())
        emitLine(QStringLiteral("textSha : %1")
                     .arg(QString::fromLatin1(prg.textSha.toHex())));
    if (!prg.dataSha.isEmpty())
        emitLine(QStringLiteral("dataSha : %1")
                     .arg(QString::fromLatin1(prg.dataSha.toHex())));

    m_prg = prg;
    linkBuilder(prg.text, prg.data, prg.bss, prg.textOffset, m_textExtra);
}

void lbupload::onLinkFinished(bool ok, const lbbuild::image &img, const QString &error)
{
    if (m_done)
        return;
    if (!ok) {
        finish(1, QStringLiteral("error: ") + error);
        return;
    }

    emitLine(QStringLiteral("image   : textAddr=0x%1 dataAddr=0x%2 bssAddr=0x%3 textOffset=0x%4\n"
                            "          sizes   : text=%5 data=%6 bss=%7 (bytes: text=%8 data=%9)\n")
                 .arg(QString::number(img.textAddr, 16),
                      QString::number(img.dataAddr, 16),
                      QString::number(img.bssAddr, 16),
                      QString::number(img.textOffset, 16),
                      QString::number(img.sz.text),
                      QString::number(img.sz.data),
                      QString::number(img.sz.bss),
                      QString::number(img.text.size()),
                      QString::number(img.data.size())));

    const bool haveDigests =
        m_prg.textSha.size() == 32 && m_prg.dataSha.size() == 32;
    if (haveDigests
        && m_prg.textSha == img.textSha
        && m_prg.dataSha == img.dataSha) {
        finish(0, QStringLiteral("already uploaded as plcprog%1").arg(m_prog));
        return;
    }
    if (haveDigests) {
        if (m_textExtra != 0) {
            finish(1, QStringLiteral("same-size workaround failed: "
                                     "PLC still reports different digests "
                                     "for plcprog%1")
                          .arg(m_prog));
            return;
        }
        emitLine(QStringLiteral("using same_size_workaround..."));
        m_textExtra = 4;
        m_prg = LBclient::program{};
        m_client->setLbPlace(m_prog,
                             m_sizes.text + m_textExtra,
                             m_sizes.data, m_sizes.bss);
        m_client->Execute();
        return;
    }

    m_client->setQueryString({"load"});
    m_client->setAlglbload();
    m_client->setLbImage(img);
    m_client->Execute();
}

void lbupload::onExecuteFinished(const QString &message, const QModbusDevice::Error error)
{
    if (m_done)
        return;
    if (error != QModbusDevice::NoError) {
        finish(1, message.isEmpty()
                      ? QStringLiteral("upload failed: error %1")
                            .arg(static_cast<int>(error))
                      : message);
        return;
    }

    if (m_client->getlbKey() == LBclient::KeyLoad) {
        m_client->setQueryString({"plcprog"});
        m_client->setAlglbprog();
        m_client->Execute();
    } else if (m_client->getlbKey() == LBclient::KeyProg) {
        finish(0, message.isEmpty()
                      ? QStringLiteral("PLCPROG completed (status 0)")
                      : message);
    }
    // KeyGetplace: link or retry is already running.
}

void lbupload::onClientDisconnect(const QString &lbhost, const QString &message,
                                  const QModbusDevice::Error error)
{
    Q_UNUSED(lbhost);
    finish(error == QModbusDevice::NoError ? 0 : 1, message);
}
