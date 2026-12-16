#include "lbclient.h"
#include <QHostAddress>


const QModbusDevice::Error LBclient::lbSHAError = (QModbusDevice::Error)0x12;
const QModbusDevice::Error LBclient::lbJsonParseError = (QModbusDevice::Error)0x13;
const QModbusDevice::Error LBclient::lbKeyNotfoundError = (QModbusDevice::Error)0x14;
const QModbusDevice::Error LBclient::lbConfError = (QModbusDevice::Error)0x15;
const QModbusDevice::Error LBclient::lbYamlParsingError = (QModbusDevice::Error)0x16;
const QModbusDevice::Error LBclient::lbIpv6LinkLocalError = (QModbusDevice::Error)0x17;
const QModbusDevice::Error LBclient::lbPlcprogError = (QModbusDevice::Error)0x18;

const QString LBclient::KeyGet = "get";
const QString LBclient::KeySet = "set";
const QString LBclient::KeyForse = "force";
const QString LBclient::KeyUnforse = "unforce";
const QString LBclient::KeyRestart = "restart";
const QString LBclient::KeySettime = "settime";
const QString LBclient::KeyStats = "stats";
const QString LBclient::KeyGetconf = "getconf";
const QString LBclient::KeyConf = "conf";
const QString LBclient::KeyOta = "ota";
const QString LBclient::KeyFboot = "fboot";
const QString LBclient::KeyNofboot = "nofboot";
const QString LBclient::KeyLog = "log";
const QString LBclient::KeyFsformat = "fsformat";
const QString LBclient::KeyGetplace = "getplace";
const QString LBclient::KeyLoad = "load";
const QString LBclient::KeyProg = "plcprog";

const QString LBclient::lbSHAErrorStr = "Logic Box SHA256 control is not valid";
const QString LBclient::lbJsonParseErrorStr = "Logic Box JSON parse error: ";
const QString LBclient::lbKeyNotfoundErrorStr = "Logic Box key not found";

const QString LBclient::lbOtaWarningSlotStr = " Ota warning: waiting reply from slot";
const QString LBclient::lbOtaWarningStr = " Ota warning: waiting reply";
const QString LBclient::lbOtaCompletedStr = "Ota has completed successfully, please restart";
const QString LBclient::lbOtaUnitStr = "kb";
const QString LBclient::lbConfErrorTimeoutStr = "Set timeOut between requests out of range";
const QString LBclient::lbConfErrorFilenameStr = "File not found";
const QString LBclient::lbYamlParsingErrorStr = "Error parsing YAML: ";
const QString LBclient::lbFbootCompletedStr = "Fboot loaded correctly";
const QString LBclient::lbFbootUnitStr = "package";
const QString LBclient::lbCompletedStr = "Successfully";
const QString LBclient::lbFsformatCompletedStr = "Timed out but maybe because fsformat is slow";
const QString LBclient::lbIpv6LinkLocalStr = "The Link-Local IPv6 connection address must be specified together with the interface according to RFC 4291";
const QString LBclient::lbDeviceNotConfigureStr = "Device is not configured";
const QString LBclient::lbPlcprogErrorStr = "PLCPROG configuration error";
const QString LBclient::lbPlcprogCompletedStr = "PLCPROG completed";


LBclient::LBclient(QObject *parent) : QObject{parent}
{}

LBclient::LBclient(QObject *parent, const QStringList postArg, lbConnection conn) : LBclient(parent)
{
    lbConn = conn;
    setQueryString(postArg);
}

LBclient::LBclient(QObject *parent, const std::initializer_list<QStringList> postArg, lbConnection conn) : LBclient(parent)
{
    lbConn = conn;
    setQueryString(postArg);
}

LBclient::~LBclient()
{
    if (lbDevice) {
        if (auto qtDevice = dynamic_cast<QObject*>(lbDevice)) {
            if (lbReply) {
                lbReply->disconnect(this);
                lbReply->deleteLater();
                lbReply = nullptr;
            }
            lbDevice->disconnectSignals(this);
            lbDevice->disconnectDevice();
            qtDevice->deleteLater();
        }
        lbDevice = nullptr;
    }
    delete ton;
    delete pyaml;
    delete otafile;
}

bool LBclient::setTCPaddr(const QString addr, const int port, const QString iface)
{
    resetDevice();

    lbDevice = new lbModbusTcpClient(this);
    connect(dynamic_cast<QModbusDevice*>(lbDevice), &QModbusDevice::errorOccurred,
            this, &LBclient::isDeviceError);
    lbDevice->setNumberOfRetries(lbNumberOfRetries);

    lbhost = addr;
    lbDevice->setConnectionParameter(QModbusDevice::NetworkPortParameter, port);
    if (QHostAddress(addr).protocol()==QAbstractSocket::IPv6Protocol && !iface.isEmpty()){
        QString ipv6 = QString("[%1%2%3]").arg(addr, "%25", iface);
        lbDevice->setConnectionParameter(QModbusDevice::NetworkAddressParameter, ipv6);
        return true;
    }else if (QHostAddress(addr).protocol()==QAbstractSocket::IPv4Protocol)
    {
        lbDevice->setConnectionParameter(QModbusDevice::NetworkAddressParameter, addr);
        return true;
    }else if (QHostAddress(addr).protocol()==QAbstractSocket::IPv6Protocol && iface.isEmpty()){
        lbDevice->setDeviceError(lbIpv6LinkLocalStr, lbIpv6LinkLocalError);
        return false;
    }
    return false;
}

bool LBclient::setSerialAddr(const QString &portName, const int addr, int baudRate, int dataBits, int parity, int stopBits)
{
    resetDevice();

    lbhost = portName;
    lbAddr = addr;
    lbDevice = new lbModbusRtuClient(this);
    connect(dynamic_cast<QModbusDevice*>(lbDevice), &QModbusDevice::errorOccurred,
            this, &LBclient::isDeviceError);
    lbDevice->setNumberOfRetries(lbNumberOfRetries);

    lbDevice->setConnectionParameter(QModbusDevice::SerialPortNameParameter, portName);
    lbDevice->setConnectionParameter(QModbusDevice::SerialBaudRateParameter, baudRate);
    lbDevice->setConnectionParameter(QModbusDevice::SerialDataBitsParameter, dataBits);
    lbDevice->setConnectionParameter(QModbusDevice::SerialParityParameter, parity);
    lbDevice->setConnectionParameter(QModbusDevice::SerialStopBitsParameter, stopBits);

    return true;
}

void LBclient::setlbHost(const QString host, const QString filename, const QString iface)
{
    pyaml = new lbyaml(filename);
    if (pyaml->getErr() == lbyaml::NoError){
        pyaml->setlbhost(host);
        if (!dynamic_cast<lbModbusRtuClient*>(lbDevice))
            setTCPaddr(pyaml->getIPv6fromYaml(), 502, iface);
        else{
            int m_addr;
            int m_baudRate;
            int m_dataBits;
            int m_parity;
            int m_stopBits;
            if (pyaml->getRtuSettings(m_addr, m_baudRate, m_dataBits, m_parity, m_stopBits)){
                if (!(lbAddr == m_addr &&
                      lbDevice->connectionParameter(QModbusDevice::SerialBaudRateParameter) == m_baudRate &&
                      lbDevice->connectionParameter(QModbusDevice::SerialDataBitsParameter) == m_dataBits &&
                      lbDevice->connectionParameter(QModbusDevice::SerialParityParameter) == m_parity &&
                      lbDevice->connectionParameter(QModbusDevice::SerialStopBitsParameter) == m_stopBits)){
                    emit newRtuSettings(m_addr, m_baudRate, m_dataBits, m_parity, m_stopBits);
                }
            }
        }
    }else{
        lbDevice->setDeviceError(lbYamlParsingErrorStr + pyaml->getErr(),lbYamlParsingError);
    }
}

