#include "lbyaml.h"
#include "qtyaml.cpp"
#include <QJsonArray>
#include <QJsonDocument>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <iostream>
#include <sstream>
#include <QFile>
#include <cmath>
#include <limits>

const QString lbyaml::NoError = "No error";

namespace {

void setYamlError(QString *error, const QString &message)
{
    if (error)
        *error = message;
}

bool isTaskNode(const QString &key)
{
    return key == QLatin1String("on_stop")
           || key.startsWith(QLatin1String("task"));
}

QString yamlScalar(const YAML::Node &node)
{
    if (!node || !node.IsScalar())
        return QString();
    return QString::fromStdString(node.Scalar()).trimmed();
}

bool parseYamlBool(const YAML::Node &node, bool defaultValue = false)
{
    const QString value = yamlScalar(node).toLower();
    if (value.isEmpty())
        return defaultValue;
    return value == QLatin1String("y")
           || value == QLatin1String("yes")
           || value == QLatin1String("true")
           || value == QLatin1String("1")
           || value == QLatin1String("on")
           || value == QLatin1String("enable")
           || value == QLatin1String("enabled");
}

quint32 parseDurationMs(const YAML::Node &node)
{
    const QString text = yamlScalar(node);
    if (text.isEmpty())
        return 0;

    static const QRegularExpression re(
        QStringLiteral("^([0-9]+(?:[.,][0-9]+)?)\\s*([a-zA-Z\\x{00B5}]*)$"));
    const QRegularExpressionMatch match = re.match(text);
    if (!match.hasMatch())
        return 0;

    QString number = match.captured(1);
    number.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const double value = number.toDouble(&ok);
    if (!ok || value < 0.0)
        return 0;

    const QString unit = match.captured(2).toLower();
    double factor = 1.0;
    if (unit.isEmpty() || unit == QLatin1String("ms"))
        factor = 1.0;
    else if (unit == QLatin1String("us") || unit == QStringLiteral("\u00b5s"))
        factor = 0.001;
    else if (unit == QLatin1String("ns"))
        factor = 0.000001;
    else if (unit == QLatin1String("s") || unit == QLatin1String("sec"))
        factor = 1000.0;
    else if (unit == QLatin1String("m") || unit == QLatin1String("min"))
        factor = 60000.0;
    else
        return 0;

    const double ms = value * factor;
    if (ms <= 0.0)
        return 0;
    const double rounded = std::round(ms);
    const double maxValue = static_cast<double>(std::numeric_limits<quint32>::max());
    if (rounded >= maxValue)
        return std::numeric_limits<quint32>::max();
    return static_cast<quint32>(rounded);
}

bool parseTaskProgKey(const QString &key, quint32 *num)
{
    static const QRegularExpression re(QStringLiteral("^prog([0-9]+)$"));
    const QRegularExpressionMatch match = re.match(key);
    if (!match.hasMatch())
        return false;
    bool ok = false;
    const uint value = match.captured(1).toUInt(&ok);
    if (!ok)
        return false;
    if (num)
        *num = value;
    return true;
}

bool parseTaskNumber(const QString &key, quint32 *num)
{
    if (key == QLatin1String("on_stop")) {
        if (num)
            *num = lbyaml::OnStopTaskKey;
        return true;
    }
    static const QRegularExpression re(QStringLiteral("^task([0-9]+)$"));
    const QRegularExpressionMatch match = re.match(key);
    if (!match.hasMatch())
        return false;
    bool ok = false;
    const uint value = match.captured(1).toUInt(&ok);
    if (!ok)
        return false;
    if (num)
        *num = value;
    return true;
}

QString resolveProgFilePath(const QString &progPath, const QString &file)
{
    if (file.isEmpty())
        return QString();
    const QFileInfo info(file);
    if (info.isAbsolute())
        return QDir::cleanPath(info.absoluteFilePath());

    QString base = progPath;
    if (base.isEmpty())
        base = QCoreApplication::applicationDirPath();
    if (base.isEmpty())
        base = QDir::currentPath();

    return QDir::cleanPath(QDir(base).absoluteFilePath(file));
}

} // namespace

