#include "version.h"
#include "lbconsole.h"
#include "discover.h"
#include "lbprocess.h"
#include "lbtoolchain.h"
#include "lbbuild.h"
#include <cstdio>
#include <iostream>
#include <memory>
#include <QTimer>
#include "mbclient.h"
#include <QSerialPort>

// #include "icmp6scanner.h"
#ifdef Q_OS_LINUX
#include <sys/ioctl.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <io.h>
#endif

lbconsole::lbconsole(QCoreApplication *a)
    : QObject{a}, app(a)
{
    connect(this, &lbconsole::lbQuit, app, [this]() {
        QCoreApplication::exit(exitCode);
    }, Qt::QueuedConnection);
}

lbconsole::~lbconsole()
{

}

void lbconsole::implement()
{
    // QCoreApplication::setApplicationVersion("v.0.0.1");
    QString fullVersionString = QString(APP_VERSION_STRING);
    QCoreApplication::setApplicationVersion(fullVersionString);
    QCommandLineParser parser;
    parser.setApplicationDescription("Client for Logic Box PLC");
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(LBclient::KeyGet, "Command for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeySet, "Set variable for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyForse, "Forse variable for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyUnforse, "Unforse variable for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyRestart, "Restart for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeySettime, "Set time for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyStats, "Statistics for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyGetconf, "Get configuration for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyConf, "Command to configuration Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyOta, "Firmware updates for for Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyFboot, "Download fboot to Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyNofboot, "Remove fboot from Logic Box PLC");
    parser.addPositionalArgument(LBclient::KeyLog, "Requesting a log from Logic Box PLC, may be use the options a, e, f, i, r, s, v (by default, only a is used). For example: log a10f");
    parser.addPositionalArgument(LBclient::KeyFsformat, "formats the file system PLC");
    parser.addPositionalArgument("discover", "Sending ICMPv6 discover request or an RTU search (RTU requires options -p, -b");
    parser.addPositionalArgument("ifconfig", "Information about network interfaces available for ICMPv6 requests");
    parser.addPositionalArgument("comconfig", "Information about available serial (COM) ports, specifically USB-to-Serial converters");
    parser.addPositionalArgument("mactoip", "Converts a mac address to an ipv6 address using EUI-64");
    parser.addPositionalArgument("autoota", "Automatic firmware download in all PLC modules, need --fw option");
    parser.addPositionalArgument("scan", "Reads the configuration of all PLC modules, need --ip or --host or --mac option");
    parser.addPositionalArgument("gethosts", "Outputs all PLC names and mac addresses specified in the Yaml file options --yaml");
    parser.addPositionalArgument("getvar", "Provides an analysis of Yaml variables in the host specified in the --host option");
    parser.addPositionalArgument("test", "YAML test: test [prog-path] --host NAME --test N");
    parser.addPositionalArgument("toolchain", "Manage the xtensa-esp-elf toolchain: status, install, path, remove");
    parser.addPositionalArgument("build", "Compile a C program for Logic Box PLC");
    parser.addPositionalArgument("upload", "Compile and upload a C program to Logic Box PLC");

    QCommandLineOption hostOption({{"i","ip"},"IP address or host Modbus slave (Default: 127.0.0.1:502)","host:port",DefaultHost});
    parser.addOption(hostOption);
    QCommandLineOption timeoutOption({{"t","time"},"Timeout between requests (Default: 1s)","time",DefaultTimeout});
    parser.addOption(timeoutOption);
    QCommandLineOption functionOption({{"f","func"},"Modbus Function 01 Coil Registers 0x, 02 Input Registers 1x, 03 Holding Registers 4x, 04 Input Registers 3x"
                                                      "(Default: 03 Holding Registers 4x)","func",DefaultFunction});
    parser.addOption(functionOption);
    QCommandLineOption MBaddrOption({{"id","servaddr"},"Modbus network server Address (Default: 1)","servaddr",DefaultMBaddr});
    parser.addOption(MBaddrOption);
    QCommandLineOption RegOption({{"a","addr"},"The starting address for reading (Default: 0)","addr",DefaultReg});
    parser.addOption(RegOption);
    QCommandLineOption QuantOption({{"q","quant"},"Number of registers to be read (Default: 10)","quant",DefaultQuantity});
    parser.addOption(QuantOption);
    QCommandLineOption WriteOption({{"w","write"},"Write single coil or single holding register selected in the addr","value",DefaultReg});
    parser.addOption(WriteOption);
    QCommandLineOption lbhostOption({"n","host"},"Logic Box hostname in conf.yml, cannot be selected together with --ip and --mac option","plcNNN");
    parser.addOption(lbhostOption);
    QCommandLineOption lbYamlConfOption({{"y","yaml"},"Path to configuration file Logic Box","conf.yml", DefaultYamlConf});
    parser.addOption(lbYamlConfOption);
    QCommandLineOption lbInterfaceOption({{"if","eth"},"Network interface index for sending ICMPv6 discover Logic Box Request (Default: sending to all interface)","eth", DefaultInterface});
    parser.addOption(lbInterfaceOption);
    QCommandLineOption lbFileNameOption({{"fw","file"},"The path to the firmware or other file","path", DefaultFileName});
    parser.addOption(lbFileNameOption);
    QCommandLineOption lbMacOption({"m","mac"},"Logic Box mac addres, cannot be selected together with --ip and --host option","00:1A:2B:3C:4D:5E");
    parser.addOption(lbMacOption);
    QCommandLineOption lbYamlExtVar("ext","Extended output of variable analysis in YAML");
    parser.addOption(lbYamlExtVar);
    QCommandLineOption lbPreOtaKeys({"s","slots"},"The slots that need to be flashed, must be in the PLC","a/b/c/../n");
    parser.addOption(lbPreOtaKeys);
    QCommandLineOption lbStrategyOption("strat","Firmware file search strategy 0 - onlyXZ, 1 - onlyBin, 2 - firstXZ, 3 - firstBin","number", "onlyXZ");
    parser.addOption(lbStrategyOption);
    QCommandLineOption serialPortOption({"p", "port"}, "Serial port name for Modbus RTU (e.g. COM3 or /dev/ttyUSB0)", "port");
    parser.addOption(serialPortOption);
    QCommandLineOption baudOption({"b", "baud"}, "Modbus RTU parameters (Format: addr/[baud]/[dataBits]/[parity]/[stopBits]. Only 'addr' is required)", "addr/[9600]/...", "");
    parser.addOption(baudOption);
    QCommandLineOption lbDebugMaskOption("debug",
                                         "Debug bitmask: 1=text response, 2=hex response, 4=json diagnostics, 8=full statistics (Default: 1)",
                                         "mask");
    parser.addOption(lbDebugMaskOption);
    QCommandLineOption lbTest("test","Logic Box test option","num");
    parser.addOption(lbTest);
    QCommandLineOption lbProgOption("prog", "Logic Box program number", "num");
    parser.addOption(lbProgOption);
    QCommandLineOption tcFromOption("from", "Install the toolchain from a local archive", "path");
    parser.addOption(tcFromOption);
    QCommandLineOption tcUrlOption("url", "Download the toolchain archive from this URL", "url");
    parser.addOption(tcUrlOption);
    QCommandLineOption tcKeepOption("keep-archive", "Keep the downloaded archive after installation");
    parser.addOption(tcKeepOption);
    QCommandLineOption buildArchOption("arch",
                                       "Target architecture for `build`/`upload`: esp32s3, esp32, lb241, lb340 or a full triple (Default: esp32s3)",
                                       "arch");
    parser.addOption(buildArchOption);
    QCommandLineOption buildDirOption("build-dir",
                                      "Build in this directory; it must be empty or not exist yet",
                                      "dir");
    parser.addOption(buildDirOption);
    QCommandLineOption buildCompileOnlyOption("compile-only",
                                              "Stop after compiling, do not link and measure");
    parser.addOption(buildCompileOnlyOption);
    QCommandLineOption buildKeepOption("keep-build-dir",
                                       "Keep the temporary build directory");
    parser.addOption(buildKeepOption);
    QCommandLineOption tcDirOption("toolchain-dir",
                                   "Use this xtensa-esp-elf bin directory instead of the managed cache",
                                   "dir");
    parser.addOption(tcDirOption);
    parser.process(*app);

    const QStringList posArguments = parser.positionalArguments();
    if (!posArguments.isEmpty()){
        if (posArguments.first() == QLatin1String("toolchain")){
            handleToolchain(parser, posArguments);
        }else if (posArguments.first() == QLatin1String("build")){
            handleBuild(parser, posArguments);
        }else if (posArguments.first() == QLatin1String("upload")){
            handleUpload(parser, posArguments);
        }else if (parser.positionalArguments().contains("discover")){
            discover *lbd = new discover(this);
            connect(lbd, &discover::discoverCompleted, this,
                    [this] (const QMap<QString, discover::lbinfo>& DiscoverMap, const discover::discoverError error, const QString errorStr){
                        if (error == discover::NoError){
                            foreach (const auto i, DiscoverMap)
                            qDebug()<<i;
                            emit lbQuit();
                        }else{
                            qDebug().noquote()<<errorStr;
                            emit lbQuit();
                        }
                    }
                    );
            if (parser.isSet(serialPortOption)){
                if (parser.isSet(serialPortOption)){
                    connect(lbd, &discover::SendingRtuResponse, this, [this]
                            (const discover::ModbusRtuSettings& rtu){
                                qDebug() << "Запрос отправлен на:" << rtu.addr;
                            });
                    connect(lbd, &discover::rtuResponseReceived, this, [this]
                            (const discover::lbinfo& inf){
                                qDebug() << "Ответ от:" << inf.type <<
                                    "по адресу:" << inf.rtuSettings.addr <<
                                    "RTT:" << inf.delay.value(0) << "мс";
                            });
                    QString portName;
                    int addr = DefaultBeginerRtuAddr;
                    QStringList parts;

                    if (!parseSerialArgs(parser, portName, addr, parts, !parser.isSet("baud"))) {
                        emit lbQuit();
                    }

                    discover::ModbusRtuSettings rtu;
                    rtu.portName = portName;

                    if (parser.isSet(baudOption))
                    {
                        switch (parts.size()) {
                        case 5:
                            rtu.stopBits = parts.at(4).toInt();
                        case 4:
                            rtu.parity = parts.at(3).toInt();
                        case 3:
                            rtu.dataBits = parts.at(2).toInt();
                        case 2:
                            rtu.baudRate = parts.at(1).toInt();
                        default:
                            break;
                        }
                    }

                    lbd->executeRtu({rtu},
                                    addr,
                                    parser.value(QuantOption).toInt(),
                                    parser.value(timeoutOption).toFloat()*1000);
                }else{
                    qDebug() << "To send an RTU search, you need to specify all the options -p";
                    emit lbQuit();
                }
            }else{

            connect(lbd, &discover::icmpResponseReceived, this,
                    [this] (const QString& ipv6, const int& delay, const int& ifindex){
                        qDebug() << "Ответ от:" << ipv6 << "RTT:" << delay << "мкс" << ifindex;
                    }
                    );
            lbd->execute(parser.value(lbInterfaceOption).toInt());
            }
        }else if (parser.positionalArguments().contains("ifconfig")){
            // discover *lbd = new discover(app);
            foreach (QNetworkInterface i, discover::getlbIfDiscover()) {
                qDebug()<<"Interface name :"<<i.humanReadableName();
                qDebug()<<"Interface index:"<<i.index();
                foreach (QNetworkAddressEntry j, i.addressEntries()) {
                    qDebug()<<j.ip().toString();
                }
                qDebug()<<"===========================================";
            }
            // delete lbd;
            emit lbQuit();
        }else if(parser.positionalArguments().contains("comconfig")){
            QList<QSerialPortInfo> serialPorts = discover::getlbSerialDiscover();
            if (serialPorts.isEmpty()) {
                qDebug().noquote() << "No USB Serial devices found.";
            } else {
                foreach (const QSerialPortInfo &info, serialPorts) {
                    qDebug().noquote() << "Port Name      :" << info.portName();
                    qDebug().noquote() << "System Location:" << info.systemLocation();
                    qDebug().noquote() << "Description    :" << info.description();
                    qDebug().noquote() << "Manufacturer   :" << info.manufacturer();
                    if (info.hasVendorIdentifier()) {
                        qDebug().noquote() << "Vendor ID      :" << QString("0x%1").arg(info.vendorIdentifier(), 4, 16, QChar('0')).toUpper();
                    }
                    if (info.hasProductIdentifier()) {
                        qDebug().noquote() << "Product ID     :" << QString("0x%1").arg(info.productIdentifier(), 4, 16, QChar('0')).toUpper();
                    }
                         qDebug().noquote() << "===========================================";
                }
            }
            emit lbQuit();
        }else if(parser.positionalArguments().contains("mactoip")){
            if (parser.isSet(lbMacOption))
                qDebug().noquote()<<lbyaml::MacToIPv6(parser.value(lbMacOption));
            else if (parser.isSet(lbhostOption)){
                lbyaml *y = new lbyaml(parser.value(lbYamlConfOption));
                y->setlbhost(parser.value(lbhostOption));
                qDebug().noquote()<<y->getIPv6fromYaml();
                delete y;
            }
            else
                qDebug().noquote()<<"MAC option is not selected";
            emit lbQuit();
        }else if (parser.positionalArguments().contains("scan") || parser.positionalArguments().contains("autoota") ||
                   parser.positionalArguments().contains("restartall")){
            qDebug().noquote()<<"scan";
            LBclient *albc = new LBclient(this);
            setlbAddr(parser, albc);
            connect(albc, &LBclient::lbDisconnect, this, &lbconsole::printDisconnect);
            lbprocess::Strategy strat = lbprocess::onlyXZ;
            if (parser.isSet(lbStrategyOption)){
                bool ok;
                int num = parser.value(lbStrategyOption).toInt(&ok);
                if (ok){
                    strat = (lbprocess::Strategy)(num);
                }else
                    qDebug().noquote()<<"Strategy option is not valid";
            }
            lbprocess *lbproc = new lbprocess(this, albc, strat);
            connect(lbproc, &lbprocess::outMessage, this, &lbconsole::printMessage);
            connect(lbproc, &lbprocess::scanCompleted, this,
                    [](const QMap<qsizetype, lbprocess::scaninfo>& scan){
                auto i = scan.begin();
                for (auto i = scan.begin(); i != scan.end(); ++i) {
                    qDebug()<<i.key()<<i.value();
                }
            }
            );
            if (parser.positionalArguments().contains("autoota")){
                // if (parser.isSet(lbFileNameOption)){
                lbproc->setOtaPath(parser.value(lbFileNameOption));
                if (parser.isSet(lbPreOtaKeys))
                    lbproc->setPreOtaSlot(parser.value(lbPreOtaKeys).split('/')); 
                connect(lbproc, &lbprocess::outOta, this, &lbconsole::printOta);
                connect(albc, &LBclient::destroyed, app, &QCoreApplication::quit, Qt::QueuedConnection);
                lbproc->run(lbprocess::autoota);
            }else if (parser.positionalArguments().contains("scan")){
                if (parser.positionalArguments().size()>1){
                    QStringList vstr = parser.positionalArguments();
                    vstr.removeFirst();
                    lbproc->run(lbprocess::scan, vstr);
                }else
                    lbproc->run(lbprocess::scan);
            }
            else if (parser.positionalArguments().contains("restartall"))
                lbproc->run(lbprocess::restartall);   
        }
        else if (parser.positionalArguments().contains("gethosts") || parser.positionalArguments().contains("getvar")){
            lbyaml *y = new lbyaml(parser.value(lbYamlConfOption));
            if (parser.positionalArguments().contains("gethosts")){
                printlbHostMmap(y->getallhost());
            }else if (parser.positionalArguments().contains("getvar")){
                y->setlbhost(parser.value(lbhostOption));
                lbyaml::lbvarstat statstr = y->getVarStat();
                if (parser.isSet(lbYamlExtVar))
                    printlbVarMap(y->getLbVarMap());
                printStatstr(statstr, *y);
            }
            delete y;
            emit lbQuit();
        }
        else if (parser.positionalArguments().contains("test")){
            handleYamlTest(parser, posArguments);
        }
        else{
            LBclient *lbc = new LBclient(this, parser.positionalArguments());
            qDebug().noquote()<<lbc->getlbKey(); //print LogicBox Key
            if (lbc->getlbKey()==LBclient::KeyOta || lbc->getlbKey()==LBclient::KeyFboot){
                // qDebug()<<"LBclient::KeyOta || LBclient::KeyFboot";
                connect(lbc, &LBclient::ExecuteCompleted, this, &lbconsole::printOta);
            }else if (lbc->getlbKey()==LBclient::KeyGetconf){
                connect(lbc, &LBclient::ExecuteCompletedJson, this,
                        [](const QString& lbhost, const QJsonObject& Qjo, const QString& message, const QModbusDevice::Error error){
                            if(error==QModbusDevice::NoError){
                                qDebug()<<"# BEGIN YAML";
                                lbyaml::printlbconf(Qjo);
                                qDebug()<<"# END YAML";
                            }
                            else
                                qDebug().noquote()<<message;
                        }
                        );
            }
            else{
                connect(lbc, &LBclient::ExecuteCompletedStr, this,&lbconsole::printMessage);
            }
            connect(lbc, &LBclient::lbDisconnect, this, &lbconsole::printDisconnect);
            setlbAddr(parser, lbc);
            if (parser.isSet(timeoutOption))
                lbc->setTimeOut(parser.value(timeoutOption).toFloat()*1000);
            if (parser.isSet(lbFileNameOption))
                lbc->setOtaFilename(parser.value(lbFileNameOption));
            if (parser.isSet(lbProgOption)){
                bool ok = false;
                const int value = parser.value(lbProgOption).toInt(&ok);
                if (!ok || value < 0) {
                    qDebug().noquote() << "error: invalid program number:"
                                       << parser.value(lbProgOption);
                    lbc->deleteLater();
                    exitCode = 1;
                    emit lbQuit();
                    return;
                }
                lbc->setLbProg(static_cast<quint32>(value));
            }
            lbc->Execute();
        }
    }else{
        MBclient *mbc = new MBclient(app);

        // --- Внедрение логирования для MBclient ---
        if (parser.isSet("debug")) {
            QString valueStr = parser.value("debug");
            LBclient::DebugMaskBit mask = LBclient::DebugResponseText;

            if (!valueStr.isEmpty()) {
                bool ok;
                int parsedMask = valueStr.toInt(&ok, 0);
                if (ok)
                    mask = static_cast<LBclient::DebugMaskBit>(parsedMask);
            }
            mbc->setDebugMask(mask);
        }
        // ------------------------------------------

        if (parser.isSet(timeoutOption))
            mbc->setTimeOut(parser.value(timeoutOption).toFloat() * 1000);

        if (parser.isSet("port")) {
            if (!configureSerial(mbc, parser)) {
                delete mbc;
                emit lbQuit();
                return;
            }
        } else {
            QUrl url = QUrl::fromUserInput(parser.value(hostOption));
            if (url.port() == -1) {
                url.setPort((QUrl::fromUserInput(DefaultHost)).port());
            }
            mbc->setTCPaddr(url);
            mbc->setAddr(parser.value(MBaddrOption).toInt());
        }

        if (!parser.isSet(WriteOption)) {
            mbc->Execute(parser.value(functionOption).toInt(),
                         parser.value(RegOption).toInt(),
                         parser.value(QuantOption).toInt());
        } else {
            mbc->WriteExecute(parser.value(functionOption).toInt(),
                              parser.value(WriteOption).toInt(),
                              parser.value(RegOption).toInt());
        }
    }
}

void lbconsole::setlbAddr(const QCommandLineParser &parser,
                          LBclient *lbc)
{
    if (parser.isSet("debug")) {
        QString valueStr = parser.value("debug");

        LBclient::DebugMaskBit mask = LBclient::DebugResponseText;

        if (!valueStr.isEmpty()) {
            bool ok;
            int parsedMask = parser.value("debug").toInt(&ok, 0);
            if (ok)
                mask = static_cast<LBclient::DebugMaskBit>(parsedMask);
        }
        lbc->setDebugMask(mask);
        connect(lbc, &LBclient::lbDebugMessage, this, [](const QString &message){
            qDebug().noquote() << message;
        });
    }

    QString host;
    if (parser.isSet("mac"))
        host = lbyaml::MacToIPv6(parser.value("mac"));
    else
        host = parser.value("ip");

    if (parser.isSet("host")) {
        if (parser.isSet("if"))
            lbc->setlbHost(parser.value("host"), parser.value("yaml"), parser.value("if"));
        else
            lbc->setlbHost(parser.value("host"), parser.value("yaml"));
    }
    else if (parser.isSet("if") && !parser.isSet("port")) {
        lbc->setTCPaddr(host, 502, parser.value("if"));
    }
    else if (!parser.isSet("port")) {
        lbc->setTCPaddr(host, QUrl::fromUserInput(DefaultHost).port());
    }

    if (configureSerial(lbc, parser)) {
        return;
    }
}


void lbconsole::printStatstr(const lbyaml::lbvarstat &statstr, lbyaml &yaml)
{
    qDebug().noquote()<<"Number of variables :"<<statstr.quantity;
    qDebug().noquote()<<"Must Multisource :" << (statstr.mustMultisource.empty() ? "none" : statstr.mustMultisource.join(", "));
    qDebug().noquote()<<"Handling Var :" << (statstr.handlingVar.empty() ? "none" : statstr.handlingVar.join(", "));
    qDebug().noquote()<<"not added Forte :" << (statstr.noaddedForte.empty() ? "none" : statstr.noaddedForte.join(", "));
    qDebug().noquote()<<"Error :" << yaml.getErr();
}

void lbconsole::printlbHostMmap(const QMultiMap<QString, QString> &lbHostMmap)
{
    // Настраиваем отступ для колонок (например, 20 символов)
    int colWidth = 20;

    // Формируем заголовок таблицы
    qDebug().nospace().noquote() << "\n"
                            << QString("Host").leftJustified(colWidth)
                            << "| " << QString("MAC").leftJustified(colWidth) << "\n"
                            << QString("-").repeated(colWidth * 2 + 3);

    // Итерируемся по всем элементам
    auto it = lbHostMmap.constBegin();
    while (it != lbHostMmap.constEnd()) {
        qDebug().nospace().noquote() << it.key().leftJustified(colWidth)
        << "| " << it.value().leftJustified(colWidth);
        ++it;
    }
}

void lbconsole::printlbVarMap(const QMap<QString, lbyaml::lbvar> &lbVarMap)
{
    // 1. Задаем фиксированную ширину колонок
    const int wN = 16, wV = 20, wO = 20, wM = 5, wR = 5, wI = 6;

    // Формат строки (без лишних пробелов в начале/конце)
    auto fmt = [=](const QString& a, const QString& b, const QString& c,
                   const QString& d, const QString& e, const QString& f) {
        return QString("%1 | %2 | %3 | %4 | %5 | %6")
        .arg(a, -wN).arg(b, -wV).arg(c, -wO).arg(d, -wM).arg(e, -wR).arg(f, -wI);
    };

    QString table;
    QString header = fmt("VarName", "Var", "Var_out", "Multi", "Retain", "Init");
    table += header + "\n" + QString(header.length(), '-') + "\n";

    for (auto i = lbVarMap.begin(); i != lbVarMap.end(); ++i) {
        const auto &v = i.value();

        // Разбиваем длинные списки на части
        QStringList names = wrapText(i.key(), wN);
        QStringList vars  = wrapText(formatList(v.var), wV);
        QStringList outs  = wrapText(formatList(v.var_out), wO);

        // Определяем, сколько строк займет эта запись
        int maxRows = qMax(names.size(), qMax(vars.size(), outs.size()));

        for (int r = 0; r < maxRows; ++r) {
            table += fmt(
                         r < names.size() ? names[r] : "",
                         r < vars.size()  ? vars[r]  : "",
                         r < outs.size()  ? outs[r]  : "",
                         (r == 0) ? (v.multisource ? "true" : "false") : "",
                         (r == 0) ? (v.retain ? "true" : "false") : "",
                         (r == 0) ? (v.init.isEmpty() ? "-" : v.init) : ""
                         ) + "\n";
        }
        // Небольшой разделитель между разными переменными для читаемости (опционально)
        // table += QString(header.length(), '.') + "\n";
    }

    qDebug().noquote() << (QString("\n") + table);
}

QStringList lbconsole::wrapText(QString text, int width)
{
    if (text.isEmpty()) return {"-"};
    QStringList result;
    for (int i = 0; i < text.length(); i += width) {
        result << text.mid(i, width).trimmed();
    }
    return result;
}

QString lbconsole::formatList(const QList<QStringList> &list)
{
    if (list.isEmpty()) return "-";
    QStringList groups;
    for (const auto &subList : list) {
        groups << "(" + subList.join(",") + ")";
    }
    return groups.join(" ");
}

bool lbconsole::parseSerialArgs(const QCommandLineParser &parser, QString &portName, int &addr, QStringList &parts, bool missBound)
{
    if (!parser.isSet("port")) return false;
    portName = parser.value("port");

    if (!missBound)
    {
        if (!parser.isSet("baud")) {
            qDebug().noquote() << "Error: When using --port, the --baud option with at least 'addr' is required.";
            return false;
        }

        QString baudRaw = parser.value("baud");
        parts = baudRaw.split('/');

        if (parts.isEmpty() || baudRaw.isEmpty()) {
            qDebug().noquote() << "Error: --baud option cannot be empty. Format: addr/[baud]/[dataBits]/[parity]/[stopBits]";
            return false;
        }

        bool ok;
        addr = parts.at(0).toInt(&ok);
        if (!ok) {
            qDebug().noquote() << "Error: Device address (addr) must be a valid integer.";
            return false;
        }

        if (parts.size() >= 4) {
            const QString parityStr = parts.at(3).trimmed().toLower();
            int parityVal = -1;

            if (parityStr == "n") {
                parityVal = QSerialPort::NoParity;   // 0
            } else if (parityStr == "e") {
                parityVal = QSerialPort::EvenParity; // 2
            } else if (parityStr == "o") {
                parityVal = QSerialPort::OddParity;  // 3
            } else {
                // Опционально: проверка числового ввода (0, 2, 3)
                int val = parityStr.toInt(&ok);
                if (ok && (val == QSerialPort::NoParity || val == QSerialPort::EvenParity || val == QSerialPort::OddParity)) {
                    parityVal = val;
                }
            }

            if (parityVal == -1) {
                qDebug().noquote() << "Error: Invalid parity value. Use 'n' (None), 'e' (Even), or 'o' (Odd).";
                return false;
            }

            // Перезаписываем элемент в списке числовым значением
            parts[3] = QString::number(parityVal);
        }
    }

    return true;
}


void lbconsole::printToolchainProgress(qint64 received, qint64 total)
{
    bool tty = false;
#ifdef Q_OS_WIN
    tty = _isatty(_fileno(stderr)) != 0;
#else
    tty = isatty(fileno(stderr)) != 0;
#endif
    if (!tty || total <= 0)
        return;

    const int pct = static_cast<int>(received * 100 / total);
    const double receivedMb = static_cast<double>(received) / (1024.0 * 1024.0);
    // QString::number не зависит от локали, в отличие от printf("%.2f")
    const QByteArray receivedText =
        QString::number(receivedMb, 'f', 2).toLatin1();
    std::fprintf(stderr, "\r  %3d%%  %s / %lld Mb",
                 pct,
                 receivedText.constData(),
                 static_cast<long long>(total >> 20));
    std::fflush(stderr);
    toolchainProgressShown = true;
}

void lbconsole::finishToolchainProgress()
{
    if (!toolchainProgressShown)
        return;
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    toolchainProgressShown = false;
}

void lbconsole::handleToolchain(const QCommandLineParser &parser, const QStringList &args)
{
    static const QStringList known = {
        QStringLiteral("status"), QStringLiteral("install"),
        QStringLiteral("path"),   QStringLiteral("remove")
    };

    const QString sub = args.size() > 1 ? args.at(1) : QStringLiteral("status");

    if (!known.contains(sub)) {
        qDebug().noquote() << "unknown toolchain subcommand:" << sub;
        qDebug().noquote() << "usage: lbmbc toolchain [status|install|path|remove]";
        exitCode = 1;
        emit lbQuit();
        return;
    }

    if (sub == QLatin1String("install")) {
        lbtoolchain::request req;
        req.fromFile    = parser.isSet("from") ? parser.value("from") : QString();
        req.url         = parser.isSet("url")  ? parser.value("url")  : QString();
        req.keepArchive = parser.isSet("keep-archive");

        if (req.fromFile.isEmpty() && req.url.isEmpty() && lbtoolchain::isInstalled()) {
            qDebug().noquote() << "already installed:" << lbtoolchain::binDir();
            emit lbQuit();
            return;
        }

        qDebug().noquote() << QStringLiteral("installing xtensa-esp-elf %1")
                                  .arg(lbtoolchain::version());

        auto *tc = new lbtoolchain(this);
        connect(tc, &lbtoolchain::progress, this, &lbconsole::printToolchainProgress);
        connect(tc, &lbtoolchain::isInstallFinished, this,
                [this, tc](bool ok, const QString &err) {
                    finishToolchainProgress();
                    tc->deleteLater();
                    if (ok) {
                        qDebug().noquote() << "installed:" << lbtoolchain::binDir();
                    } else {
                        qDebug().noquote() << "error:" << err;
                        exitCode = 1;
                    }
                    emit lbQuit();
                });
        tc->install(req);
        return;
    }

    if (sub == QLatin1String("remove")) {
        auto *tc = new lbtoolchain(this);
        connect(tc, &lbtoolchain::isRemoveFinished, this,
                [this, tc](bool ok, const QString &path, const QString &err) {
                    tc->deleteLater();
                    if (ok) {
                        qDebug().noquote() << "removed:" << path;
                    } else {
                        qDebug().noquote() << "error:" << err;
                        exitCode = 1;
                    }
                    emit lbQuit();
                });
        tc->remove();
        return;
    }

    if (sub == QLatin1String("path")) {
        QString err;
        const QString bin = lbtoolchain::resolve({}, &err);
        if (bin.isEmpty()) {
            qDebug().noquote() << "error:" << err;
            exitCode = 1;
        } else {
            qDebug().noquote() << bin;
        }
        emit lbQuit();
        return;
    }

    // status
    auto *tc = new lbtoolchain(this);
    connect(tc, &lbtoolchain::isVerifyFinished, this,
            [this, tc](const lbtoolchain::status &st) {
                tc->deleteLater();
                qDebug().noquote() << "version  :" << lbtoolchain::version()
                                   << QStringLiteral("(gcc %1)").arg(lbtoolchain::gccNeed());
                qDebug().noquote() << "cache    :" << lbtoolchain::cacheRoot();
                qDebug().noquote() << "status   :" << (st.installed ? "installed" : "not installed");

                if (st.installed) {
                    qDebug().noquote() << "gcc      :" << st.gccVersion;
                    qDebug().noquote() << "bin      :" << st.binDir;
                } else {
                    if (!st.error.isEmpty())
                        qDebug().noquote() << "detail   :" << st.error;

                    QString err;
                    const QString bin = lbtoolchain::resolve({}, &err);
                    if (!bin.isEmpty())
                        qDebug().noquote() << "found    :" << bin << "(not the pinned version)";
                }
                emit lbQuit();
            });
    tc->verify();
}

void lbconsole::handleYamlTest(const QCommandLineParser &parser, const QStringList &args)
{
    if (!parser.isSet("test")) {
        qDebug().noquote() << "usage: lbmbc test [prog-path] --host NAME --test N [--yaml conf.yml]";
        exitCode = 1;
        emit lbQuit();
        return;
    }

    bool ok = false;
    const int num = parser.value("test").toInt(&ok);
    if (!ok) {
        qDebug().noquote() << "error: invalid program number:" << parser.value("test");
        exitCode = 1;
        emit lbQuit();
        return;
    }

    lbyaml yaml(parser.value("yaml"));
    if (yaml.getErr() != lbyaml::NoError) {
        qDebug().noquote() << "error:" << yaml.getErr();
        exitCode = 1;
        emit lbQuit();
        return;
    }

    if (args.size() > 1)
        yaml.setProgPath(args.at(1));
    yaml.setlbhost(parser.value("host"));

    QString archError;
    const QString arch = yaml.getArch(&archError);

    QString progError;
    const QString prog = yaml.getProg(num, &progError);

    qDebug().noquote() << "yaml    :" << parser.value("yaml");
    qDebug().noquote() << "host    :" << parser.value("host");
    qDebug().noquote() << "progpath:"
                       << (yaml.getProgPath().isEmpty()
                               ? QStringLiteral("<application dir>")
                               : yaml.getProgPath());

    if (arch.isEmpty())
        qDebug().noquote() << "arch    : error:" << archError;
    else
        qDebug().noquote() << "arch    :" << arch;

    if (prog.isEmpty())
        qDebug().noquote() << QStringLiteral("prog%1").arg(num).leftJustified(8) + QStringLiteral(": error: ") + progError;
    else
        qDebug().noquote() << QStringLiteral("prog%1").arg(num).leftJustified(8) + QStringLiteral(": ") + prog;

    if (arch.isEmpty() || prog.isEmpty())
        exitCode = 1;

    emit lbQuit();
}

void lbconsole::handleBuild(const QCommandLineParser &parser, const QStringList &args)
{
    if (args.size() < 2) {
        qDebug().noquote() << "usage: lbmbc build <file.c> [--arch ARCH]"
                              " [--build-dir DIR] [--compile-only] [--keep-build-dir]";
        exitCode = 1;
        emit lbQuit();
        return;
    }

    lbbuild::request req;
    req.sourceFile   = args.at(1);
    req.arch         = parser.isSet("arch") ? parser.value("arch") : QString();
    req.toolchainDir = parser.isSet("toolchain-dir") ? parser.value("toolchain-dir") : QString();
    req.buildDir     = parser.isSet("build-dir") ? parser.value("build-dir") : QString();
    req.keepBuildDir = parser.isSet("keep-build-dir");

    const QString arch = lbbuild::normalizeArch(
        req.arch.isEmpty() ? QStringLiteral("esp32s3") : req.arch);
    if (arch.isEmpty()) {
        qDebug().noquote() << "error: unsupported architecture:" << req.arch;
        exitCode = 1;
        emit lbQuit();
        return;
    }

    const bool compileOnly = parser.isSet("compile-only");
    const bool showBuildDir = parser.isSet("build-dir") || req.keepBuildDir;

    qDebug().noquote() << "building:" << req.sourceFile;
    qDebug().noquote() << "arch    :" << arch;

    auto *builder = new lbbuild(this);

    connect(builder, &lbbuild::outputLine, this,
            [](const QString &line) { qDebug().noquote() << line; });

    connect(builder, &lbbuild::stageChanged, this,
            [last = lbbuild::Stage::Idle](lbbuild::Stage stage) mutable {
                if (stage == last)
                    return;
                last = stage;
                switch (stage) {
                case lbbuild::Stage::Compiling:
                    qDebug().noquote() << "compiling...";
                    break;
                case lbbuild::Stage::Archiving:
                    qDebug().noquote() << "archiving...";
                    break;
                case lbbuild::Stage::Linking:
                    qDebug().noquote() << "linking...";
                    break;
                case lbbuild::Stage::Measuring:
                    qDebug().noquote() << "measuring...";
                    break;
                default:
                    break;
                }
            });

    connect(builder, &lbbuild::isPrepareFinished, this,
            [this, builder, compileOnly, showBuildDir](bool ok, const QString &error) {
                if (!ok) {
                    qDebug().noquote() << "error:" << error;
                    exitCode = 1;
                    builder->deleteLater();
                    emit lbQuit();
                    return;
                }
                if (showBuildDir)
                    qDebug().noquote() << "build   :" << builder->buildDir();
                if (compileOnly) {
                    builder->deleteLater();
                    emit lbQuit();
                    return;
                }
                builder->probe();
            });

    connect(builder, &lbbuild::isProbeFinished, this,
            [this, builder](bool ok, const lbbuild::sizes &sz, const QString &error) {
                builder->deleteLater();
                if (!ok) {
                    qDebug().noquote() << "error:" << error;
                    exitCode = 1;
                } else {
                    qDebug().noquote()
                        << QStringLiteral("sizes   : text=%1 data=%2 bss=%3 (0x%4/0x%5/0x%6)")
                               .arg(QString::number(sz.text),
                                    QString::number(sz.data),
                                    QString::number(sz.bss),
                                    QString::number(sz.text, 16),
                                    QString::number(sz.data, 16),
                                    QString::number(sz.bss, 16));
                }
                emit lbQuit();
            });

    builder->prepare(req);
}

void lbconsole::handleUpload(const QCommandLineParser &parser, const QStringList &args)
{
    if (args.size() < 2) {
        qDebug().noquote() << "usage: lbmbc upload <file.c> [--prog N] [--arch ARCH]"
                              " [--build-dir DIR] [--keep-build-dir]";
        exitCode = 1;
        emit lbQuit();
        return;
    }

    lbbuild::request req;
    req.sourceFile   = args.at(1);
    req.arch         = parser.isSet("arch") ? parser.value("arch") : QString();
    req.toolchainDir = parser.isSet("toolchain-dir") ? parser.value("toolchain-dir") : QString();
    req.buildDir     = parser.isSet("build-dir") ? parser.value("build-dir") : QString();
    req.keepBuildDir = parser.isSet("keep-build-dir");

    const QString arch = lbbuild::normalizeArch(
        req.arch.isEmpty() ? QStringLiteral("esp32s3") : req.arch);
    if (arch.isEmpty()) {
        qDebug().noquote() << "error: unsupported architecture:" << req.arch;
        exitCode = 1;
        emit lbQuit();
        return;
    }

    const bool showBuildDir = parser.isSet("build-dir") || req.keepBuildDir;

    quint32 prog = 0;
    if (parser.isSet("prog")) {
        bool ok = false;
        const int value = parser.value("prog").toInt(&ok);
        if (!ok || value < 0) {
            qDebug().noquote() << "error: invalid program number:" << parser.value("prog");
            exitCode = 1;
            emit lbQuit();
            return;
        }
        prog = static_cast<quint32>(value);
    }

    qDebug().noquote() << "building:" << req.sourceFile;
    qDebug().noquote() << "arch    :" << arch;

    auto *builder = new lbbuild(this);
    LBclient *lbc = new LBclient(this, {"getplace"}, LBclient::MaintainTCP);
    setlbAddr(parser, lbc);

    struct uploadState {
        bool done = false;
        bool disconnectPending = false;
        quint32 prog = 0;
        lbbuild::sizes sz;
        quint32 textExtra = 0;
        LBclient::program prg;
        QString disconnectMessage;
        QModbusDevice::Error disconnectError = QModbusDevice::NoError;
    };
    auto state = std::make_shared<uploadState>();
    state->prog = prog;
    auto finish = [this, builder, lbc, state](int code, const QString &message) {
        if (state->done)
            return;
        state->done = true;
        if (!message.isEmpty())
            qDebug().noquote() << message;
        exitCode = code;
        builder->deleteLater();
        lbc->deleteLater();
        emit lbQuit();
    };

    connect(builder, &lbbuild::outputLine, this,
            [](const QString &line) { qDebug().noquote() << line; });

    connect(builder, &lbbuild::stageChanged, this,
            [last = lbbuild::Stage::Idle](lbbuild::Stage stage) mutable {
                if (stage == last)
                    return;
                last = stage;
                switch (stage) {
                case lbbuild::Stage::Compiling:
                    qDebug().noquote() << "compiling...";
                    break;
                case lbbuild::Stage::Archiving:
                    qDebug().noquote() << "archiving...";
                    break;
                case lbbuild::Stage::Linking:
                    qDebug().noquote() << "linking...";
                    break;
                case lbbuild::Stage::Measuring:
                    qDebug().noquote() << "measuring...";
                    break;
                default:
                    break;
                }
            });

    connect(builder, &lbbuild::isPrepareFinished, this,
            [this, builder, showBuildDir, finish](bool ok, const QString &error) {
                if (!ok) {
                    finish(1, QStringLiteral("error: ") + error);
                    return;
                }
                if (showBuildDir)
                    qDebug().noquote() << "build   :" << builder->buildDir();
                builder->probe();
            });

    connect(builder, &lbbuild::isProbeFinished, this,
            [this, builder, lbc, finish, state](bool ok, const lbbuild::sizes &sz, const QString &error) {
                if (!ok) {
                    finish(1, QStringLiteral("error: ") + error);
                    return;
                }
                qDebug().noquote()
                    << QStringLiteral("sizes   : text=%1 data=%2 bss=%3 (0x%4/0x%5/0x%6)")
                           .arg(QString::number(sz.text),
                                QString::number(sz.data),
                                QString::number(sz.bss),
                                QString::number(sz.text, 16),
                                QString::number(sz.data, 16),
                                QString::number(sz.bss, 16));

                state->sz = sz;
                lbc->setLbPlace(state->prog, state->sz.text, state->sz.data, state->sz.bss);

                connect(lbc, &LBclient::isGetPlaceFinished, this,
                        [this, builder, finish, state]
                        (const LBclient::program &prg, const QString &message,
                         const QModbusDevice::Error error) {
                    if (error != QModbusDevice::NoError) {
                        finish(1, message);
                        return;
                    }
                    qDebug() << "Status:" << error << message;
                    qDebug().noquote()
                        << QStringLiteral("prg[%1] | sizes(t/d/b): %2 / %3 / %4 | offset: 0x%5 | addr(t/d/b): 0x%6 / 0x%7 / 0x%8 | textSha: %9 | dataSha: %10")
                               .arg(QString::number(prg.progn),
                                    QString::number(prg.textsz),
                                    QString::number(prg.datasz),
                                    QString::number(prg.bsssz),
                                    QString::number(prg.textOffset, 16),
                                    QString::number(prg.text, 16),
                                    QString::number(prg.data, 16),
                                    QString::number(prg.bss, 16),
                                    QString::fromLatin1(prg.textSha.toHex()),
                                    QString::fromLatin1(prg.dataSha.toHex()));
                    state->prg = prg;
                    builder->link(prg.text, prg.data, prg.bss, prg.textOffset,
                                  state->textExtra);
                });

                connect(builder, &lbbuild::isLinkFinished, this,
                        [this, lbc, finish, state]
                        (bool ok, const lbbuild::image &img, const QString &error) {
                    if (!ok) {
                        finish(1, QStringLiteral("error: ") + error);
                        return;
                    }
                    qDebug().noquote()
                        << QStringLiteral("image   : textAddr=0x%1 dataAddr=0x%2 bssAddr=0x%3 textOffset=0x%4\n"
                                          "          sizes   : text=%5 data=%6 bss=%7 (bytes: text=%8 data=%9)\n")
                               .arg(QString::number(img.textAddr, 16),
                                    QString::number(img.dataAddr, 16),
                                    QString::number(img.bssAddr, 16),
                                    QString::number(img.textOffset, 16),
                                    QString::number(img.sz.text),
                                    QString::number(img.sz.data),
                                    QString::number(img.sz.bss),
                                    QString::number(img.text.size()),
                                    QString::number(img.data.size()));

                    const bool haveDigests =
                        state->prg.textSha.size() == 32
                        && state->prg.dataSha.size() == 32;
                    if (haveDigests
                        && state->prg.textSha == img.textSha
                        && state->prg.dataSha == img.dataSha) {
                        finish(0, QStringLiteral("already uploaded as plcprog%1")
                                      .arg(state->prog));
                        return;
                    }
                    if (haveDigests) {
                        if (state->textExtra != 0) {
                            finish(1, QStringLiteral("same-size workaround failed: "
                                                     "PLC still reports different digests "
                                                     "for plcprog%1")
                                          .arg(state->prog));
                            return;
                        }
                        qDebug().noquote() << "using same_size_workaround...";
                        state->textExtra = 4;
                        state->prg = LBclient::program{};
                        lbc->setLbPlace(state->prog,
                                        state->sz.text + state->textExtra,
                                        state->sz.data, state->sz.bss);
                        lbc->Execute();
                        return;
                    }

                    lbc->setQueryString({"load"});
                    lbc->setLbImage(img);
                    lbc->Execute();
                });

                connect(lbc, &LBclient::ExecuteFinished, this,
                        [lbc, finish]
                        (const QString &message, const QModbusDevice::Error error) {
                    if (error != QModbusDevice::NoError) {
                        finish(1, message.isEmpty()
                                      ? QStringLiteral("upload failed: error %1")
                                            .arg(static_cast<int>(error))
                                      : message);
                        return;
                    }
                    if (lbc->getlbKey() == LBclient::KeyLoad) {
                        lbc->setQueryString({"plcprog"});
                        lbc->Execute();
                    } else if (lbc->getlbKey() == LBclient::KeyProg) {
                        finish(0, message.isEmpty()
                                      ? QStringLiteral("plcprog completed")
                                      : message);
                    }
                    // KeyGetplace: link or retry is already running
                });

                connect(lbc, &LBclient::lbDisconnect, this,
                        [this, finish, state](const QString &lbhost, const QString &message,
                                              const QModbusDevice::Error error) {
                    Q_UNUSED(lbhost);
                    state->disconnectMessage = message;
                    state->disconnectError = error;
                    if (state->disconnectPending)
                        return;
                    state->disconnectPending = true;
                    // QModbusTcpClient emits stateChanged(UnconnectedState) before
                    // errorOccurred(), so the first lbDisconnect may still carry an
                    // empty message. Give the final error a chance to arrive.
                    QTimer::singleShot(0, this, [finish, state]() {
                        finish(state->disconnectError == QModbusDevice::NoError ? 0 : 1,
                               state->disconnectMessage);
                    });
                });

                lbc->Execute();
            });

    builder->prepare(req);
}

void lbconsole::printOta(const QString &lbhost, const QStringList &result, const QString &message, const QModbusDevice::Error error)
{
    if(error==QModbusDevice::NoError){
    int width = 50;
#ifdef Q_OS_LINUX
    struct winsize w;
    ioctl(STDOUT_FILENO, TIOCGWINSZ, &w);
    width = std::max(10, w.ws_col - 61);
#endif
        int prc = (int)result.at(1).toFloat();
        // float cbt = result.at(0).toFloat()/1000;
        int pos = (result.at(1).toFloat() * width) / 100;
        if (prc!=prc_old || message!=""){
            std::cout << "\r[";
            for (int j = 0; j < width; ++j)
                std::cout << (j < pos ? "=" : (j == pos ? ">" : " "));
            std::cout << "] " << std::setw(3) << prc <<"% "<<
                result.at(0).toStdString()<<" "<<result.at(2).toStdString()<<" "<<std::setw(42)<<message.toStdString();
            std::cout<<std::flush;
            if (prc==100)
                std::cout<<std::endl;
        }
        prc_old = prc;
    }
    else
        qDebug().noquote()<<" "<<message;
}

void lbconsole::printMessage(const QString &lbstr, const QString &message, const QModbusDevice::Error error)
{
    if(error==QModbusDevice::NoError)
        qDebug().noquote()<<lbstr;
    else
        qDebug().noquote()<<message;
}

void lbconsole::printDisconnect(const QString &lbhost, const QString &message, const QModbusDevice::Error error)
{
    qDebug().noquote()<<message;
    emit lbQuit();
}
