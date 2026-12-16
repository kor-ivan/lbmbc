#ifndef LBUPLOAD_H
#define LBUPLOAD_H

#include <QObject>
#include <QString>

#include "lbclient.h"
#include "lbbuild.h"
#include "lbmbc_global.h"

class lbyaml;

class LBMBC_EXPORT lbupload : public QObject
{
    Q_OBJECT
public:
    enum class Mode {
        Build,
        Upload
    };

    struct request {
        QString sourceFile;      // необязательный; пустой — берём progN/file из YAML
        QString arch;            // необязательный; пустой — из YAML или esp32s3
        QString toolchainDir;
        QString buildDir;
        bool    keepBuildDir = false;
        bool    compileOnly = false;
        QString prog;            // номер программы (текст из --prog), пустой — 0
        QString yamlFile;        // путь к conf.yml
        QString yamlHost;        // имя PLC в YAML
        QString progPath;        // база для относительных путей progN/file
    };

    explicit lbupload(QObject *parent = nullptr);
    ~lbupload() override;

    // Параметры соединения (совместимы с LBclient, чтобы console мог
    // передавать их одинаково для любых клиентов).
    bool setTCPaddr(const QString addr, const int port, const QString iface = QString());
    bool setSerialAddr(const QString &portName, const int addr, int baudRate = 9600,
                       int dataBits = 8, int parity = false, int stopBits = 1);
    void setlbHost(const QString host, const QString filename, const QString iface = QString());
    void setDebugMask(int mask);

    // База для относительных путей из progN/file (совместимость со старыми
    // конфигурациями).
    void setProgPath(const QString &path);

    void run(Mode mode, const lbupload::request &req);

signals:
    void outputLine(const QString &line);
    void lbDebugMessage(const QString &message);
    void finished(int code);

private slots:
    void onBuilderOutput(const QString &line);
    void onStageChanged(lbbuild::Stage stage);
    void onPrepareFinished(bool ok, const QString &error);
    void onProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error);
    void onLinkFinished(bool ok, const lbbuild::image &img, const QString &error);
    void onGetPlaceFinished(const LBclient::program &prg, const QString &message,
                            const QModbusDevice::Error error);
    void onExecuteFinished(const QString &message, const QModbusDevice::Error error);
    void onClientDisconnect(const QString &lbhost, const QString &message,
                            const QModbusDevice::Error error);
    void finishPendingDisconnect();

private:
    bool resolveRequest(const request &req, lbbuild::request *out, QString *error);
    void createClient();
    void applyClientConfig();
    void finish(int code, const QString &message = QString());
    void emitLine(const QString &line);

    Mode m_mode = Mode::Build;
    lbbuild *m_builder = nullptr;
    LBclient *m_client = nullptr;
    lbyaml *m_yaml = nullptr;

    QString m_progPath;
    quint32 m_prog = 0;
    bool m_compileOnly = false;
    bool m_showBuildDir = false;
    bool m_done = false;

    // Конфигурация LBclient, заданная из console.
    bool m_hasDebug = false;
    int m_debugMask = 0;
    bool m_hasHost = false;
    QString m_host;
    QString m_yamlFile;
    QString m_hostIface;
    bool m_hasTcp = false;
    QString m_tcpAddr;
    int m_tcpPort = 502;
    QString m_tcpIface;
    bool m_hasSerial = false;
    QString m_serialPort;
    int m_serialAddr = 0;
    int m_serialBaud = 9600;
    int m_serialDataBits = 8;
    int m_serialParity = 0;
    int m_serialStopBits = 1;

    lbbuild::Stage m_lastStage = lbbuild::Stage::Idle;

    // Состояние загрузки.
    lbbuild::sizes m_sizes;
    quint32 m_textExtra = 0;
    LBclient::program m_prg;
    bool m_disconnectPending = false;
    QString m_disconnectMessage;
    QModbusDevice::Error m_disconnectError = QModbusDevice::NoError;
};

#endif // LBUPLOAD_H