lbyaml::lbyaml(QString filename, YamlMode mode, QObject *parent) :
    QObject(parent)
{
    try {
        switch (mode) {
        case file:{
            QFile file(filename);
            if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                err = "Cannot open file: " + file.errorString();
                qDebug() << err;
                return;
            }
            QByteArray data = file.readAll();
            config = YAML::Load(data.constData());
            break;
        }
        case data:
            config = YAML::Load(filename.toStdString());
            break;
        default:
            break;
        }
        err = NoError;
    } catch(const YAML::Exception& e) {
        err = e.what();
        qDebug() << "Error parsing YAML: " << err;
    }
}

QByteArray lbyaml::getlbJson()
{
    QJsonDocument doc(YamlToJson(config, host));
    return doc.toJson(QJsonDocument::Compact);
}

QJsonObject lbyaml::getlbJsonObject()
{
    QJsonDocument doc(YamlToJson(config, host));
    return doc.object();
}

void lbyaml::printlbconf(const QJsonObject &kqbo)
{
    std::cout<<JsonToYaml(kqbo)<<std::endl;
}

QString lbyaml::getlbconf(const QJsonObject &kqbo, outputFormat f,
                          const int maxLevelYamlObject,
                          const YAML::EmitterStyle::value styleYamlArray)
{
    QJsonObject mutableKqbo = kqbo;
    if (f == retainY)
        cleanRetain(mutableKqbo);
    std::stringstream ss;
    ss << JsonToYaml(mutableKqbo, 0, maxLevelYamlObject, styleYamlArray);
    return QString::fromStdString(ss.str());
}

QJsonObject lbyaml::YamlToJson(const YAML::Node &fnode, QString host)
{
    YAML::Node node(fnode[host]);
    QJsonObject qjo;
    for (YAML::const_iterator yi = node.begin(); yi!=node.end(); ++yi){
        QString key = QString::fromStdString(yi->first.Scalar());
        if (key == "slot-1")
            qjo.insert("hostname", host);
        int i = 0;
        QJsonArray qja;
        switch (node[key].Type()) {
        case YAML::NodeType::Scalar:
            qjo.insert(key, QString::fromStdString(node[key].Scalar()));
            break;
        case YAML::NodeType::Sequence:
            for (YAML::const_iterator yii = node[key].begin(); yii!=node[key].end(); ++yii){
                qja.append(QString::fromStdString(node[key][i].Scalar()));
                ++i;
            }
            qjo.insert(key, qja);
            break;
        case YAML::NodeType::Map:
            qjo.insert(key, YamlToJson(node, key));
            break;
        default:
            break;
        }
    }
    return qjo;
}

void lbyaml::setConfig(const QString filename, YamlMode mode)
{
    try {
        switch (mode) {
        case file:
            config = YAML::LoadFile(filename.toStdString());
            break;
        case data:
            config = YAML::Load(filename.toStdString());
            break;
        default:
            break;
        }
        err = NoError;
    } catch(const YAML::ParserException& e) {
        err = e.what();
        qDebug() << "Error parsing YAML: " << err;
    }
}

