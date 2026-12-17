#include "discover.h"
#include <QSerialPort>

#include <algorithm>

discover::discover(QObject *parent)
    : QObject{parent}
{
}


discover::~discover()
{
    // foreach (auto client, lbcMap) {
    //     if (client) {
    //         client->lbDisconnectDevice();
    //     }
    // }

    // QCoreApplication::processEvents();
}


void discover::execute(int ifindex) {
    QList<QNetworkInterface> qnif;
    if (ifindex == 0){
        qnif = getlbIfDiscover();
        //printlbInterface();
    }else if (QNetworkInterface::interfaceFromIndex(ifindex).isValid()){
        qnif.append(QNetworkInterface::interfaceFromIndex(ifindex));
    }else{
        emit discoverCompleted(lbDiscoverMap, SomeError, "Interface is not valid");
        this->deleteLater();
        return;
    }
    scanner = QList<Icmp6Scanner*>(qnif.size());
    for (int i=0;i<qnif.size();++i){
        scanner[i] = new Icmp6Scanner();
        scanner[i]->setTimeoutMs(waitingTime);
        connect(scanner.at(i), &Icmp6Scanner::replyReceived, this, &discover::isResponseReceived);
        connect(scanner.at(i), &Icmp6Scanner::scanFinished, this, &discover::isIfscanIsFinish);
        scanner.at(i)->sendMulticastRequest(qnif.at(i), QHostAddress(lbMulticastAddr));
        ScannCount++;
    }
}

void discover::executeRtu(const QList<ModbusRtuSettings> &rtuConfig, const int startAddr, const int endAddr, const int timeOut)
{
    if (startAddr > endAddr || endAddr > 254 || timeOut < 100 || timeOut > 10000){
        qDebug() << "Rtu address or timeout parametrs is not valid";
        emit discoverCompleted(lbDiscoverMap, SomeError, "Rtu address or timeout parametrs is not valid");
        this->deleteLater();
        return;
    }

    auto ports = getlbSerialDiscover();
    bool exist = false;

    for (const auto &config : rtuConfig) {
        if (std::any_of(ports.begin(), ports.end(), [&config](const QSerialPortInfo &portInfo){
                return portInfo.portName() == config.portName;
            })){
            exist = true;
        }else{
            exist = false;
        }
    }

    if (!exist){
        emit discoverCompleted(lbDiscoverMap, SomeError, "Rtu port is not valid");
        this->deleteLater();
        return;
    }

    m_rtuConfig = rtuConfig;
    RtuSettingsIterator = m_rtuConfig.constBegin();
    currentAddr = startAddr;

    auto lbMapIterator = lbcMap.insert(QString(),
            new LBclient(this, {{"get", "sys.ipaddr", "sys.devtype", "sys.macaddr", "sys.btnage"}}, LBclient::MaintainTCP));

    lbMapIterator.value()->setSerialAddr(RtuSettingsIterator->portName,
                                         currentAddr,
                                         RtuSettingsIterator->baudRate,
                                         RtuSettingsIterator->dataBits,
                                         RtuSettingsIterator->parity,
                                         RtuSettingsIterator->stopBits);
    lbMapIterator.value()->setCustomTimeout(timeOut);

    auto insertRtuAddr = [this](const ModbusRtuSettings& settings){
        ModbusRtuSettings rtu = settings;
        rtu.addr = currentAddr;
        return rtu;
    };

    connect(lbMapIterator.value(), &LBclient::ExecuteCompletedJson, this,
            [this, endAddr, startAddr, lbMapIterator, insertRtuAddr]
            (const QString &lbhost, const QJsonObject &Qjo, const QString &message, const QModbusDevice::Error error){
        float responseDelayMs = static_cast<float>(rtuTimer.nsecsElapsed()) / 1000000.0f;
        if (error == QModbusDevice::NoError){
            lbinfo inf;
            inf.ipv4 = Qjo.value("sys.ipaddr").toString();
            inf.type = Qjo.value("sys.devtype").toString();
            inf.mac = addColonsToMac(Qjo.value("sys.macaddr").toString());
            auto btn = Qjo.value("sys.btnage").toString().toDouble();
            if (btn!=-1 && btn<60)
                inf.btn = true;
            QString ipv6 = lbyaml::MacToIPv6(inf.mac);
            inf.rtuSettings = insertRtuAddr(*RtuSettingsIterator);
            inf.delay.append(responseDelayMs);
            inf.ifindex.append(inf.rtuSettings.portName);
            lbDiscoverMap.insert(ipv6, inf);
            emit rtuResponseReceived(inf);
        }
        if (currentAddr < endAddr){
            currentAddr++;
            lbMapIterator.value()->setCustomAddr(currentAddr);
            emit SendingRtuResponse(insertRtuAddr(*RtuSettingsIterator));
            rtuTimer.start();
            lbMapIterator.value()->Execute();

        }else{
            ++RtuSettingsIterator;
            currentAddr = startAddr;
            if (RtuSettingsIterator != m_rtuConfig.constEnd()){
                lbMapIterator.value()->setSerialAddr(RtuSettingsIterator->portName,
                                                     currentAddr,
                                                     RtuSettingsIterator->baudRate,
                                                     RtuSettingsIterator->dataBits,
                                                     RtuSettingsIterator->parity,
                                                     RtuSettingsIterator->stopBits);
                emit SendingRtuResponse(insertRtuAddr(*RtuSettingsIterator));
                rtuTimer.start();
                lbMapIterator.value()->Execute();
            }else{
                lbMapIterator.value()->lbDisconnectDevice();
            }
        }
    });
    connect(lbMapIterator.value(), &LBclient::lbDisconnect, this, [this]
            (const QString &lbhost, const QString &message, const QModbusDevice::Error error){
        getResults();
    });
    emit SendingRtuResponse(insertRtuAddr(*RtuSettingsIterator));
    rtuTimer.start();
    lbMapIterator.value()->Execute();
}

