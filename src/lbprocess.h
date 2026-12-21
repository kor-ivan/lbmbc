#ifndef LBPROCESS_H
#define LBPROCESS_H

#include <QObject>
#include "lbclient.h"
#include "lbmbc_global.h"

class LBMBC_EXPORT lbprocess : public QObject
{
    Q_OBJECT
public:
    enum processMode {
        scan,
        autoota,
        restartall
    };
    enum Strategy{
        onlyXZ,
        onlyBin,
        firstXZ,
        firstBin
    };

    explicit lbprocess(QObject *parent = nullptr, Strategy strat = onlyXZ);
    void run(processMode m = scan, const QStringList var = {});
    LBclient *getLBclient() const { return plbc; }
    struct scaninfo{
        QString devtype = "unknown";
        QString mac = "unknown";
        QString version = "unknown";
        QStringList data;
        bool master = false;
    };

    enum stage {
        setBustab,
        logBustab,
        getSysvar,
        ota,
        reboot
    };

    friend LBMBC_EXPORT QDebug operator<<(QDebug out, const lbprocess::scaninfo& inf);

    void setOtaPath(const QString &newOtaPath);

    void setNumOfVarRetries(int newNumOfVarRetries);

    void setPreOtaSlot(const QStringList &otaslots);

signals:
    void outOta(const QString& lbhost, const QStringList& result, const QString& message, const QModbusDevice::Error error);
    void outMessage (const QString& lbstr, const QString& message, const QModbusDevice::Error error);
    void scanCompleted (const QMap<qsizetype, lbprocess::scaninfo>& scan);
    void finished(int code);
private:
    LBclient *plbc = nullptr;
    QMap<qsizetype, scaninfo> lbscanMap;
    QMap<qsizetype, scaninfo>::Iterator i_lbscanMap;
    QList<qsizetype> lbotaKeys;
    QList<qsizetype> preOtaKeys;
    QList<qsizetype>::reverse_iterator ri_lbota;
    stage phase;
    processMode mode;
    QString otaPath;
    inline void SendOneMessage(const QString& mess);
    inline bool preparationOta();
    inline void preparationRestart();
    inline void preparationOtaCompl();
    inline bool nextOtaSlot();
    void finish(int code, const QString &message = QString());
    int numOfVarRetries = 3;
    int cRetries = 0;
    QStringList scanVar;
    QList<qsizetype> checkOtaKeys(const QList<qsizetype> &otaKeys, const QList<qsizetype> &OtherOtaKeys);
    bool PreOtaSlotNotValid = false;
    bool m_done = false;
    Strategy m_strategy;


private slots:
    void processOta(const QString& lbhost, const QStringList& result, const QString& message, const QModbusDevice::Error error);
    void processMessage (const QString& lbstr, const QString& message, const QModbusDevice::Error error);
    void localMessage (const QString& lbstr, const QString& message, const QModbusDevice::Error error);
    void localExeCompl (const QString& lbhost, const QStringList& result, const QString& message, const QModbusDevice::Error error);
    void localFinish (const QString& message, const QModbusDevice::Error error);
    void onClientDisconnect (const QString& lbhost, const QString& message, const QModbusDevice::Error error);
};

#endif // LBPROCESS_H