bool lbyaml::getRtuSettings(int &addr, int &baudRate, int &dataBits, int &parity, int &stopBits, const QString &slot)
{
    if (host.isEmpty() || slot.isEmpty() || !config || !config[host] || !config[host].IsMap()) {
        return false;
    }

    const YAML::Node slotNode = config[host][slot.toStdString()];
    if (!slotNode || !slotNode.IsMap()) {
        return false;
    }

    const YAML::Node modbusNode = slotNode["modbus_server"];
    if (!modbusNode || !modbusNode.IsMap() ||
        !modbusNode["rtu_addr"] || !modbusNode["rtu_addr"].IsScalar()) {
        return false;
    }

    const YAML::Node rs485Node = slotNode["rs485"];
    if (!rs485Node || !rs485Node.IsMap()) {
        return false;
    }

    if (!rs485Node["speed"] || !rs485Node["speed"].IsScalar() ||
        !rs485Node["bits"] || !rs485Node["bits"].IsScalar() ||
        !rs485Node["parity"] || !rs485Node["parity"].IsScalar() ||
        !rs485Node["stop_bits"] || !rs485Node["stop_bits"].IsScalar()) {
        return false;
    }

    bool okAddr = false;
    int parsedAddr = QString::fromStdString(modbusNode["rtu_addr"].Scalar()).toInt(&okAddr);

    bool okSpeed = false;
    int parsedBaud = QString::fromStdString(rs485Node["speed"].Scalar()).toInt(&okSpeed);

    bool okBits = false;
    int parsedBits = QString::fromStdString(rs485Node["bits"].Scalar()).toInt(&okBits);

    bool okStop = false;
    int parsedStop = QString::fromStdString(rs485Node["stop_bits"].Scalar()).toInt(&okStop);

    int parsedParity = -1;
    const QString p = QString::fromStdString(rs485Node["parity"].Scalar()).trimmed();
    if (p.compare("n", Qt::CaseInsensitive) == 0 || p.compare("none", Qt::CaseInsensitive) == 0) {
        parsedParity = 0; // QSerialPort::NoParity
    } else if (p.compare("e", Qt::CaseInsensitive) == 0 || p.compare("even", Qt::CaseInsensitive) == 0) {
        parsedParity = 2; // QSerialPort::EvenParity
    } else if (p.compare("o", Qt::CaseInsensitive) == 0 || p.compare("odd", Qt::CaseInsensitive) == 0) {
        parsedParity = 3; // QSerialPort::OddParity
    }

    if (!okAddr || !okSpeed || !okBits || !okStop || parsedParity == -1) {
        return false;
    }

    addr = parsedAddr;
    baudRate = parsedBaud;
    dataBits = parsedBits;
    parity = parsedParity;
    stopBits = parsedStop;
    return true;
}

QString lbyaml::getlbhost() const
{
    return host;
}

QMap<QString, lbyaml::lbvar> lbyaml::getLbVarMap() const
{
    return lbVarMap;
}

QString lbyaml::find(const YAML::Node &node, const QString &qkey)
{
    if (!node.IsDefined()) return QString();
    if (node.IsMap()) {
        std::string key = qkey.toStdString();
        if (node[key]) {
            if (node[key].IsScalar()) {
                return node[key].as<QString>();
            }
        }
        for (auto it = node.begin(); it != node.end(); ++it) {
            QString result = find(it->second, qkey);
            if (!result.isEmpty()) return result;
        }
    }
    return QString();
}

void lbyaml::getvar(QMap<QString, lbvar> &lbVarMap, const YAML::Node &node, const QStringList level)
{
    if (node.IsDefined() && node.IsMap()){
        foreach (auto i, node) {
            // if var:
            if (i.first.Scalar() == "var" && i.second.IsMap())
                addlbVar_isMap(i.second, lbVarMap);
            // if not var:
            else if (i.second.IsScalar()){
                if (node["type"]){
                    QString var_type = QString::fromStdString(node["type"].Scalar());
                    if (var_type.compare("dword", Qt::CaseInsensitive) == 0 ||
                        var_type.compare("real", Qt::CaseInsensitive) == 0 ||
                        var_type.compare("dint", Qt::CaseInsensitive) == 0 ||
                        var_type.compare("udint", Qt::CaseInsensitive) == 0){
                        if (i.first.Scalar() == "var")
                            addlbVar_isScalar(i.second, lbVarMap, level, addVar, 2);
                        if (i.first.Scalar() == "var_out")
                            addlbVar_isScalar(i.second, lbVarMap, level, addVar_out, 2);
                    }else if (var_type.compare("lword", Qt::CaseInsensitive) == 0 ||
                               var_type.compare("lint", Qt::CaseInsensitive) == 0 ||
                               var_type.compare("ulint", Qt::CaseInsensitive) == 0 ||
                               var_type.compare("lreal", Qt::CaseInsensitive) == 0){
                        if (i.first.Scalar() == "var")
                            addlbVar_isScalar(i.second, lbVarMap, level, addVar, 4);
                        if (i.first.Scalar() == "var_out")
                            addlbVar_isScalar(i.second, lbVarMap, level, addVar_out, 4);
                    }
                }else{
                    if (i.first.Scalar() == "var")
                        addlbVar_isScalar(i.second, lbVarMap, level, addVar);
                    if (i.first.Scalar() == "var_out")
                        addlbVar_isScalar(i.second, lbVarMap, level, addVar_out);
                }
            }
            else if (i.second.IsSequence()){
                if (i.first.Scalar() == "var")
                    addlbVar_isSequence(i.second, lbVarMap, level, addVar);
                if (i.first.Scalar() == "var_out")
                    addlbVar_isSequence(i.second, lbVarMap, level, addVar_out);
            }
            else{
                QStringList qsl = level;
                getvar(lbVarMap, i.second, qsl << QString::fromStdString(i.first.Scalar()));
            }
        }
    }
}