void LBclient::Execute()
{
    if (!lbDevice) {
        emit lbDisconnect(lbhost, lbDeviceNotConfigureStr, QModbusDevice::ConfigurationError);
        return;
    }
    m_pendingStop = 0;
    if (!lbVectorRequest.isEmpty()){
        lbResponseBuffer.clear();
        lbVectorRequest.clear();
        byteCount = initByteCount;
        lenCount = 0;
        i = 0;
        nextpack.first = null;
    }
    lbRequestIterator = lbVectorRequest.begin();
    createlbRequest(getJsonStr(queryString));
    old_queryString = queryString;
    if (lbDevice->error() == QModbusDevice::NoError){
        if (lbDevice->state() == QModbusDevice::ConnectedState){
            // lbDevice->setDeviceError("", QModbusDevice::NoError);
            Run();
        }else{
            if (auto qtDevice = dynamic_cast<QModbusDevice*>(lbDevice)) {
                connect(qtDevice, SIGNAL(stateChanged(QModbusDevice::State)),
                        this, SLOT(isConnected(QModbusDevice::State)));
            }
            lbDevice->connectDevice();
        }
    }else{
        Stoping();
    }
}

void LBclient::setQueryString(const QStringList qstr)
{
    if (!queryString.isEmpty())
        queryString.clear();
    QStringList interqstr;
    for (const auto &i : qstr) {
        const QStringList expanded = lbyaml::expandVar(i);
        for (const auto &j : expanded)
            interqstr << j;
    }
    queryString.append(interqstr);
    setlbBase(queryString.at(0)[0]);
}

void LBclient::setQueryString(const std::initializer_list<QStringList> qstr_list)
{
    if (!queryString.isEmpty())
        queryString.clear();
    for (const auto &qstr : qstr_list) {
        QStringList interqstr;
        for (const auto &i : qstr) {
            const QStringList expanded = lbyaml::expandVar(i);
            for (const auto &j : expanded)
                interqstr << j;
        }
        queryString.append(qstr);
    }
    setlbBase(queryString.at(0)[0]);
}

void LBclient::setTimeOut(const int t)
{
    if (t>=100 && t<=10000){
        if (!ton){
            ton = new QTimer(this);
            connect(ton, SIGNAL(timeout()),this, SLOT(isTimeout()));
        }
        ton->setSingleShot(true);
        ton->setInterval(t);
    }else{
        lbDevice->setDeviceError(lbConfErrorTimeoutStr, lbConfError);
        if (ton)
            ton->deleteLater();
        ton = nullptr;
    }
}

void LBclient::setOtaFilename(const QString path)
{
    if (otafile && otafile->isOpen())
        otafile->close();
    FirmwarePackage::remove(firmware);
    if (path.isEmpty()){
        lbDevice->setDeviceError("", QModbusDevice::NoError);
        return;
    }
    firmware = FirmwarePackage::prepare(path);
    if (!firmware.isOk()){
        lbDevice->setDeviceError("Firmware preparation error: " + firmware.error, lbConfError);
        return;
    }
    lbDevice->setDeviceError("", QModbusDevice::NoError);
    // qDebug() << firmware.path << firmware.temporary;
    // if (firmware.temporary) {
    //     emit ExecuteCompleted(lbhost, QStringList{"0", "0", lbOtaUnitStr},
    //                           "XZ is unpackaged",
    //                           QModbusDevice::NoError);

    // }
    otafile = new QFile(firmware.path);
    if (!otafile->open(QIODevice::ReadOnly)){
        lbDevice->setDeviceError(lbConfErrorFilenameStr, lbConfError);
    }
}

void LBclient::setSlot(const QStringList slot)
{
    QList<qsizetype> initList;
    foreach (auto i, slot) {
        bool isNum;
        qsizetype s = i.toInt(&isNum);
        if (isNum)
            initList<<s;
    }
    if (!initList.isEmpty() && initList.at(0)==0){
        lbType.slot.clear();
        // lbDevice->setTimeout((lbKey == KeyOta)?lbOtaSlotTimeout:lbDefaultTimeout);
    }else{
        lbType.slot = initList;
        // lbDevice->setTimeout(lbOtaSlotTimeout);
    }
}

void LBclient::setSlot(const qsizetype slot)
{
    lbType.slot.clear();
    if (slot!=0)
    // {
        lbType.slot<<slot;
        // lbDevice->setTimeout(lbOtaSlotTimeout);
    // }else
    //     lbDevice->setTimeout((lbKey == KeyOta)?lbOtaSlotTimeout:lbDefaultTimeout);
}

QModbusDevice::Error LBclient::getlbDeviceError()
{
    return lbDevice->error();
}

QString LBclient::getlbDeviceMessage()
{
    return lbDevice->errorString();
}

QString LBclient::getlbKey()
{
    return lbKey;
}

void LBclient::isConnected(QModbusDevice::State)
{
    switch (lbDevice->state()) {
    case QModbusDevice::ConnectedState:
        emit lbConnected(lbhost);
        Run();
        break;
    case QModbusDevice::UnconnectedState:
        Stoping();
        break;
    default:
        break;
    }
}

void LBclient::SendRequest()
{
    if (lbDevice && lbDevice->state() == QModbusDevice::ConnectedState){
        if (lbReply){
            lbReply->disconnect(this);
            lbReply->deleteLater();
            lbReply = nullptr;
        }
        printRequestDiag(*lbRequestIterator);
        lbReply = lbDevice->sendRawRequest(*lbRequestIterator,lbAddr);
        ++lbRequestIterator;
        if (!lbReply) {
            lbDevice->disconnectDevice();
            return;
        }
        connect(lbReply,SIGNAL(finished()), this, SLOT(isRequestFinish()));
    }
}

void LBclient::Stoping()
{
    // qDebug() << "Stoping";
    if (lbReply) {
        lbReply->disconnect(this);
        lbReply->deleteLater();
        lbReply = nullptr;
    }
    if (otafile && otafile->isOpen())
        otafile->close();
    FirmwarePackage::remove(firmware);

    if (!lbDevice)
        return;

    // QModbusTcpClient emits stateChanged(UnconnectedState) before
    // errorOccurred(). Defer a disconnect without error to let the final
    // error state arrive; a real error is emitted immediately.
    if (lbDevice->error() != QModbusDevice::NoError) {
        m_pendingStop = 0;
        emit lbDisconnect(lbhost, lbDevice->errorString(), lbDevice->error());
        return;
    }

    if (m_pendingStop != 0)
        return;

    const quint64 token = ++m_stopTokenCounter;
    m_pendingStop = token;
    QMetaObject::invokeMethod(this, [this, token]() {
        if (m_pendingStop != token)
            return;
        m_pendingStop = 0;
        if (!lbDevice)
            return;
        emit lbDisconnect(lbhost, lbDevice->errorString(), lbDevice->error());
    }, Qt::QueuedConnection);
}

