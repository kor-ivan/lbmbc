#include "lbupload.h"

#include "lbyaml.h"

lbupload::lbupload(QObject *parent)
    : QObject{parent}
{}

lbupload::~lbupload() = default;

bool lbupload::setTCPaddr(const QString addr, const int port, const QString iface)
{
    m_hasTcp = true;
    m_tcpAddr = addr;
    m_tcpPort = port;
    m_tcpIface = iface;
    return true;
}

bool lbupload::setSerialAddr(const QString &portName, const int addr, int baudRate,
                             int dataBits, int parity, int stopBits)
{
    m_hasSerial = true;
    m_serialPort = portName;
    m_serialAddr = addr;
    m_serialBaud = baudRate;
    m_serialDataBits = dataBits;
    m_serialParity = parity;
    m_serialStopBits = stopBits;
    return true;
}

void lbupload::setlbHost(const QString host, const QString filename, const QString iface)
{
    m_hasHost = true;
    m_host = host;
    m_yamlFile = filename;
    m_hostIface = iface;
}

void lbupload::setDebugMask(int mask)
{
    m_hasDebug = true;
    m_debugMask = mask;
}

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
        const QString yamlFile = !req.yamlFile.isEmpty() ? req.yamlFile : m_yamlFile;
        const QString yamlHost = !req.yamlHost.isEmpty() ? req.yamlHost : m_host;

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

void lbupload::createClient()
{
    m_client = new LBclient(this, {"getplace"}, LBclient::MaintainTCP);
    applyClientConfig();
    m_client->setAlglbplace();

    connect(m_client, &LBclient::isGetPlaceFinished,
            this, &lbupload::onGetPlaceFinished);
    connect(m_client, &LBclient::ExecuteFinished,
            this, &lbupload::onExecuteFinished);
    connect(m_client, &LBclient::lbDisconnect,
            this, &lbupload::onClientDisconnect);
}

void lbupload::applyClientConfig()
{
    if (m_hasDebug)
        m_client->setDebugMask(m_debugMask);
    connect(m_client, &LBclient::lbDebugMessage,
            this, &lbupload::lbDebugMessage);

    if (m_hasHost)
        m_client->setlbHost(m_host, m_yamlFile, m_hostIface);
    else if (m_hasTcp)
        m_client->setTCPaddr(m_tcpAddr, m_tcpPort, m_tcpIface);

    if (m_hasSerial)
        m_client->setSerialAddr(m_serialPort, m_serialAddr, m_serialBaud,
                                m_serialDataBits, m_serialParity, m_serialStopBits);
}

void lbupload::run(Mode mode, const lbupload::request &req)
{
    m_mode = mode;
    m_done = false;
    m_lastStage = lbbuild::Stage::Idle;
    m_textExtra = 0;
    m_disconnectPending = false;
    m_disconnectMessage.clear();
    m_disconnectError = QModbusDevice::NoError;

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

    if (mode == Mode::Upload)
        createClient();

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

void lbupload::finish(int code, const QString &message)
{
    if (m_done)
        return;
    m_done = true;

    if (!message.isEmpty())
        emitLine(message);

    if (m_builder) {
        m_builder->disconnect(this);
        m_builder->deleteLater();
        m_builder = nullptr;
    }
    if (m_client) {
        m_client->disconnect(this);
        m_client->deleteLater();
        m_client = nullptr;
    }
    if (m_yaml) {
        m_yaml->deleteLater();
        m_yaml = nullptr;
    }

    emit finished(code);
}

void lbupload::onBuilderOutput(const QString &line)
{
    if (m_done)
        return;
    emitLine(line);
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
        emitLine(QStringLiteral("build   : %1").arg(m_builder->buildDir()));

    if (m_compileOnly) {
        finish(0);
        return;
    }

    m_builder->probe();
}

void lbupload::onProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error)
{
    if (m_done)
        return;
    if (!ok) {
        finish(1, QStringLiteral("error: ") + error);
        return;
    }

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
                            "addr(t/d/b): 0x%6 / 0x%7 / 0x%8 | textSha: %9 | dataSha: %10")
                 .arg(QString::number(prg.progn),
                      QString::number(prg.textsz),
                      QString::number(prg.datasz),
                      QString::number(prg.bsssz),
                      QString::number(prg.textOffset, 16),
                      QString::number(prg.text, 16),
                      QString::number(prg.data, 16),
                      QString::number(prg.bss, 16),
                      QString::fromLatin1(prg.textSha.toHex()),
                      QString::fromLatin1(prg.dataSha.toHex())));

    m_prg = prg;
    m_builder->link(prg.text, prg.data, prg.bss, prg.textOffset, m_textExtra);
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
                      ? QStringLiteral("plcprog completed")
                      : message);
    }
    // KeyGetplace: link or retry is already running.
}

void lbupload::onClientDisconnect(const QString &lbhost, const QString &message,
                                  const QModbusDevice::Error error)
{
    Q_UNUSED(lbhost);
    m_disconnectMessage = message;
    m_disconnectError = error;
    if (m_disconnectPending)
        return;
    m_disconnectPending = true;
    // QModbusTcpClient emits stateChanged(UnconnectedState) before
    // errorOccurred(), so the first lbDisconnect may still carry an
    // empty message. A queued call lets the final error arrive first.
    QMetaObject::invokeMethod(this, &lbupload::finishPendingDisconnect,
                              Qt::QueuedConnection);
}

void lbupload::finishPendingDisconnect()
{
    finish(m_disconnectError == QModbusDevice::NoError ? 0 : 1,
           m_disconnectMessage);
}