QStringList lbyaml::expandVar(const QString &key, bool *point)
{
    QStringList result;

    // 1. ДИАПАЗОН:
    // ([\w_]+?(?:\.[\a-zA-Z_]+)*?) - ПРЕФИКС: добавили ленивость +?
    // (\d+) - СТАРТ: заберет ВСЕ цифры перед ".."
    // \.\. - разделитель
    // (\d+)$ - КОНЕЦ
    static const QRegularExpression rangeRe(R"(^([\w_]+?(?:\.[\a-zA-Z_]+)*?)(\d+)\.\.(\d+)$)");


    // 2. Ищем "вариант с точкой": буквы + число + одиночная точка
    // [^.] перед точкой гарантирует, что мы не попали на вторую точку из ".."
    // static const QRegularExpression dotRe(R"(^([a-zA-Z]+)(\d+)\.[^.])");
    static const QRegularExpression dotRe(R"(^([\w_]+?)(\d+)\.)");

    // 1. Проверяем на диапазон di0..15
    QRegularExpressionMatch rangeMatch = rangeRe.match(key);
    if (rangeMatch.hasMatch()) {
        QString prefix = rangeMatch.captured(1);
        int start = rangeMatch.captured(2).toInt();
        int end = rangeMatch.captured(3).toInt();

        for (int i = start; i <= end; ++i) {
            result.append(prefix + QString::number(i));
        }

        if (point) *point = false;
        return result;
    }

    // 2. Проверяем на наличие точки mw0.0..15
    QRegularExpressionMatch dotMatch = dotRe.match(key);
    if (dotMatch.hasMatch()) {
        // Забираем только префикс и первое число (mw + 0)
        result.append(dotMatch.captured(1) + dotMatch.captured(2));
        if (point) *point = true;
        return result;
    }

    // 3. Если ничего не подошло, возвращаем как есть
    result.append(key);
    if (point) *point = false;
    return result;
}

bool lbyaml::isValidMacAddress(const QString &mac)
{
    // Регулярное выражение:
    // ^([0-9A-Fa-f]{2}[:-]){5}([0-9A-Fa-f]{2})$  -> Формат AA:BB:CC:DD:EE:FF или AA-BB...
    // |                                          -> ИЛИ
    // ^([0-9A-Fa-f]{12})$                        -> Формат AABBCCDDEEFF
    static const QRegularExpression macRegex(
        "^(([0-9A-Fa-f]{2}[:]){5}([0-9A-Fa-f]{2})|([0-9A-Fa-f]{12}))$"
        );

    return macRegex.match(mac).hasMatch();
}