void LBclient::Run()
{
    switch (lbType.alg) {
    case lbota:
        lbDevice->setTimeout((!lbType.slot.isEmpty())?lbOtaSlotTimeout:lbOtaTimeout);
        lbDevice->setEnablePassTimeOut(true);
        break;
    case lblog:
        lbDevice->setTimeout((!lbType.slot.isEmpty())?lbLogSlotTimeout:lbLogTimeout);
        break;
    case lbcmd:
        if (lbKey==KeyFboot  || lbKey==KeyFsformat){
            lbDevice->setTimeout(lbFbootTimeout);
            if (lbKey==KeyFsformat) lbDevice->setEnablePassTimeOut(true);
        }
        else{
            if (dynamic_cast<lbModbusTcpClient*>(lbDevice))
                lbDevice->setTimeout((!lbType.slot.isEmpty())?lbOtaSlotTimeout:lbDefaultTimeout);
            else if (dynamic_cast<lbModbusRtuClient*>(lbDevice))
                lbDevice->setTimeout((!lbType.slot.isEmpty())?lbOtaSlotTimeout:lbDefaultRtuTimeout);
        }
        break;
    case lbprog:
        lbDevice->setTimeout(lbPlcProgTimeout);
        break;
    default:
        if (dynamic_cast<lbModbusTcpClient*>(lbDevice))
            lbDevice->setTimeout(lbDefaultTimeout);
        else
            lbDevice->setTimeout(lbDefaultRtuTimeout);
        break;
    }
    if (customTimeout != 0)
        lbDevice->setTimeout(customTimeout);
    lbRequestIterator = lbVectorRequest.begin();
    SendRequest();
}

QByteArray LBclient::getlbSHA(const QModbusResponse &response)
{
    QByteArray respSHA(response.data().remove(0, 3));
    respSHA.resize(lbModbusClient::lbLenSHA);
    return respSHA;
}

QJsonParseError LBclient::lbParseJson(const QByteArray &lbJsonStr, QJsonObject &paramJsonObj)
{
    QJsonParseError errJson;
    QJsonDocument docRead;
    paramJsonObj = QJsonObject();
    docRead = docRead.fromJson(lbJsonStr, &errJson);
    if (errJson.error == QJsonParseError::NoError){
        QJsonObject jObj = docRead.object();
        const QStringList keys = jObj.keys();
        if (!keys.empty() && keys.size()==1){
            MulpipleRequest = false;
            if (keys.at(0)==KeyGet || keys.at(0)==KeyStats || keys.at(0)==KeySet)
                paramJsonObj = jObj[keys.at(0)].toObject();
            else if (keys.at(0)==KeyGetconf){
                lbParseGetconf(docRead, errJson, jObj, paramJsonObj);
                if (errJson.error == QJsonParseError::NoError)
                    paramJsonObj = docRead.object();
            }
        }else if (!keys.empty() && keys.size()>1) {
            MulpipleRequest = true;
            for (const auto &k : keys) {
                if (k==KeyGetconf){
                    lbParseGetconf(docRead, errJson, jObj, paramJsonObj);
                    if (errJson.error == QJsonParseError::NoError)
                        paramJsonObj.insert(KeyGetconf, docRead.object());
                }else{
                    paramJsonObj.insert(k, jObj[k]);
                }
            }
        }else{
            paramJsonObj = jObj;
        }
    }
    return errJson;
}

void LBclient::lbParseGetconf(QJsonDocument &qjd, QJsonParseError &qjperr, const QJsonObject &jobj, QJsonObject &pjobj)
{
    if (jobj.value(KeyGetconf).isString()){
        QString confstr = jobj[KeyGetconf].toString();
        if (confstr!=""){
            QByteArray qbacs = confstr.toUtf8();
            qjd = qjd.fromJson(qbacs, &qjperr);
        }
    }
}

QJsonValue LBclient::QueryToJson(QStringList query, QJsonObject (*pf)(QStringList))
{
    // QJsonObject jObj;
    // QJsonObject parjObj;
    query.removeFirst();
    query.sort();
    return pf(query);
    // parjObj.insert(key,jObj);
    // return parjObj;
    // QJsonDocument jDoc(parjObj);
    // return jDoc.toJson(QJsonDocument::Compact);
}

QJsonValue LBclient::QueryToJson(QStringList query)
{
    // QJsonObject jObj;
    query.removeFirst();
    if (query.size()!=0)
        return QJsonValue(query[0]);
    else
        return QJsonValue("1");

    // QJsonDocument jDoc(jObj);
    // return jDoc.toJson(QJsonDocument::Compact);
}

QJsonValue LBclient::FbootToJson()
{
    // QJsonObject jObj;
    // jObj.insert(lbKey, QString::fromUtf8(otafile->readAll()));
    // QJsonDocument jDoc(jObj);
    nw = 0;
    percent = "";
    return QJsonValue(QString::fromUtf8(otafile->readAll()));
}

QJsonObject LBclient::methodGet(QStringList query)
{
    QJsonObject jObj;
    for (int i=0;i<query.size();i++){
        jObj.insert(query[i],"");
    }
    return jObj;
}

QJsonObject LBclient::methodSet(QStringList query)
{
    QJsonObject jObj;
    for (int i=0;i<query.size();i++){
        if (query[i].contains("="))
            jObj.insert(query[i].sliced(0,query[i].indexOf("=")),
                        query[i].sliced(query[i].indexOf("=")+1));
    }
    return jObj;
}


void LBclient::setlbBase(const QString str)
{
    QList<qsizetype> f;
    qsizetype i = 0;
    do {
        i = str.indexOf("/", i+1);
        if (i!=-1)
            f.append(i);
    } while (i!=-1);
    if (f.isEmpty())
        lbKey = str;
    else {
        auto j = f.begin();
        lbKey = str.first(*j);
        do {
            if (j+1==f.end())
                lbType.slot.append(str.sliced(*j+1).toInt());
            else
                lbType.slot.append(str.sliced(*j+1, *(j+1)-*j-1).toInt());
            j++;
        } while (j!=f.end());
    }
    if (lbKey == KeyConf){
        lbType.alg = lbconf;
        // lbDevice->setTimeout(lbDefaultTimeout);
    }
    else if (lbKey == KeyOta){
        // lbDevice->setTimeout((!lbType.slot.isEmpty())?lbOtaSlotTimeout:lbOtaTimeout);
        // lbDevice->setEnablePassTimeOut(true);
        lbType.alg = lbota;
    }
    else if (lbKey == KeyLog){
        if (queryString.at(0).size()>1)
            lblogKey = queryString.at(0).at(1);
        if (queryString.at(0).size()>2)
            lblogKey.append(QChar::Null + queryString.at(0).at(2));
        // lbDevice->setTimeout((!lbType.slot.isEmpty())?lbLogSlotTimeout:lbLogTimeout);
        lbType.alg = lblog;
    }
    else if (lbKey == KeyFsformat){
        // lbDevice->setEnablePassTimeOut(true);
        lbType.alg = lbcmd;
    }
    // else if (lbKey == KeyGetplace)
    //     lbType.alg = lbplace;
    // else if (lbKey == KeyLoad)
    //     lbType.alg = lbload;
    // else if (lbKey == KeyProg)
    //     lbType.alg = lbprog;
    else{
        lbType.alg = lbcmd;
        // lbDevice->setTimeout((!lbType.slot.isEmpty())?lbOtaSlotTimeout:lbDefaultTimeout);
    }
}

