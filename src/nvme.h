#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

// Thin wrapper around the nvme-cli command line tool.
// All calls are asynchronous and report results (or errors) via callbacks.

struct NvmeDrive {
    QString hostPath;      // e.g. /dev/nvme0
    QString model;
    QString serial;
    QString firmware;
    QString namespaces;    // comma separated namespace device paths
    qint64 capacityBytes = 0;
};

struct SmartLog {
    bool ok = false;
    QString error;
    QJsonObject raw;

    // Convenience accessors
    int criticalWarning() const;
    double temperatureCelsius() const;      // -1 if unavailable
    int availableSpare() const;             // percent
    int availableSpareThreshold() const;    // percent
    int percentageUsed() const;             // percent
    qint64 dataUnitsWritten() const;        // 1000 * 512 byte units
    qint64 dataUnitsRead() const;
    int mediaErrors() const;
    int numErrLogEntries() const;
    unsigned long powerOnHours() const;
    unsigned long powerCycleCount() const;
    unsigned long unsafeShutdowns() const;
    unsigned long long compositeTempTime() const; // minutes over warning temp
    QString healthVerdict() const;                   // "OK", "Caution", "Critical"
    QString healthDetail() const;
};

class NvmeClient : public QObject {
    Q_OBJECT
public:
    explicit NvmeClient(bool useSudo, QObject *parent = nullptr);

    void setUseSudo(bool useSudo) { m_useSudo = useSudo; }
    bool useSudo() const { return m_useSudo; }

    QString nvmeBinary() const { return QStringLiteral("nvme"); }

    // Enumerate controllers via `nvme list -o json`.
    void listDrives(std::function<void(QList<NvmeDrive>, QString error)> cb);

    // Fetch SMART / health log via `nvme smart-log <dev> -o json`.
    void smartLog(const QString &device,
                  std::function<void(SmartLog)> cb);

private:
    struct Job {
        QStringList args;
        std::function<void(QByteArray, QString, int)> cb;
    };

    void run(QStringList args, std::function<void(QByteArray, QString, int)> cb);
    void startProcess(const QString &binary, const QStringList &args,
                      std::function<void(QByteArray, QString, int)> cb);

    bool m_useSudo;
    int m_active = 0;
};