void lbyaml::implementLbVarMap(const QMap<QString, lbvar> &updatedMap)
{
    if (!config || !config[host])
        err = "Host node is missing or configuration is empty";

    YAML::Node hostNode = config[host];

    for (auto it = updatedMap.begin(); it != updatedMap.end(); ++it) {
        std::string varName = it.key().toStdString();
        const lbyaml::lbvar &updatedVar = it.value();

        // Проверяем, должна ли переменная вообще существовать в YAML
        bool hasAnyOptions = updatedVar.multisource || updatedVar.retain || !updatedVar.init.isEmpty();

        if (hasAnyOptions) {
            // Если секции "var" нет на хосте, создаем её как карту (Map)
            if (!hostNode["var"]) {
                hostNode["var"] = YAML::Node(YAML::NodeType::Map);
            }

            // Получаем узел переменной (если её не было, yaml-cpp создаст её автоматически)
            YAML::Node varNode = hostNode["var"][varName];

            // 1. Записываем или удаляем Multisource
            if (updatedVar.multisource) {
                varNode["multisource"] = "y";
            } else if (varNode["multisource"]) {
                varNode.remove("multisource");
            }

            // 2. Записываем или удаляем Retain
            if (updatedVar.retain) {
                varNode["retain"] = "y";
            } else if (varNode["retain"]) {
                varNode.remove("retain");
            }

            // 3. Init обязателен для любой переменной, присутствующей в секции "var".
            // Если значение уже существует или задано пользователем — сохраняем его.
            // Если Init отсутствует, автоматически добавляем безопасное значение по умолчанию 0.
            // Существующий Init никогда автоматически не перезаписываем нулём.
            if (!updatedVar.init.isEmpty()) {
                varNode["init"] = updatedVar.init.toStdString();
            } else if (!varNode["init"]) {
                varNode["init"] = "0";
            }

        } else {
            // Если у переменной нет ни одного параметра — удаляем её из секции "var"
            if (hostNode["var"] && hostNode["var"][varName]) {
                hostNode["var"].remove(varName);
            }
        }
    }

    // Защита от пустой секции: если после удаления переменных секция "var" опустела,
    // полностью стираем её, чтобы в YAML не оставалось висящего пустого ключа "var:"
    if (hostNode["var"] && hostNode["var"].size() == 0) {
        hostNode.remove("var");
    }
}

QString lbyaml::getFormattedYaml(outputFormat f)
{
    QJsonObject currentJson = YamlToJson(config, host);
    return lbyaml::getlbconf(currentJson, f);
}

void lbyaml::addlbVar_isMap(const YAML::Node &node, QMap<QString, lbvar> &lbVarMap)
{
    QStringList keylist;
    foreach (auto j, node) {
        keylist = expandVar(QString::fromStdString(j.first.Scalar()));
        foreach (auto key, keylist) {
            lbvar varstr;
            if (lbVarMap.contains(key))
                varstr = lbVarMap.value(key);
            if (j.second.IsMap()){
                foreach (auto k, j.second) {
                    if (k.first.Scalar() == "multisource" && k.second.Scalar() == "y")
                        varstr.multisource = true;
                    if (k.first.Scalar() == "retain" && k.second.Scalar() == "y")
                        varstr.retain = true;
                    if (k.first.Scalar() == "init" && k.second.IsScalar())
                        varstr.init = k.second.as<QString>();
                }
            }
            lbVarMap.insert(key, varstr);
        }
    }
}


void lbyaml::addlbVar_isScalar(const YAML::Node& node, QMap<QString, lbvar> &lbVarMap, const QStringList &level, void (*pf)(lbvar&, QStringList), int size)
{
    bool point = false;
    QStringList keylist = expandVar(QString::fromStdString(node.Scalar()), &point);
    QStringList levellist;
    if (!point){
        if (size == 2){
            QStringList inll = expandVar(level.last());
            for (int i = 0; i < inll.size(); i += 2) {
                levellist << inll[i] + ".." + inll[i + 1];
            }
        }else if (size == 4){
            QStringList inll = expandVar(level.last());
            for (int i = 0; i < inll.size(); i += 4) {
                levellist << inll[i] + ".." + inll[i + 3];
            }
        }
        else
            levellist = expandVar(level.last());
    }
    else
        levellist << level.last();
    if (keylist.size()==levellist.size()){
        QString key;
        QStringList l = level;
        for (int k = 0; k < keylist.size(); ++k) {
            lbvar varstr;
            key = keylist.at(k);
            if (lbVarMap.contains(key))
                varstr = lbVarMap.value(key);
            l.last() = levellist.at(k);
            pf(varstr, l);
            lbVarMap.insert(key, varstr);
        }
    }else{
        // qDebug()<<"%err%"<<keylist<<levellist;
        err = QString::fromStdString(node.Scalar()) + " " + level.last() + " the left and right ranges are not equal";
    }
}