int LBclient::NowWriteToInt(QString str)
{
    const QString nwa = "now write at ";
    const QString rwo = "received whole image";
    if (str.contains(nwa))
        return str.remove(nwa).toInt();
    if (str.contains(rwo))
        return otafile->size();
    else{
        return -1;
    }
    return 0;
}

QString LBclient::nwToFloatStr(int nw)
{
    return QString::number((float)nw/1000,'f',2);
}

QString LBclient::nwToPercentStr(int nw, qint64 size)
{
    return QString::number(100.0*(float)nw/(float)size,'g',4);
}


void LBclient::insertQuint32(QByteArray &qba, qsizetype pos, qsizetype data)
{
    QByteArray pkt;
    QDataStream pktStream(&(pkt),QIODeviceBase::ReadWrite);
    pktStream<<static_cast<quint32>(data);
    qba.replace(pos,4,pkt);
}

void LBclient::resetDevice()
{
    m_pendingStop = 0;
    if (!lbDevice)
        return;

    if (lbReply) {
        lbReply->disconnect(this);
        lbReply->deleteLater();
        lbReply = nullptr;
    }

    lbDevice->disconnectSignals(this);
    lbDevice->disconnectDevice();
    lbDevice->deleteLater();
    lbDevice = nullptr;
}

void LBclient::setAlglbplace()
{
    lbType.alg = lbplace;
}

void LBclient::setAlglbload()
{
    lbType.alg = lbload;
}

void LBclient::setAlglbprog()
{
    lbType.alg = lbprog;
}

void LBclient::setLbPlace(const quint32 &newProg, const quint32 &newText, const quint32 &newData, const quint32 &newBss)
{
    lbPlace.progn = newProg;
    lbPlace.text = newText;
    lbPlace.data = newData;
    lbPlace.bss = newBss;
}

void LBclient::setLbImage(const lbbuild::image &img)
{
    if (img.textSha.size() != 32 || img.dataSha.size() != 32) {
        if (lbDevice)
            lbDevice->setDeviceError(lbPlcprogErrorStr, lbPlcprogError);
        return;
    }

    lbProg.textSha = img.textSha;
    lbProg.dataSha = img.dataSha;
    lbImage = img.text + img.data;
}

void LBclient::setLbProg(const quint32 &newProg)
{
    lbPlace.progn = newProg;
}


void LBclient::isRequestFinish()
{
    if (lbDevice->state() == QModbusDevice::ConnectedState){
        if (lbReply->error()==QModbusDevice::NoError){
            printResponseDiag(lbReply->rawResult());
            ++i;
            if (lbVectorRequest.end() != lbRequestIterator){
                if (lbKey==KeyFboot){
                    nw=lbRequestIterator-lbVectorRequest.begin();
                    //percent = QString::number(100.0*(float)nw/(float)(lbVectorRequest.size()-1),'g',4);
                    percent = nwToPercentStr(nw, lbVectorRequest.size()-1);
                    emit ExecuteCompletedStr(QString::number(nw),lbDevice->errorString(), lbDevice->error());
                    emit ExecuteCompleted(lbhost, QStringList{QString::number(nw), percent, lbFbootUnitStr}, lbDevice->errorString(), lbDevice->error());
                    // qDebug()<<lbVectorRequest.size()<<" "<<lbRequestIterator-lbVectorRequest.begin();
                }
                lbReply->disconnect(this);
                lbReply->deleteLater();
                lbReply = nullptr;
                SendRequest();
            }else if (!islbRespondMore(lbReply)){
                switch (lbType.alg) {
                case lbcmd:
                    if (lberr==lbModbusClient::TimeOutError){
                        if (lbConn == NotMaintainTCP)
                            lbDevice->disconnectDevice();
                    }
                    else if (lbResponseSHA != QCryptographicHash::hash(lbResponseBuffer,QCryptographicHash::Sha256)){
                        lbDevice->setDeviceError(lbSHAErrorStr, lbSHAError);
                        lbDevice->disconnectDevice();
                    }else{
                        QJsonParseError errJson = lbParseJson(lbResponseBuffer , lbRequestQjo);
                        if (errJson.error != QJsonParseError::NoError){
                            lbDevice->setDeviceError(lbJsonParseErrorStr + errJson.errorString(), lbJsonParseError);
                            lbDevice->disconnectDevice();
                        }else{
                            if (lbKey==KeyFboot)
                                lbDevice->setDeviceError(lbFbootCompletedStr, QModbusDevice::NoError);
                            else if (lbKey==KeyNofboot)
                                lbDevice->setDeviceError(lbCompletedStr, QModbusDevice::NoError);
                            else{
                                emit ExecuteCompleted(lbhost, getResults(lbRequestQjo), lbDevice->errorString(), lbDevice->error());
                                emit ExecuteCompletedJson(lbhost, lbRequestQjo, lbDevice->errorString(), lbDevice->error());
                            }
                            printResultsDiag();
                            if (ton!=nullptr)
                                ton->start();
                            else if (lbConn == NotMaintainTCP)
                                lbDevice->disconnectDevice();
                        }
                    }
                    break;
                case lblog:
                case lbota:
                case lbconf:
                case lbplace:
                case lbload:
                case lbprog:
                    if (lbConn == NotMaintainTCP)
                        lbDevice->disconnectDevice();
                    else{
                        // qDebug()<<"OK";
                        const QString message = (lbType.alg == lbprog)
                                ? lbDevice->errorString() : QString();
                        lbDevice->setDeviceError("", QModbusDevice::NoError);
                        emit ExecuteFinished(message, lbDevice->error());
                    }
                    break;
                default:
                    break;
                }
            }
        }
        else if (lbReply->error()!=QModbusDevice::NoError) {
            // qDebug()<<"FAIL >>>>>> "<<lbhost<<lbReply->error()<<lbReply->errorString();
            if (lbReply->error() == QModbusDevice::ConnectionError ||
                lbDevice->error() == QModbusDevice::ConnectionError) {
                lbDevice->disconnectDevice(); // Вызовет stateChanged(UnconnectedState) -> Stoping() -> lbDisconnect
                return;
            }

            if (lbConn != NotMaintainTCP){
                QString message = lbReply->errorString();
                if (lbDevice->error() == lbModbusClient::lbNotValidResponse) {
                    const QString deviceMessage = lbDevice->errorString();
                    if (!deviceMessage.isEmpty())
                        message = deviceMessage;
                }
                lbDevice->setDeviceError("", QModbusDevice::NoError);
                emit ExecuteFinished(message, lbReply->error());
            }
            emit ExecuteCompletedStr("",lbReply->errorString(), lbReply->error());
            emit ExecuteCompletedJson(lbhost, lbRequestQjo, lbReply->errorString(), lbReply->error());
            emit ExecuteCompleted(lbhost, QStringList{}, lbReply->errorString(), lbReply->error());
            if (lbConn == NotMaintainTCP)
                lbDevice->disconnectDevice();
        }
    }
    // this->dumpObjectTree();
}

