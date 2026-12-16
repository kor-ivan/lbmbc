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
    template <typename T>
    void setlbAddr(const QCommandLineParser &parser, T *lbc)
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
            connect(lbc, &T::lbDebugMessage, this, [](const QString &message){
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

    void printStatstr(const lbyaml::lbvarstat &statstr, lbyaml &yaml);
    void printlbHostMmap(const QMultiMap<QString, QString> &lbHostMmap);
    void printlbVarMap(const QMap<QString, lbyaml::lbvar> &lbVarMap);
    QStringList wrapText(QString text, int width);
    QString formatList(const QList<QStringList> &list);
    bool parseSerialArgs(const QCommandLineParser &parser, QString &portName, int &addr, QStringList &parts, bool missBound = false);
    void handleToolchain(const QCommandLineParser &parser, const QStringList &args);
    void handleBuildUpload(const QCommandLineParser &parser, const QStringList &args, bool upload);
    void handleYamlTest(const QCommandLineParser &parser);
    void finishToolchainProgress();

    template <typename T>
    bool configureSerial(T *client, const QCommandLineParser &parser){
        QString portName;
        int addr = 0;
        QStringList parts;

        if (!parseSerialArgs(parser, portName, addr, parts)) {
            return false;
        }

        switch (parts.size()) {
        case 1: // Указан только addr
            client->setSerialAddr(portName, addr);
            break;
        case 2: // Указаны addr/baudRate
            client->setSerialAddr(portName, addr, parts.at(1).toInt());
            break;
        case 3: // Указаны addr/baudRate/dataBits
            client->setSerialAddr(portName, addr, parts.at(1).toInt(), parts.at(2).toInt());
            break;
        case 4: // Указаны addr/baudRate/dataBits/parity
            client->setSerialAddr(portName, addr, parts.at(1).toInt(), parts.at(2).toInt(), parts.at(3).toInt());
            break;
        default: // Указаны все 5 параметров или более (лишние игнорируются)
            client->setSerialAddr(portName, addr, parts.at(1).toInt(), parts.at(2).toInt(), parts.at(3).toInt(), parts.at(4).toInt());
            break;
        }

        return true;
    }

private slots:
    void printOta(const QString& lbhost, const QStringList& result, const QString& message, const QModbusDevice::Error error);
    void printMessage (const QString& lbstr, const QString& message, const QModbusDevice::Error error);
    void printDisconnect (const QString& lbhost, const QString& message, const QModbusDevice::Error error);
    void printToolchainProgress(qint64 received, qint64 total);
};

#endif // LBCONSOLE_H
