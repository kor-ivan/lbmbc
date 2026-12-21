#ifndef LBSTBUILD_H
#define LBSTBUILD_H

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QScopedPointer>
#include <QString>

#include "lbbuild.h"
#include "lbmbc_global.h"

class QTemporaryDir;

/*
 * Build of an IEC 61131-3 Structured Text (ST) program for Logic Box PLC
 * using matiec's iec2c compiled as a separate host process.
 *
 * prepare() stages runtime resources in a temporary directory, runs iec2c
 * asynchronously, finds the single PROGRAM in POUS.h, generates headers.c
 * and merged.c, and delegates compilation/probing/linking to lbbuild.
 */
class LBMBC_EXPORT lbstbuild : public QObject
{
    Q_OBJECT
public:
    explicit lbstbuild(QObject *parent = nullptr);
    ~lbstbuild() override;

    bool isBusy() const;
    QString buildDir() const;
    QString arch() const;

public slots:
    void prepare(const lbbuild::request &req);
    void probe();
    void link(quint32 textAddr, quint32 dataAddr,
              quint32 bssAddr, quint32 textOffset,
              quint32 textExtra = 0);

signals:
    void stageChanged(lbbuild::Stage stage);
    void outputLine(const QString &line);

    void isPrepareFinished(bool ok, const QString &error);
    void isProbeFinished(bool ok, const lbbuild::sizes &sz, const QString &error);
    void isLinkFinished(bool ok, const lbbuild::image &img, const QString &error);

private slots:
    void onIecReadyRead();
    void onIecErrorOccurred(QProcess::ProcessError error);
    void onIecFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    enum class Phase { None, Iec2c };

    bool prepareResources(QString *error);
    bool startIec2c(const QString &iec2c, QString *error);
    bool generateHeaders(QString *error);
    bool writeMerged(QString *error);
    bool startBuild(QString *error);
    void failPrepare(const QString &error);
    void cleanupIecProcess();

    static QString findIec2c();

    Phase m_phase = Phase::None;
    lbbuild::request m_request;

    QProcess *m_iecProcess = nullptr;
    QByteArray m_iecOutput;
    bool m_iecErrorReported = false;

    QString m_sourceFile;
    QString m_stDir;
    QScopedPointer<QTemporaryDir> m_stTmp;

    QScopedPointer<lbbuild> m_build;
};

#endif // LBSTBUILD_H