// QMap<QString, discover::lbinfo> discover::getlbDiscoverMap()
// {
//     return lbDiscoverMap;
// }

int discover::getWaitingTime() const
{
    return waitingTime;
}

void discover::setWaitingTime(int newWaitingTime)
{
    waitingTime = newWaitingTime;
}

QList<QNetworkInterface> discover::getlbIfDiscover()
{
    QList<QNetworkInterface> qlnet = QNetworkInterface::allInterfaces();
    qlnet.removeIf([](QNetworkInterface qif){
        auto a {[](QNetworkInterface i){
            foreach (QNetworkAddressEntry h, i.addressEntries()) {
                if (h.ip().protocol()==QAbstractSocket::IPv6Protocol)
                    return false;
            }
            return true;
        }};
        return !(bool)(qif.flags()&QNetworkInterface::IsUp) || (bool)(qif.flags()&QNetworkInterface::IsLoopBack) || a(qif);
    });
    return qlnet;
}

void discover::getResults()
{
    if (ScannCount == 0 && lbcCount == 0){
        emit discoverCompleted(lbDiscoverMap, NoError, NoErrorStr);
        this->deleteLater();
    }
}

float discover::delaytofloat(int d)
{
    return ((float)d)/1000;
}

QString discover::addColonsToMac(const QString &mac)
{
    if (mac.length() != 12) {
        return mac;
    }
    QString result;
    for (int i = 0; i < mac.length(); ++i) {
        if (i > 0 && i % 2 == 0) {
            result += ':';
        }
        result += mac[i];
    }
    return result;
}

QList<QSerialPortInfo> discover::getlbSerialDiscover()
{
    QList<QSerialPortInfo> availablePorts = QSerialPortInfo::availablePorts();
    availablePorts.removeIf([](const QSerialPortInfo &port) {
        // Исключаем порты, у которых нет Vendor ID (обычно это виртуальные или стандартные COM1/COM2)
        return !port.hasVendorIdentifier();
    });

    return availablePorts;
}

void discover::isIfscanIsFinish(const QString &name)
{
    // qDebug() << ScannCount << "Сканирование завершено на интерфейсе" << name;
    sender()->deleteLater();
    ScannCount--;
    getResults();
}

void discover::isResponseReceived(const QString &from, int rttmcs, int ifindex)
{
    emit icmpResponseReceived(from, rttmcs, ifindex);
    if (!lbDiscoverMap.contains(from)){
        lbinfo inf;
        inf.delay.append(delaytofloat(rttmcs));
        inf.ifindex.append(QString::number(ifindex));
        lbDiscoverMap.insert(from, inf);
        auto lbMapIterator = lbcMap.insert(from,
            new LBclient(this, {{"get", "sys.ipaddr", "sys.devtype", "sys.macaddr"},{"getconf"}},LBclient::MaintainTCP));
        connect(lbMapIterator.value(), &LBclient::ExecuteCompletedJson, this, &discover::isExecuteCompletedJson);
        connect(lbMapIterator.value(), &LBclient::lbDisconnect, this, &discover::islbHostDisconnect);
        // QUrl url = QUrl::fromUserInput(from);
        // url.setPort(502);
        lbMapIterator.value()->setTCPaddr(from, 502, QString::number(ifindex));
        lbMapIterator.value()->Execute();
        lbcCount++;
        lbFinishMap.insert(from, false);
    }else{
        lbDiscoverMap[from].delay.append(delaytofloat(rttmcs));
        lbDiscoverMap[from].ifindex.append(QString::number(ifindex));
    }
}

void discover::isExecuteCompleted(const QString &lbhost, const QStringList &result, const QString &message, const QModbusDevice::Error error)
{

    if (error == QModbusDevice::NoError){
        if (result.value(0).toDouble()!=-1 && result.value(0).toDouble()<60){
            lbinfo inf = lbDiscoverMap.value(lbhost);
            inf.btn = true;
            lbDiscoverMap.insert(lbhost, inf);
        }
    }
    // qDebug() << lbcCount << "Запросы Modbus (107) завершены по адресу" << lbhost;
    lbcMap.value(lbhost)->disconnect();
    lbcMap.value(lbhost)->lbDisconnectDevice();
    lbcCount--;
    lbFinishMap.insert(lbhost, true);
    getResults();
}