void lbyaml::addlbVar_isSequence(const YAML::Node &node, QMap<QString, lbvar> &lbVarMap, const QStringList &level, void (*pf)(lbvar &, QStringList))
{

    foreach (auto j, node){
        if (j.IsScalar()){
            QStringList keylist = expandVar(QString::fromStdString(j.Scalar()));
            foreach (auto key, keylist) {
                lbvar varstr;
                if (lbVarMap.contains(key))
                    varstr = lbVarMap.value(key);
                pf(varstr, level);
                lbVarMap.insert(key, varstr);
            }
        }
    }
}

void lbyaml::addVar(lbvar &lbvar, QStringList level)
{
    lbvar.var.append(level);
}

void lbyaml::addVar_out(lbvar &lbvar, QStringList level)
{
    lbvar.var_out.append(level);
}

void lbyaml::cleanRetain(QJsonObject &kqbo)
{
    auto ikqbo = kqbo.find("var");
    if (ikqbo != kqbo.end() && ikqbo.value().isObject()) {
        QJsonObject varObj = ikqbo.value().toObject();
        bool modified = false;

        for (auto it = varObj.begin(); it != varObj.end(); ++it) {
            if (it.value().isObject()) {
                QJsonObject subObj = it.value().toObject();
                auto retainIt = subObj.find("retain");
                if (retainIt != subObj.end() && retainIt.value().isArray()) {
                    QJsonArray retainArray = retainIt.value().toArray();
                    if (retainArray.size() == 1) {
                        subObj["retain"] = "y";
                        *it = subObj;
                        modified = true;
                    }
                }
            }
        }
        if (modified) {
            kqbo["var"] = varObj;
        }
    }
}


QString lbyaml::getErr() const
{
    return err;
}



QMultiMap<QString, QString> lbyaml::getallhost()
{
    lbHostMmap.clear();
    QString h;
    foreach (auto i, config) {
        h = QString::fromStdString(i.first.Scalar());
        lbHostMmap.insert(h, find(i.second, "macaddr"));
    }
    return lbHostMmap;
}

QMultiMap<QString, lbyaml::lbhost> lbyaml::getallhostline()
{
    QMultiMap<QString, lbhost> mmap;
    lbhost inf;
    QString h;
    foreach (auto i, config) {
        h = QString::fromStdString(i.first.Scalar());
        inf.mac = find(i.second, "macaddr");
        lbHostMmap.insert(h, inf.mac);
        YAML::Mark mark = i.first.Mark();
        inf.line = mark.line;
        mmap.insert(h, inf);
    }
    return mmap;
}

lbyaml::lbvarstat lbyaml::getVarStat()
{
    if (!lbVarMap.isEmpty())
        lbVarMap.clear();
    getvar(lbVarMap, config[host]);
    lbvarstat statstr;
    statstr.quantity = lbVarMap.size();
    for (auto it = lbVarMap.begin(); it != lbVarMap.end(); ++it) {
        if (it.value().var.size()>1 && it.value().multisource == false)
            statstr.mustMultisource<<it.key();
        if (it.value().var.size() == 0 || it.value().var_out.size() == 0)
            statstr.handlingVar<<it.key();
        if (!it.value().var.contains(QStringList() << "forte") && !it.value().var_out.contains(QStringList() << "forte"))
            statstr.noaddedForte<<it.key();
    }

    return statstr;
}

