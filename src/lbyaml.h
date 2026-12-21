#ifndef LBYAML_H
#define LBYAML_H

#include <QString>
#include <yaml-cpp/yaml.h>
#include <QJsonObject>
#include "lbmbc_global.h"

class LBMBC_EXPORT lbyaml : public QObject
{
    Q_OBJECT
public:
    enum YamlMode{
        file,
        data
    };
    enum outputFormat{
        raw,
        retainY
    };

    explicit lbyaml(const QString filename, YamlMode mode = file, QObject *parent = nullptr);
    QByteArray getlbJson();
    QJsonObject getlbJsonObject();
    static void printlbconf(const QJsonObject &kqbo);
    static QString getlbconf(const QJsonObject &kqbo, outputFormat f = raw,
                             const int maxLevelYamlObject = 2,
                             const YAML::EmitterStyle::value styleYamlArray = YAML::EmitterStyle::Flow);
    static QString MacToIPv6(QString mac);
    QString getlbmac(const QJsonObject &kqbo);
    QString getIPv6fromYaml();
    void setlbhost(QString h);
    QString getlbhost() const;

    // База для относительных путей из progN/file:. Пустая строка —
    // использовать каталог, в котором находится lbmbc.
    void setProgPath(const QString &path);
    QString getProgPath() const;

    // Архитектура по атрибутам module: "esp32s3" или "esp32".
    // Пустая строка и текст ошибки — если определить не удалось.
    QString getArch(QString *error = nullptr) const;

    // Путь к исходнику из progN/file: с учётом setProgPath().
    // Пустая строка и текст ошибки — если progN не найден или задан неверно.
    QString getProg(int num, QString *error = nullptr) const;
    static const QString NoError;
    QString getErr() const;


    QMultiMap<QString, QString> getallhost();
    struct lbvar {
        QList<QStringList> var;
        QList<QStringList> var_out;
        bool multisource = false;
        bool retain = false;
        QString init;
    };
    struct lbvarstat {
        int quantity = 0;
        QStringList mustMultisource;
        QStringList handlingVar;
        QStringList noaddedForte;
    };
    struct lbhost{
        QString mac;
        int line;
    };
    QMultiMap<QString, lbhost> getallhostline();

    lbvarstat getVarStat();

    QMap<QString, lbvar> getLbVarMap() const;
    static QStringList expandVar(const QString &key, bool *point = nullptr);
    static bool isValidMacAddress(const QString &mac);
    void implementLbVarMap(const QMap<QString, lbyaml::lbvar> &updatedMap);
    QString getFormattedYaml(outputFormat f = raw);

    void setConfig(const QString filename, YamlMode mode = file);
    bool getRtuSettings(int &addr, int &baudRate, int &dataBits, int &parity, int &stopBits,
                        const QString &slot = QStringLiteral("slot-1"));
    struct progstr {
        quint32 num = 0;
        bool enable = false;
        QString path = {};
    };

    struct tasks {
        quint32 period = 0;
        quint32 maxrun = 0;
        progstr prg;
    };

    // Ключ — номер задачи taskN; для on_stop используется OnStopTaskKey.
    // Значения — программы, описанные в задаче.
    static constexpr quint32 OnStopTaskKey = 0xFFFFFFFFu;
    QMap<quint32, QList<tasks>> getTasks();

private:
    static YAML::Node JsonToYaml(QJsonObject qjo, int level=0,
                                 const int maxLevelYamlObject = 2,
                                 const YAML::EmitterStyle::value styleYamlArray = YAML::EmitterStyle::Flow);
    QJsonObject YamlToJson(const YAML::Node &fnode, QString host);
    YAML::Node config;
    QString err;
    QString host;
    QString progPath;

    QMap<QString, lbvar> lbVarMap;
    QMultiMap<QString, QString> lbHostMmap;

    QString find(const YAML::Node& node, const QString& qkey);
    void getvar(QMap<QString, lbvar> &lbVarMap, const YAML::Node& node, const QStringList level = QStringList());

    void addlbVar_isMap(const YAML::Node& node, QMap<QString, lbvar> &lbVarMap);
    void addlbVar_isScalar(const YAML::Node& node, QMap<QString, lbvar> &lbVarMap, const QStringList &level, void (*pf)(lbvar&, QStringList), int size = 1);
    void addlbVar_isSequence(const YAML::Node& node, QMap<QString, lbvar> &lbVarMap, const QStringList &level, void (*pf)(lbvar&, QStringList));
    static void addVar(lbvar &lbvar, QStringList level);
    static void addVar_out(lbvar &lbvar, QStringList level);
    static void cleanRetain(QJsonObject &kqbo);
};



#endif // LBYAML_H