void discover::isExecuteCompletedJson(const QString &lbhost, const QJsonObject &Qjo, const QString &message, const QModbusDevice::Error error)
{
    lbinfo inf = lbDiscoverMap.value(lbhost);
    if (error == QModbusDevice::NoError){
        inf.ipv4 = Qjo.value("get").toObject().value("sys.ipaddr").toString();
        inf.type = Qjo.value("get").toObject().value("sys.devtype").toString();
        inf.mac = addColonsToMac(Qjo.value("get").toObject().value("sys.macaddr").toString());

        QJsonObject jObj = Qjo.value("getconf").toObject();
        auto jit = jObj.find("hostname");
        if (jit != jObj.end() && jit->isString()) {
            inf.name = jit->toString();
        }

        jObj = Qjo.value("getconf").toObject()
                   .value("slot-1").toObject()
                   .value("modbus_server").toObject();
        jit = jObj.find("rtu_addr");
        if (jit != jObj.end() && jit->isString()) { // Сначала проверяем end(), потом type()/isString()
            bool ok = false;
            int addr = jit->toString().toInt(&ok, 0);
            if (ok)
                inf.rtuSettings.addr = addr;
        }

        jObj = Qjo.value("getconf").toObject().value("slot-1").toObject();
        jit = jObj.find("rs485");
        if (jit != jObj.end() && jit->isObject()){
            const QJsonObject rtuObj = jit->toObject();
            inf.rtuSettings.baudRate = rtuObj.value("speed").toString().toInt();
            inf.rtuSettings.dataBits = rtuObj.value("bits").toString().toInt();
            inf.rtuSettings.stopBits = rtuObj.value("stop_bits").toString().toInt();
            const QString parityStr = rtuObj.value("parity").toString().trimmed().toLower();
            if (parityStr == "e") {
                inf.rtuSettings.parity = QSerialPort::EvenParity; // 2
            } else if (parityStr == "o") {
                inf.rtuSettings.parity = QSerialPort::OddParity;  // 3
            } else {
                // По умолчанию или при "n" ставим NoParity
                inf.rtuSettings.parity = QSerialPort::NoParity;   // 0
            }
        }
        lbDiscoverMap.insert(lbhost, inf);
        // qDebug() << lbcCount << "Запросы Modbus (107) завершены по адресу" << lbhost;
    }
    // qDebug() << lbcCount << "Запросы Modbus JSON по адресу" << lbhost;
    sender()->disconnect(lbcMap.value(lbhost), &LBclient::ExecuteCompletedJson, this, &discover::isExecuteCompletedJson);
    connect(lbcMap.value(lbhost), &LBclient::ExecuteCompleted, this, &discover::isExecuteCompleted);
    lbcMap.value(lbhost)->setQueryString({"get", "sys.btnage"});
    lbcMap.value(lbhost)->Execute();
}


void discover::islbHostDisconnect(const QString &lbhost, const QString &message, const QModbusDevice::Error error)
{
    if (!lbFinishMap.value(lbhost)){
        lbcCount--;
        getResults();
        // qDebug()<<"lbHostDisconnect is"<<lbhost;
    }
}

QDebug operator<<(QDebug out, const discover::lbinfo& inf){
    if (inf.btn)
        out.noquote()<<"*";
    out.noquote()<<inf.name<<" "<<inf.type<<" "<<inf.mac<<" "<<inf.ipv4;
    foreach (const auto i, inf.ifindex) {
        out<<"IF ="<<i;
    }
    foreach (const auto i, inf.delay) {
        out<<"delay ="<<i<<"ms";
    }
    if (inf.rtuSettings.addr > 0)
        out << QString("RTU: %1/%2/%3/%4/%5")
                   .arg(inf.rtuSettings.addr)
                   .arg(inf.rtuSettings.baudRate)
                   .arg(inf.rtuSettings.dataBits)
                   .arg(inf.rtuSettings.parity == QSerialPort::EvenParity ? "E" :
                            inf.rtuSettings.parity == QSerialPort::OddParity  ? "O" : "N")
                   .arg(inf.rtuSettings.stopBits);
    return out;
}

QString discover::lbinfo::toString() const
{
    QString str;
    if (btn) str.append("*");
    str += QString("%1 %2 %3 %4 ").arg(name, type, mac, ipv4);
    QStringList ifindexStr;
    for (const auto& i : ifindex) ifindexStr << "IF =" << i;
    str += ifindexStr.join(" ") + " ";
    QStringList delayStr;
    for (float d : delay) delayStr<<"delay ="<<QString::number(d)<<"ms";
    str += delayStr.join(" ");
    return str;
}