void LBclient::isTimeout()
{
    if (old_queryString == queryString){
        lbRequestIterator = lbVectorRequest.begin();
        byteCount = initByteCount;
        lenCount = 0;
        i = 0;
        lbResponseBuffer.clear();
        SendRequest();
    }else
        Execute();
}

void LBclient::isDeviceError(QModbusDevice::Error error)
{
    if (!lbDevice || error == QModbusDevice::NoError)
        return;
    if (error == QModbusDevice::ConnectionError || error == QModbusDevice::ConfigurationError) {
        if (lbReply) {
            lbReply->disconnect(this);
            lbReply->deleteLater();
            lbReply = nullptr;
        }
        if (lbDevice->state() != QModbusDevice::UnconnectedState) {
            lbDevice->disconnectDevice();
        } else {
            Stoping();
        }
    }
}

void LBclient::setCustomTimeout(int newCustomTimeout)
{
    customTimeout = newCustomTimeout;
}

void LBclient::setCustomAddr(const int newAddr)
{
    if (newAddr > 0 && newAddr < 255)
        lbAddr = newAddr;
}

bool LBclient::getMulpipleRequest() const
{
    return MulpipleRequest;
}

void LBclient::lbDisconnectDevice()
{
    lbDevice->disconnectDevice();
}

void LBclient::setLbConn(lbConnection newLbConn)
{
    lbConn = newLbConn;
}

void LBclient::createlbRequest(QByteArray lbJsonStr)
{
    QByteArray lbArr(252,(char)0x00);
    qsizetype pos = 0;
    if (!lbType.slot.isEmpty())
        lbWrapSlot(pos, getLenlbArr(lbType.slot.size()*2+1, lbArr, lbJsonStr), lbArr);
    else
        lbArr.replace(pos + 1, 1, QByteArray(1, getLenlbArr(pos, lbArr, lbJsonStr)));
    switch (nextpack.first) {
    case Acmds:
        !lbType.slot.isEmpty()?lbJsonStr.remove(0, MaxLenSlot):lbJsonStr.remove(0, MaxLenCmds);
    case Aconf:
        lbVectorRequest.append(QModbusRequest(lbModbusClient::LogicBox, lbArr));
        lbRequestIterator = lbVectorRequest.begin();
        nextpack.second = start;
        if (neednext)
            createlbRequest(lbJsonStr);
        break;
    case Aupdate:
        lbRequestIterator = lbVectorRequest.insert(++static_cast<QVector<QModbusRequest>::const_iterator>(lbRequestIterator),
                                                   QModbusRequest(lbModbusClient::LogicBox, lbArr));
        nextpack.second = update;
        if (neednext){
            lbJsonStr.remove(0, MaxLenUpdate);
            createlbRequest(lbJsonStr);
        }
        break;
    case Astart:
        lbRequestIterator = lbVectorRequest.insert(static_cast<QVector<QModbusRequest>::const_iterator>(lbRequestIterator),
                                                   QModbusRequest(lbModbusClient::LogicBox, lbArr));
        nextpack.second = update;
        if (neednext){
            lbJsonStr.remove(0, MaxLenStart);
            createlbRequest(lbJsonStr);
        }
        break;
    default:
        lbVectorRequest.append(QModbusRequest(lbModbusClient::LogicBox, lbArr));
        break;
    }
}



qsizetype LBclient::lbWrapSlot(qsizetype pos, qsizetype len, QByteArray &arr, const qsizetype lev)
{
    arr.replace(pos,1,QByteArray(1,slot));
    pos++;
    if (lev==0){
        arr.replace(pos,1,QByteArray(1,len));
        pos++;
    }
    arr.replace(pos,1,QByteArray(1,lbType.slot.at(lev)));
    pos++;
    qsizetype l = lev + 1;
    if (lbType.slot.size()>1 && l<lbType.slot.size())
        lbWrapSlot(pos, len, arr, l);
    return pos;
}

qsizetype LBclient::getLenlbArr(qsizetype pos, QByteArray &arr, const QByteArray& JsonStr)
{
    // qsizetype len;
    switch (lbType.alg){
    case lbcmd:
        return insertTaglbArr(arr, pos, (lbVectorRequest.isEmpty())?cmds:nextpack.second, JsonStr);
        break;
    case lbconf:
        return insertTaglbArr(arr, pos, (lbVectorRequest.isEmpty())?conf:nextpack.second, JsonStr);
        break;
    case lbota:
        nw = 0;
        percent = "";
        insertTaglbArr(arr, pos, ota_begin);
        // return (!lbType.slot.isEmpty())?0x06:0x04;
        return lbType.slot.size()*2 + 4;
        break;
    case lblog:
        lblogfd = 0;
        insertTaglbArr(arr, pos, loggrep);
        return (!lbType.slot.isEmpty())?(lblogKey.size() + 3):(lblogKey.size() + 1);
        break;
    case lbplace:
        return insertTaglbArr(arr, pos, getplace);
        break;
    case lbload:
        return insertTaglbArr(arr, pos, (lbVectorRequest.isEmpty())?start:nextpack.second, JsonStr);
    case lbprog:
        return insertTaglbArr(arr, pos, plcprog);
    default:
        break;
    }
    return 0;
}