YAML::Node lbyaml::JsonToYaml(QJsonObject qjo, int level,
                              const int maxLevelYamlObject,
                              const YAML::EmitterStyle::value styleYamlArray)
{
    YAML::Node lbconf;
    ++level;
    if (qjo.find("hostname")!=qjo.end()){
        QString host = qjo.find("hostname")->toString();
        //qDebug()<<host;
        qjo.remove("hostname");
        lbconf[host] = JsonToYaml(qjo, level, maxLevelYamlObject, styleYamlArray);
        return lbconf;
    }
    QStringList keys = qjo.keys();
    for (QStringList::Iterator sli = keys.begin();sli!=keys.end();++sli){
        if (qjo[*sli].isObject()){
            lbconf[*sli] = JsonToYaml(qjo[*sli].toObject(), level, maxLevelYamlObject, styleYamlArray);
            if (level>maxLevelYamlObject)
                lbconf[*sli].SetStyle(YAML::EmitterStyle::Flow);
        }
        if (qjo[*sli].isString()){
            lbconf[*sli] = qjo[*sli].toString();
        }
        if (qjo[*sli].isArray()){
            for (qsizetype i=0; i<qjo[*sli].toArray().size();++i){
                if (qjo[*sli].toArray().at(i).type() == QJsonValue::String)
                    lbconf[*sli].push_back(qjo[*sli].toArray().at(i).toString());
                if (qjo[*sli].toArray().at(i).type() == QJsonValue::Double)
                    lbconf[*sli].push_back(QString::number(qjo[*sli].toArray().at(i).toDouble()));
            }
            lbconf[*sli].SetStyle(styleYamlArray);
        }
    }
    return lbconf;
}

QString lbyaml::MacToIPv6(QString mac)
{
    if (!isValidMacAddress(mac)){
        qDebug()<<"MAC address is not valid";
        return QString();
    }
    QList<QString> qmac;
    // todo check for format MAC
    mac.remove(":");
    for (int i=0;i<6;++i){
        qmac.append(mac.sliced(i*2,2));
    }
    qmac.insert(3,"ff");
    qmac.insert(4,"fe");
    bool *ok = nullptr;
    // QString t = qmac.at(0);
    // int a = qmac.at(0).toInt(ok, 16) ^ 0x2;
    // qDebug()<<a;
    // qmac[0] = QString::number(qmac.at(0).toInt(ok, 16) ^ 0x2, 16);
    qmac[0] = QString::number(qmac.at(0).toInt(ok, 16) ^ 0x2, 16);
    QStringList ipv6("fe80:");
    for (int i=0; i<4;++i){
        ipv6.append(qmac.at(2*i)+qmac.at(2*i+1));
    }
    return ipv6.join(":");
}

QString lbyaml::getlbmac(const QJsonObject &kqbo)
{
    const auto slotIt = kqbo.constFind("slot-1");
    if (slotIt != kqbo.constEnd()) {
        const QJsonObject slotObj = slotIt.value().toObject();
        const auto macIt = slotObj.constFind("macaddr");
        if (macIt != slotObj.constEnd())
            return macIt.value().toString();
    }
    return "empty";
}

QString lbyaml::getIPv6fromYaml()
{
    return MacToIPv6(getlbmac(YamlToJson(config, host)));
}

void lbyaml::setProgPath(const QString &path)
{
    progPath = path;
}

QString lbyaml::getProgPath() const
{
    return progPath;
}

QString lbyaml::getArch(QString *error) const
{
    if (err != NoError) {
        setYamlError(error, err);
        return QString();
    }
    if (host.isEmpty()) {
        setYamlError(error, QStringLiteral("host is not set"));
        return QString();
    }

    const YAML::Node plc = config[host.toStdString()];
    if (!plc || !plc.IsMap()) {
        setYamlError(error, QStringLiteral("host not found: %1").arg(host));
        return QString();
    }

    bool esp32s3 = false;
    bool esp32 = false;
    try {
        for (const auto &entry : plc) {
            if (!entry.second.IsMap())
                continue;
            const QString module = yamlScalar(entry.second["module"]);
            if (module.startsWith(QLatin1String("LB340"), Qt::CaseInsensitive))
                esp32 = true;
            else if (module.startsWith(QLatin1String("LB241"), Qt::CaseInsensitive)
                     || module.startsWith(QLatin1String("bcbase"), Qt::CaseInsensitive))
                esp32s3 = true;
        }
    } catch (const YAML::Exception &e) {
        setYamlError(error, QString::fromUtf8(e.what()));
        return QString();
    }

    if (esp32s3 && esp32) {
        setYamlError(error, QStringLiteral("inconsistent CPU architectures in module attributes"));
        return QString();
    }
    if (esp32s3)
        return QStringLiteral("esp32s3");
    if (esp32)
        return QStringLiteral("esp32");

    setYamlError(error, QStringLiteral("cannot determine CPU architecture from module attributes"));
    return QString();
}

