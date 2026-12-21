#ifndef LBUPLOAD_H
#define LBUPLOAD_H

#include <QList>
#include <QObject>
#include <QString>

#include "lbclient.h"
#include "lbbuild.h"
#include "lbmbc_global.h"

class lbyaml;
class lbstbuild;

class LBMBC_EXPORT lbupload : public QObject
{
    Q_OBJECT
public:
    enum class Mode {
        Build,
        Upload,
        UploadAll
    };

    struct request {
        QString sourceFile;      // необязательный; пустой — берём progN/file из YAML
        QString arch;            // необязательный; пустой — из YAML или esp32s3
        QString toolchainDir;
        QString buildDir;
        bool    keepBuildDir = false;
        bool    compileOnly = false;
        bool    st = false;      // force Structured Text mode regardless of extension
        QString prog;            // номер программы (текст из --prog), пустой — 0
        QString yamlFile;        // путь к conf.yml
        QString yamlHost;        // имя PLC в YAML
        QString progPath;        // база для относительных путей progN/file
    };

    explicit lbupload(QObject *parent = nullptr);
    ~lbupload() override;

    // Владелец — lbupload; снаружи допустима только настройка до run().
    LBclient *getLBclient() const { return m_client; }

    // База для относительных путей из progN/file (совместимость со старыми
    // конфигурациями).
    void setProgPath(const QString &path);

    void run(Mode mode, const lbupload::request &req);

signals:
    void outputLine(const QString &line);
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

private:
    bool resolveRequest(const request &req, lbbuild::request *out, QString *error);
    bool prepareBatch(const request &req);
    void startNextBatch();
    void beginProgram(Mode mode, const request &req);
    void setupClient();
    void finish(int code, const QString &message = QString());
    void emitLine(const QString &line);
    QString builderBuildDir() const;
    void probeBuilder();
    void linkBuilder(quint32 textAddr, quint32 dataAddr,
                     quint32 bssAddr, quint32 textOffset,
                     quint32 textExtra);

    Mode m_mode = Mode::Build;
    bool m_batchMode = false;
    bool m_clientSetup = false;
    request m_batchRequest;
    QList<quint32> m_batchQueue;
    int m_batchIndex = 0;
    int m_batchTotal = 0;
    lbbuild *m_builder = nullptr;
    lbstbuild *m_stBuilder = nullptr;
    LBclient *m_client = nullptr;
    lbyaml *m_yaml = nullptr;

    QString m_progPath;
    quint32 m_prog = 0;
    bool m_compileOnly = false;
    bool m_showBuildDir = false;
    bool m_done = false;

    lbbuild::Stage m_lastStage = lbbuild::Stage::Idle;

    // Состояние загрузки.
    lbbuild::sizes m_sizes;
    quint32 m_textExtra = 0;
    LBclient::program m_prg;
};

#endif // LBUPLOAD_H