qsizetype LBclient::insertTaglbArr(QByteArray& arr, qsizetype pos, Tag tag, const QByteArray &JsonStr)
{
    arr.replace(pos,1,QByteArray(1,tag));
    (!lbType.slot.isEmpty())?pos++:pos+=2;
    switch (tag){
    case cmds:
        nextpack.first = Acmds;
        arr.replace(pos,lbModbusClient::lbLenSHA,QCryptographicHash::hash(JsonStr,QCryptographicHash::Sha256));
        if (JsonStr.size()<=MaxLenCmds){
            arr.replace(pos+32,JsonStr.size(),JsonStr);
            return (!lbType.slot.isEmpty())?JsonStr.size() + lbModbusClient::lbLenSHA + 2*lbType.slot.size():
                       JsonStr.size() + lbModbusClient::lbLenSHA;
        }else{
            neednext = true;
            arr.replace(pos+32,MaxLenCmds,JsonStr.sliced(0,MaxLenCmds));
            return MaxLenUpdate;
        }
        break;
    case start:
        nextpack.first = Astart;
        if (JsonStr.size()<=MaxLenStart){
            neednext = false;
            arr.replace(pos+3,1,QByteArray(1,MaxLenUpdate));
            arr.replace(pos+4,JsonStr.size(),JsonStr);
            return JsonStr.size() + ((lbType.alg==lbconf || lbType.alg==lbload)?0:4);
        }else{
            neednext = true;
            insertQuint32(arr, pos, JsonStr.size() + ((lbType.alg==lbconf || lbType.alg==lbload)?0:4));
            arr.replace(pos+4,MaxLenStart,JsonStr.first(MaxLenStart));
            return MaxLenUpdate;
        }
        break;
    case update:
        nextpack.first = Aupdate;
        if (JsonStr.size()<=MaxLenUpdate){
            neednext = false;
            arr.replace(pos,JsonStr.size(),JsonStr);
            return JsonStr.size();
        }else{
            arr.replace(pos,MaxLenUpdate,JsonStr.first(MaxLenUpdate));
            return MaxLenUpdate;
        }
        break;
    case conf:
        nextpack.first = Aconf;
        neednext = true;
        arr.replace(pos,lbModbusClient::lbLenSHA,QCryptographicHash::hash(JsonStr,QCryptographicHash::Sha256));
        return lbModbusClient::lbLenSHA;
        break;
    case confstat:
        break;
    case more:
        insertQuint32(arr, pos, byteCount += 0xF9);
        break;
    case ota_begin:
        insertQuint32(arr, pos, otafile->size());
        break;
    case ota_write:
        insertQuint32(arr, pos, otafile->pos());
        pos+=4;
        arr.replace(pos,byteRemained,otafile->read(byteRemained));
        break;
    case ota_end:
        break;
    case loggrep:
        arr.replace(pos,1, QByteArray(1,xlblogTimeout));
        pos++;
        arr.replace(pos,lblogKey.size(), lblogKey.toUtf8());
        break;
    case logmore:
        arr.replace(pos,1,QByteArray(1,lblogfd));
        break;
    case getplace:
    {
        QByteArray ba;
        QDataStream out(&ba, QIODevice::WriteOnly);
        out << lbPlace.progn << lbPlace.text << lbPlace.data << lbPlace.bss;
        arr.replace(pos, 16, ba);
    }
        return 32;
        break;
    case plcprog:
    {
        QByteArray ba;
        QDataStream out(&ba, QIODevice::WriteOnly);
        out << lbProg.progn
            << lbProg.textsz
            << lbProg.datasz
            << lbProg.bsssz
            << lbProg.textOffset
            << lbProg.text
            << lbProg.data
            << lbProg.bss;
        out.writeRawData(lbProg.textSha.constData(), 32);
        out.writeRawData(lbProg.dataSha.constData(), 32);
        arr.replace(pos, ba.size(), ba);
    }
        return 96;
        break;
    default:
        break;
    }
    return 0;
}

void LBclient::SendAfterRequest(Tag tag)
{
    lbReply->deleteLater();
    QByteArray lbArr(252,(char)0x00);
    qsizetype pos = 0;
    if (!lbType.slot.isEmpty())
        lbWrapSlot(pos, getLenlbArrAfter(lbType.slot.size()*2+1, lbArr, tag), lbArr);
    else
        lbArr.replace(pos + 1, 1, QByteArray(1, getLenlbArrAfter(pos, lbArr, tag)));
    printRequestDiag(QModbusRequest(lbModbusClient::LogicBox, lbArr));
    lbReply = lbDevice->sendRawRequest(QModbusRequest(lbModbusClient::LogicBox, lbArr),lbAddr);
    connect(lbReply,SIGNAL(finished()), this, SLOT(isRequestFinish()));
}

qsizetype LBclient::getLenlbArrAfter(qsizetype pos, QByteArray &arr, Tag tag)
{
    qsizetype len = 0;
    switch (lbType.alg){
    case lbcmd:
    case lbconf:
        len = 0x04;
        break;
    case lbota:
        if (tag==ota_end){
            len = (!lbType.slot.isEmpty())?2*lbType.slot.size():0x0;
            break;
        }
        if (!lbType.slot.isEmpty()){
            if (otafile->bytesAvailable()>MaxLenStart - 2*lbType.slot.size())
                // byteRemained = MaxLenOtaWriteSlot;
                byteRemained = MaxLenStart - 2*lbType.slot.size();
            else
                byteRemained = otafile->bytesAvailable();
            len = byteRemained + 0x4 + 2*lbType.slot.size();
        }else{
            if (otafile->bytesAvailable()>MaxLenStart)
                byteRemained = MaxLenStart;
            else
                byteRemained = otafile->bytesAvailable();
            len = byteRemained + 0x4;
        }
        break;
    case lblog:
        len = (!lbType.slot.isEmpty())?0x3:0x1;
        break;
    default:
        break;
    }
    insertTaglbArr(arr, pos, tag);
    return len;
}

QList<QStringList> LBclient::getQueryString() const
{
    return queryString;
}

void LBclient::setMaxOtaTimeOutCount(const int newMaxOtc)
{
    if (lbDevice && newMaxOtc >= 0 && newMaxOtc <= 10)
        lbDevice->maxOTC = newMaxOtc;
}

void LBclient::setDebugMask(int mask)
{
    debugMask = static_cast<DebugMaskBit>(mask);
}


QJsonValue LBclient::getJsonValue(QStringList query, const QString lbKey)
{
    if (lbKey==KeyGet && query.size()>1)
        return QueryToJson(query, methodGet);
    else if (lbKey==KeySet && query.size()>1)
        return QueryToJson(query, methodSet);
    else if (lbKey==KeyForse && query.size()>1)
        return QueryToJson(query, methodSet);
    else if (lbKey==KeyUnforse && query.size()>1)
        return QueryToJson(query, methodGet);
    else if (lbKey==KeyRestart)
        return QueryToJson(query);
    else if (lbKey==KeySettime && query.size()>1)
        return QueryToJson(query);
    else if (lbKey==KeyStats)
        return QueryToJson(query);
    else if (lbKey==KeyGetconf)
        return QueryToJson(query);
    else if (lbKey==KeyFboot)
        return FbootToJson();
    else if (lbKey==KeyNofboot)
        return QueryToJson(query);
    else if (lbKey==KeyFsformat)
        return QueryToJson(query);
    else{
        lbDevice->setDeviceError(lbKeyNotfoundErrorStr, lbKeyNotfoundError);
        // lbDevice->disconnectDevice();
    }
    return QJsonObject();
}

QByteArray LBclient::getJsonStr(QVector<QStringList> query)
{
    if (!query.isEmpty()){
        if (lbType.alg==lbcmd){
            QJsonObject jObj;
            for (auto q=query.begin(); q!=query.end(); ++q) {
                if (q==query.begin())
                    jObj.insert(lbKey, getJsonValue(*q, lbKey));
                else if (lbKey!=KeyFsformat && (*q).at(0)!=KeyFsformat) //todo....
                    jObj.insert((*q).at(0), getJsonValue(*q, (*q).at(0)));
            }
            // qDebug()<<"getJsonStr>>"<<jObj;
            QJsonDocument jDoc(jObj);
            return jDoc.toJson(QJsonDocument::Compact);
        }
        else if (lbKey==KeyConf)
            return pyaml->getlbJson();
        else if (lbKey == KeyLoad)
            return lbImage;
        else if (lbKey==KeyOta || lbKey==KeyLog)
            return 0;
    }
    return 0;
}