QString lbyaml::getProg(int num, QString *error) const
{
    if (err != NoError) {
        setYamlError(error, err);
        return QString();
    }
    if (host.isEmpty()) {
        setYamlError(error, QStringLiteral("host is not set"));
        return QString();
    }
    if (num < 0) {
        setYamlError(error, QStringLiteral("invalid program number: %1").arg(num));
        return QString();
    }

    const YAML::Node plc = config[host.toStdString()];
    if (!plc || !plc.IsMap()) {
        setYamlError(error, QStringLiteral("host not found: %1").arg(host));
        return QString();
    }

    const QString progKey = QStringLiteral("prog%1").arg(num);
    QString file;
    bool found = false;
    try {
        for (const auto &entry : plc) {
            if (!entry.first.IsScalar() || !entry.second.IsMap())
                continue;
            const QString key = QString::fromStdString(entry.first.Scalar());
            if (!isTaskNode(key))
                continue;

            const YAML::Node prog = entry.second[progKey.toStdString()];
            if (!prog || !prog.IsMap())
                continue;

            found = true;
            const QString candidate = yamlScalar(prog["file"]);
            if (candidate.isEmpty()) {
                setYamlError(error,
                             QStringLiteral("%1: missing file attribute").arg(progKey));
                return QString();
            }
            if (!file.isEmpty() && file != candidate) {
                setYamlError(error,
                             QStringLiteral("%1: conflicting definitions").arg(progKey));
                return QString();
            }
            file = candidate;
        }
    } catch (const YAML::Exception &e) {
        setYamlError(error, QString::fromUtf8(e.what()));
        return QString();
    }

    if (!found) {
        setYamlError(error, QStringLiteral("%1: not found").arg(progKey));
        return QString();
    }

    return resolveProgFilePath(progPath, file);
}

QMap<quint32, QList<lbyaml::tasks>> lbyaml::getTasks()
{
    QMap<quint32, QList<tasks>> result;
    if (err != NoError) {
        qDebug().noquote() << QStringLiteral("getTasks: %1").arg(err);
        return result;
    }
    if (host.isEmpty()) {
        qDebug().noquote() << QStringLiteral("getTasks: host is not set");
        return result;
    }

    try {
        const YAML::Node plc = config[host.toStdString()];
        if (!plc || !plc.IsMap()) {
            qDebug().noquote() << QStringLiteral("getTasks: host not found: %1").arg(host);
            return result;
        }

        for (const auto &entry : plc) {
            if (!entry.first.IsScalar() || !entry.second.IsMap())
                continue;
            const QString taskKey = QString::fromStdString(entry.first.Scalar()).trimmed();
            quint32 taskNum = 0;
            if (!parseTaskNumber(taskKey, &taskNum))
                continue;

            const YAML::Node task = entry.second;
            const quint32 period = parseDurationMs(task["period"]);
            const quint32 maxrun = parseDurationMs(task["maxrun"]);

            for (const auto &progEntry : task) {
                if (!progEntry.first.IsScalar() || !progEntry.second.IsMap())
                    continue;
                const QString progKey = QString::fromStdString(progEntry.first.Scalar()).trimmed();
                quint32 progNum = 0;
                if (!parseTaskProgKey(progKey, &progNum))
                    continue;

                const YAML::Node prog = progEntry.second;
                tasks info;
                info.period = period;
                info.maxrun = maxrun;
                info.prg.num = progNum;
                info.prg.enable = parseYamlBool(prog["enable"], false);
                info.prg.path = resolveProgFilePath(progPath, yamlScalar(prog["file"]));
                result[taskNum].append(info);
            }
        }
    } catch (const YAML::Exception &e) {
        qDebug().noquote() << QStringLiteral("getTasks: %1")
                                  .arg(QString::fromUtf8(e.what()));
        return {};
    }

    return result;
}

void lbyaml::setlbhost(QString h)
{
    host = h;
}
