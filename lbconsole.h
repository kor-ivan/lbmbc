#ifndef LBCONSOLE_H
#define LBCONSOLE_H

#include <QObject>
#include <QCoreApplication>
#include <QDebug>
// #include <QModbusDevice>
#include <QCommandLineParser>
#include "lbclient.h"
#include "lbmbc_global.h"

class LBMBC_EXPORT lbconsole : public QObject
{
    Q_OBJECT
public:
    explicit lbconsole(QCoreApplication *a = nullptr);
    virtual ~lbconsole();
    void implement();

signals:
    void lbQuit();

private:
    const QString DefaultHost = "127.0.0.1:502";
    const QString DefaultTimeout = "1";
    const QString DefaultFunction = "3";
    const QString DefaultMBaddr = "1";
    const QString DefaultReg = "0";
    const QString DefaultQuantity = "10";
    //const QString DefaultlbhostOption = "";
    const QString DefaultYamlConf = "conf.yml";
    const QString DefaultInterface = "0";
    const QString DefaultFileName = "";
    const QString DefaultBaund = "9600";
    const int DefaultBeginerRtuAddr = 1;

    QCoreApplication* app = nullptr;

    int prc_old;
    int exitCode = 0;
    bool toolchainProgressShown = false;
    // void stop();

    struct SerialConfig {
        QString portName;
        int addr = 0;
        int baudRate = 9600;
        int dataBits = 8;
        int parity = 0;
        int stopBits = 1;
    };

    void setlbAddr(const QCommandLineParser &parser, LBclient *lbc);
    bool parseSerialConfig(const QCommandLineParser &parser, SerialConfig &config);
    void printStatstr(const lbyaml::lbvarstat &statstr, lbyaml &yaml);
    void printlbHostMmap(const QMultiMap<QString, QString> &lbHostMmap);
    void printlbVarMap(const QMap<QString, lbyaml::lbvar> &lbVarMap);
    void printTasks(const QMap<quint32, QList<lbyaml::tasks>> &tasks, const QString &host);
    QStringList wrapText(QString text, int width);
    QString formatList(const QList<QStringList> &list);
    bool parseSerialArgs(const QCommandLineParser &parser, QString &portName, int &addr, QStringList &parts, bool missBound = false);
    void handleToolchain(const QCommandLineParser &parser, const QStringList &args);
    void handleBuildUpload(const QCommandLineParser &parser, const QStringList &args, bool upload);
    void handleUploadAll(const QCommandLineParser &parser, const QStringList &args);
    void handleYamlTest(const QCommandLineParser &parser);
    void finishToolchainProgress();

private slots:
    void printOta(const QString& lbhost, const QStringList& result, const QString& message, const QModbusDevice::Error error);
    void printMessage (const QString& lbstr, const QString& message, const QModbusDevice::Error error);
    void printDisconnect (const QString& lbhost, const QString& message, const QModbusDevice::Error error);
    void printToolchainProgress(qint64 received, qint64 total);
};

#endif // LBCONSOLE_H