bool LBclient::islbRespondMore(const QModbusReply *reply)
{
    quint8 tag, len;
    const QModbusDataUnit unit = reply->result();
    tag = unit.value(0);
    len = unit.value(1);
    lberr = unit.value(2);
    QString devmsg = lbDevice->getlbError(reply->rawResult(),len);
    lenCount += len;
    switch (tag) {
    case start:
    case update:
        break;
    case cmds:
        lbResponseSHA = getlbSHA(lbReply->rawResult());
        if (len<=MaxLenUpdate){
            lbResponseBuffer = lbReply->rawResult().data().sliced(3 + lbModbusClient::lbLenSHA, len - lbModbusClient::lbLenSHA - 1);
            if (lbKey==KeyFsformat){
                lbDevice->setDeviceError(lbFsformatCompletedStr, QModbusDevice::NoError);
                lbDevice->setEnablePassTimeOut(false);
            }
            return false;
        }else{
            lbResponseBuffer += lbReply->rawResult().data().remove(0,3 + lbModbusClient::lbLenSHA);
            SendAfterRequest(more);
            return true;
        }
        break;
    case more:
        if (len<MaxLenUpdate){
            lbResponseBuffer += reply->rawResult().data().sliced(3,len-1);
            return false;
        }else{
            lbResponseBuffer += reply->rawResult().data().remove(0,3);
            SendAfterRequest(more);
            return true;
        }
        break;
    case conf:
        SendAfterRequest(confstat);
        return true;
    case confstat:
        emit ExecuteCompletedStr(devmsg,lbDevice->errorString(), lbDevice->error());
        emit ExecuteCompletedJson(lbhost, lbRequestQjo, lbDevice->errorString(), lbDevice->error());
        emit ExecuteCompleted(lbhost, QStringList{devmsg}, lbDevice->errorString(), lbDevice->error());
        if (devmsg == "pending"){
            SendAfterRequest(confstat);
            return true;
        }
        break;
    case ota_begin:
    {
        nw = NowWriteToInt(devmsg);
        if (nw!=-1){
            //percent = QString::number(100.0*(float)nw/(float)otafile->size(),'g',4);
            percent = nwToPercentStr(nw, otafile->size());
            emit ExecuteCompletedStr(nwToFloatStr(nw),lbDevice->errorString(), lbDevice->error());
            // emit ExecuteCompletedJson(lbhost, lbRequestQjo, lbDevice->errorString(), lbDevice->error());
            emit ExecuteCompleted(lbhost, QStringList{nwToFloatStr(nw), percent, lbOtaUnitStr}, lbDevice->errorString(), lbDevice->error());
            SendAfterRequest(ota_write);
            return true;
        }else
            return false;
    }
        break;
    case ota_write:
    {
        if (lberr==lbModbusClient::TimeOutError){
            emit ExecuteCompletedStr(nwToFloatStr(nw),lbOtaWarningStr+QString::number(lbDevice->OtaTimeOutCount), lbDevice->error());
            emit ExecuteCompleted(lbhost, QStringList{nwToFloatStr(nw), percent, lbOtaUnitStr},QString::number(lbDevice->OtaTimeOutCount)+lbOtaWarningStr, lbDevice->error());
            otafile->seek(nw);
            SendAfterRequest(ota_write);
            return true;
        }else{
        nw = NowWriteToInt(devmsg);
        if (nw!=-1){
            //percent = QString::number(100.0*(float)nw/(float)otafile->size(),'g',4);
            percent = nwToPercentStr(nw, otafile->size());
            emit ExecuteCompletedStr(nwToFloatStr(nw),lbDevice->errorString(), lbDevice->error());
            emit ExecuteCompleted(lbhost, QStringList{nwToFloatStr(nw), percent, lbOtaUnitStr}, lbDevice->errorString(), lbDevice->error());
            if (nw >= otafile->size())
                SendAfterRequest(ota_end);
            else{
                if (otafile->pos()!=nw)
                    otafile->seek(nw);
                SendAfterRequest(ota_write);
            }
            return true;
        }else
            return false;
        }
    }
        break;
    case ota_end:
        lbDevice->setDeviceError(lbOtaCompletedStr, QModbusDevice::NoError);
        lbDevice->setEnablePassTimeOut(false);
        break;
    case slot:
        if (lberr==lbModbusClient::TimeOutError && lbType.alg == lbota){
            emit ExecuteCompletedStr(nwToFloatStr(nw),QString::number(lbDevice->OtaTimeOutCount)+lbOtaWarningSlotStr, lbDevice->error());
            emit ExecuteCompleted(lbhost, QStringList{nwToFloatStr(nw), percent, lbOtaUnitStr},QString::number(lbDevice->OtaTimeOutCount)+lbOtaWarningSlotStr, lbDevice->error());
            otafile->seek(nw);
            SendAfterRequest(ota_write);
            return true;
        }
        break;
    case loggrep:
    case logmore:
        if (devmsg.size()==1 && devmsg.at(0)==char(lblogfd))
            return false;
        else if (lberr==lbModbusClient::LogEagain){
            SendAfterRequest(logmore);
            return true;
        }else{
            QString m_logstr = devmsg.removeFirst().removeLast().removeLast().trimmed();
            if (len < MaxLenLog){
                logstr += m_logstr;
                emit ExecuteCompletedStr(logstr,lbDevice->errorString(), lbDevice->error());
                emit ExecuteCompleted(lbhost, QStringList{logstr},lbDevice->errorString(), lbDevice->error());
                if (!logstr.isEmpty())logstr.clear();
            }else{
                logstr += m_logstr;
            }
            lblogfd = reply->rawResult().data().at(3);
            SendAfterRequest(logmore);
            return true;
        }
        break;
    case getplace:{
        lbResponseBuffer = reply->rawResult().data().remove(0,3);
        QDataStream in(lbResponseBuffer);
        in >> lbProg.progn >> lbProg.textsz >> lbProg.datasz >> lbProg.bsssz >>
            lbProg.textOffset >> lbProg.text >> lbProg.data >> lbProg.bss;
        if (len >= 97 && lbResponseBuffer.size() >= 96) {
            lbProg.textSha = lbResponseBuffer.mid(32, 32);
            lbProg.dataSha = lbResponseBuffer.mid(64, 32);
        } else {
            lbProg.textSha.clear();
            lbProg.dataSha.clear();
        }
        emit isGetPlaceFinished(lbProg, lbDevice->errorString(), lbDevice->error());
        return false;
    }
    break;
    case plcprog:
    {
        QString message = QStringLiteral("%1 (status %2)")
                              .arg(lbPlcprogCompletedStr)
                              .arg(lberr);
        if (!devmsg.isEmpty())
            message += QStringLiteral(" ") + devmsg;
        lbDevice->setDeviceError(message, QModbusDevice::NoError);
        return false;
    }
    default:
        break;
    }
    return false;
}

void LBclient::printResponseDiag(const QModbusResponse localMbResponse)
{
    // qDebug()<<lbDevice;
    // qDebug()<<"<<<<<<<<<< "<<i<<" <<<<<<<<<<";
    // qDebug().noquote()<<"localMbResponse.data().toHex() = "<<localMbResponse.data().toHex();
    // qDebug()<<"lbDevice->error()<<lbDevice->errorString() = "<<lbDevice->error()<<lbDevice->errorString();
    //qDebug().noquote()<<"localMbResponse.functionCode() = "<<localMbResponse.functionCode();
    //qDebug().noquote()<<"localMbResponse.exceptionCode() = "<<localMbResponse.exceptionCode();
    //qDebug()<<"localMbResponse.ExceptionByte = "<<localMbResponse.ExceptionByte;
    //qDebug()<<"type = "<<lbReply->type();
    //qDebug()<<"rawResult().isException() = "<<lbReply->rawResult().isException();
    //qDebug()<<"rawResult().isValid() = "<<lbReply->rawResult().isValid();
    QString logMessage = printResponse(localMbResponse, i, debugMask);
    if (logMessage.isEmpty()) return;

    QDebug deb(&logMessage);
    if (lbDevice)
        deb << "lbDevice->error()<<lbDevice->errorString() = " << lbDevice->error() << " " << lbDevice->errorString() << "\n";
    emit lbDebugMessage(logMessage);
}

QString LBclient::printResponse(const QModbusResponse localMbResponse, int index, DebugMaskBit mask)
{
    if (!(mask & (DebugResponseText | DebugResponseHex))) {
        return QString();
    }

    QString logMessage;
    QDebug deb(&logMessage);
    deb.nospace().noquote();

    QByteArray rawData = localMbResponse.data();

    deb << QTime::currentTime().toString("hh:mm:ss.zzz") << " <<<<<<<<<< " << index << " <<<<<<<<<<\n";

    // 1 бит - Текстовый ответ
    if (mask & DebugResponseText) {
        QByteArray textRaw = rawData;
        QString textData = QString::fromUtf8(textRaw.replace('\0', "").replace('\r', ' '));
        deb << index << "     lbResponse is : " << textData << "\n";
    }

    // 2 бит - HEX ответ
    if (mask & DebugResponseHex) {
        QString hexData = rawData.toHex();
        deb << index << " HEX lbResponse is : " << hexData << "\n";
    }
    return logMessage;
}

void LBclient::printRequestDiag(const QModbusRequest localMbRequest)
{
    // qDebug()<<">>>>>>>>> "<<i<<" >>>>>>>>>";
    // qDebug().noquote()<<i<<"     lbRequest is : "<<localMbRequest.data();
    // qDebug().noquote()<<i<<" HEX lbRequest is : "<<localMbRequest.data().toHex();
    //qDebug()<<i<<" sendRawRequest....";
    QString logMessage = printRequest(localMbRequest, i, debugMask);
    if (logMessage.isEmpty()) return;
    emit lbDebugMessage(logMessage);
}

QString LBclient::printRequest(const QModbusRequest localMbRequest, int index, DebugMaskBit mask)
{
    if (!(mask & (DebugResponseText | DebugResponseHex))) {
        return QString();
    }

    QString logMessage;
    QDebug deb(&logMessage);
    deb.nospace().noquote();

    QByteArray rawData = localMbRequest.data();

    deb << QTime::currentTime().toString("hh:mm:ss.zzz") << " >>>>>>>>> " << index << " >>>>>>>>>\n";

    // 1 бит (DebugResponseText) - Текстовое представление запроса
    if (mask & DebugResponseText) {
        QByteArray textRaw = rawData;
        QString textData = QString::fromUtf8(textRaw.replace('\0', "").replace('\r', ' '));
        deb << index << "     lbRequest is : " <<  textData << "\n";
    }

    // 2 бит (DebugResponseHex) - HEX представление запроса
    if (mask & DebugResponseHex) {
        QString hexData = rawData.toHex();
        deb << index << " HEX lbRequest is : " << hexData << "\n";
    }
    return logMessage;
}

void LBclient::printResultsDiag()
{
    //qDebug().noquote()<<"Response  SHA256 is: "<<lbResponseSHA.toHex();
    //qDebug().noquote()<<"Calculate SHA256 is: "<<
    //QCryptographicHash::hash(lbResponseBuffer,QCryptographicHash::Sha256).toHex();
    //qDebug().noquote()<<"byteCount is: "<<byteCount;
    //qDebug().noquote()<<"lenCount is: "<<lenCount;
    // qDebug().noquote()<<lbResponseBuffer;
    //qDebug().noquote()<<lbResponseBuffer.toHex();
    //qDebug()<<"lbDevice->error()<<lbDevice->errorString() = "<<lbDevice->error()<<lbDevice->errorString();
    // qDebug().noquote()<<"printResultsDiag<<"<<lbRequestQjo;

    if (!(debugMask & (DebugResultsDiag | DebugFullStats))) {
        return;
    }

    QString logMessage;
    QDebug deb(&logMessage);
    deb.nospace().noquote();

    // 3 бит (4) - Вывод базовой диагностики JSON
    if (debugMask & DebugResultsDiag) {
        deb << "Results Diag is: " << lbRequestQjo << "\n";
    }

    // 4 бит (8) - Вывод полной низкоуровневой статистики
    if (debugMask & DebugFullStats) {
        deb << "Response  SHA256 is: " << lbResponseSHA.toHex() << "\n"
            << "Calculate SHA256 is: " << QCryptographicHash::hash(lbResponseBuffer, QCryptographicHash::Sha256).toHex() << "\n"
            << "byteCount is: " << byteCount << "\n"
            << "lenCount is: " << lenCount << "\n"
            << "lbResponseBuffer (Hex): " << lbResponseBuffer.toHex() << "\n"
            << "lbDevice->error() << lbDevice->errorString() = " << lbDevice->error() << " " << lbDevice->errorString() << "\n";
    }

    emit lbDebugMessage(logMessage);
}

QStringList LBclient::getResults(const QJsonObject &Qjo)
{
    QStringList qdl;
    if (Qjo.isEmpty()) {
        return qdl;
    }
    // Проверяем граничное условие, которое ничего не делает
    if (queryString.at(0).size() == 1 && queryString.at(0).at(0) == KeyGetconf) {
        return qdl;
    }
    QString lbstr;
    // Лямбда-функция для исключения дублирования логики обработки значений
    auto processValue = [&](const QString &key, const QJsonValue &qjv) {
        if (qjv.isDouble()) {
            QString valStr = QString::number(qjv.toDouble(), 'g', 15);
            qdl.append(valStr);
            lbstr.append(key).append('=').append(valStr).append(' ');
        } else if (qjv.isString()) {
            QString valStr = qjv.toString();
            qdl.append(valStr);
            lbstr.append(key).append('=').append(valStr).append(' ');
        }
    };
    if (queryString.at(0).size() > 1) {
        // Обход по заранее заданному списку ключей
        const QStringList &keysList = queryString.at(0);
        for (int i = 1; i < keysList.size(); ++i) {
            const QString &key = keysList.at(i);
            processValue(key, Qjo.value(key));
        }
    } else {
        // Быстрый обход всех элементов QJsonObject без копирования списка keys()
        for (auto it = Qjo.begin(); it != Qjo.end(); ++it) {
            processValue(it.key(), it.value());
        }
    }
    if (!lbstr.isEmpty()) {
        emit ExecuteCompletedStr(lbstr.trimmed(), lbDevice->errorString(), lbDevice->error());
    }
    return qdl;
}
