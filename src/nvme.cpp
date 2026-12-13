#include "nvme.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>

// ---------- SmartLog accessors ----------

static int jsonInt(const QJsonObject &o, const char *key, int fallback = 0)
{
    return o.contains(key) ? o.value(key).toInt(fallback) : fallback;
}

static unsigned long jsonULong(const QJsonObject &o, const char *key)
{
    return o.contains(key) ? o.value(key).toVariant().toULongLong() : 0;
}

int SmartLog::criticalWarning() const
{
    return jsonInt(raw, "critical_warning");
}

double SmartLog::temperatureCelsius() const
{
    // nvme-cli smart-log json reports "temperature" in Kelvin.
    if (!raw.contains("temperature"))
        return -1.0;
    return raw.value("temperature").toDouble() - 273.15;
}

int SmartLog::availableSpare() const
{
    return jsonInt(raw, "available_spare");
}

int SmartLog::availableSpareThreshold() const
{
    return jsonInt(raw, "available_spare_threshold");
}

int SmartLog::percentageUsed() const
{
    return jsonInt(raw, "percentage_used");
}

qint64 SmartLog::dataUnitsWritten() const
{
    return static_cast<qint64>(jsonULong(raw, "data_units_written"));
}

qint64 SmartLog::dataUnitsRead() const
{
    return static_cast<qint64>(jsonULong(raw, "data_units_read"));
}

int SmartLog::mediaErrors() const
{
    return jsonInt(raw, "media_errors");
}

int SmartLog::numErrLogEntries() const
{
    return jsonInt(raw, "num_err_log_entries");
}

unsigned long SmartLog::powerOnHours() const
{
    return jsonULong(raw, "power_on_hours");
}

unsigned long SmartLog::powerCycleCount() const
{
    return jsonULong(raw, "power_cycles");
}

unsigned long SmartLog::unsafeShutdowns() const
{
    return jsonULong(raw, "unsafe_shutdowns");
}

unsigned long long SmartLog::compositeTempTime() const
{
    return jsonULong(raw, "warning_temp_time") + jsonULong(raw, "critical_temp_time");
}

QString SmartLog::healthVerdict() const
{
    if (!ok)
        return QStringLiteral("Unknown");
    if (criticalWarning() != 0)
        return QStringLiteral("Critical");
    bool caution = false;
    if (percentageUsed() >= 100)
        caution = true;
    if (availableSpare() > 0 && availableSpare() < availableSpareThreshold())
        caution = true;
    if (mediaErrors() > 0)
        caution = true;
    const double t = temperatureCelsius();
    if (t >= 70.0 || compositeTempTime() > 0)
        caution = true;
    return caution ? QStringLiteral("Caution") : QStringLiteral("OK");
}

QString SmartLog::healthDetail() const
{
    if (!ok)
        return error;
    QStringList problems;
    if (criticalWarning() != 0)
        problems << QStringLiteral("critical warning bits set (0x%1)").arg(criticalWarning(), 0, 16);
    if (percentageUsed() >= 100)
        problems << QStringLiteral("drive lifetime percentage used exceeded");
    if (availableSpare() > 0 && availableSpare() < availableSpareThreshold())
        problems << QStringLiteral("below spare threshold (%1%% < %2%)")
                        .arg(availableSpare()).arg(availableSpareThreshold());
    if (mediaErrors() > 0)
        problems << QStringLiteral("%1 media/data integrity errors").arg(mediaErrors());
    const double t = temperatureCelsius();
    if (t >= 70.0)
        problems << QStringLiteral("high temperature (%1 °C)").arg(t, 0, 'f', 1);
    if (compositeTempTime() > 0)
        problems << QStringLiteral("spent %1 min above warning temperature").arg(compositeTempTime());
    if (problems.isEmpty())
        return QStringLiteral("All SMART health indicators are normal.");
    return problems.join("; ");
}

// ---------- NvmeClient ----------

NvmeClient::NvmeClient(QObject *parent)
    : QObject(parent)
{
}

void NvmeClient::run(QStringList args, std::function<void(QByteArray, QString, int)> cb)
{
    if (!m_rootPassword.isEmpty()) {
        // `sudo -S` reads the password from stdin; -p '' suppresses the prompt
        // text, -k forces re-authentication so a cached ticket is not assumed.
        QStringList wrapped;
        wrapped << "-S" << "-p" << "" << "-k" << "--" << nvmeBinary();
        wrapped << args;
        auto *proc = new QProcess(this);
        proc->start("sudo", wrapped);
        ++m_active;
        QObject::connect(proc, &QProcess::started, proc, [this, proc]() {
            proc->write(m_rootPassword.toUtf8() + "\n");
        });
        QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                         this, [proc, cb, this](int exitCode, QProcess::ExitStatus status) {
                             QByteArray out = proc->readAllStandardOutput();
                             --m_active;
                             if (status == QProcess::CrashExit && out.isEmpty()) {
                                 cb(QByteArray(),
                                    QStringLiteral("failed to execute sudo"), -1);
                             } else {
                                 QString err = QString::fromUtf8(proc->readAllStandardError());
                                 cb(out, err.trimmed(), exitCode);
                             }
                             proc->deleteLater();
                         });
        return;
    }
    startProcess(nvmeBinary(), args, cb);
}

void NvmeClient::validateRootPassword(const QString &password,
                                      std::function<void(bool)> cb)
{
    auto *proc = new QProcess;
    proc->start("sudo", {"-S", "-p", "", "-k", "-v"});
    QObject::connect(proc, &QProcess::started, proc, [proc, password]() {
        proc->write(password.toUtf8() + "\n");
    });
    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     proc, [proc, cb](int exitCode, QProcess::ExitStatus) {
                         cb(exitCode == 0);
                         proc->deleteLater();
                     });
}

void NvmeClient::startProcess(const QString &binary, const QStringList &args,
                              std::function<void(QByteArray, QString, int)> cb)
{
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    proc->start(binary, args);
    ++m_active;

    QObject::connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                     [proc, cb, this](int exitCode, QProcess::ExitStatus status) {
                         QByteArray out = proc->readAll();
                         --m_active;
                         if (status == QProcess::CrashExit && out.isEmpty()) {
                             cb(QByteArray(),
                                QStringLiteral("failed to execute '%1' (is nvme-cli installed?)")
                                    .arg(proc->program()),
                                -1);
                         } else {
                             QString err = QString::fromUtf8(proc->readAllStandardError());
                             cb(out, err.trimmed(), exitCode);
                         }
                         proc->deleteLater();
                     });
}

void NvmeClient::listDrives(std::function<void(QList<NvmeDrive>, QString)> cb)
{
    run({QStringLiteral("list"), QStringLiteral("-o"), QStringLiteral("json")},
        [cb](QByteArray out, QString err, int exitCode) {
            QList<NvmeDrive> drives;
            if (exitCode != 0 || out.isEmpty()) {
                cb(drives, err.isEmpty() ? QStringLiteral("nvme list failed (%1)").arg(exitCode) : err);
                return;
            }
            QJsonParseError perr;
            const QJsonDocument doc = QJsonDocument::fromJson(out, &perr);
            if (doc.isNull()) {
                cb(drives, QStringLiteral("could not parse nvme list output: %1").arg(perr.errorString()));
                return;
            }
            const QJsonArray devices = doc.object().value("Devices").toArray();
            for (const QJsonValue &v : devices) {
                const QJsonObject o = v.toObject();
                NvmeDrive d;
                d.hostPath = o.value("DevicePath").toString();
                d.model = o.value("ModelNumber").toString().trimmed();
                d.serial = o.value("SerialNumber").toString().trimmed();
                d.firmware = o.value("FirmwareVersion").toString().trimmed();
                // Namespaces may be an array of paths or a usage summary object.
                const QJsonValue ns = o.value("Namespaces");
                if (ns.isArray()) {
                    QStringList paths;
                    for (const QJsonValue &n : ns.toArray()) {
                        const QString s = n.toString();
                        if (s.startsWith("/dev/"))
                            paths << s;
                    }
                    d.namespaces = paths.join(", ");
                }
                d.capacityBytes =
                    o.value("PhysicalCapacity").toVariant().toULongLong();
                drives << d;
            }
            cb(drives, QString());
        });
}

void NvmeClient::smartLog(const QString &device, std::function<void(SmartLog)> cb)
{
    run({QStringLiteral("smart-log"), device, QStringLiteral("-o"), QStringLiteral("json")},
        [cb](QByteArray out, QString err, int exitCode) {
            SmartLog log;
            if (exitCode != 0 || out.isEmpty()) {
                log.error = err.isEmpty() ? QStringLiteral("nvme smart-log failed (%1)").arg(exitCode) : err;
                cb(log);
                return;
            }
            QJsonParseError perr;
            const QJsonDocument doc = QJsonDocument::fromJson(out, &perr);
            if (!doc.isObject()) {
                log.error = QStringLiteral("could not parse smart-log output: %1").arg(perr.errorString());
                cb(log);
                return;
            }
            log.raw = doc.object();
            log.ok = true;
            cb(log);
        });
}
namespace {

// tnvmcap is a 16-byte little-endian value. Depending on nvme-cli version it
// appears in JSON as a decimal string, a hex string of the raw LE bytes, a
// JSON number, or an array of byte values. Handle all of them.
qint64 parseTnvmcap(const QJsonValue &v)
{
    if (v.isDouble())
        return static_cast<qint64>(v.toDouble());

    if (v.isArray()) {
        // Byte array, little-endian (last byte is most significant).
        const QJsonArray a = v.toArray();
        qint64 n = 0;
        for (int i = a.size() - 1; i >= 0; --i)
            n = (n << 8) | static_cast<quint8>(a[i].toInt());
        return n;
    }

    const QString s = v.toString();
    if (s.isEmpty())
        return 0;
    bool ok = false;
    const qint64 decimal = s.toLongLong(&ok);
    if (ok)
        return decimal;

    // Hex string of raw little-endian bytes (e.g. "0000e87648cd1d05...").
    static const QString kHex = "0123456789abcdefABCDEF";
    if (s.size() % 2 != 0)
        return 0;
    for (const QChar &c : s)
        if (!kHex.contains(c))
            return 0;
    qint64 n = 0;
    for (int i = s.size() - 2; i >= 0; i -= 2) {
        bool bOK = false;
        const qint64 b = s.mid(i, 2).toLongLong(&bOK, 16);
        if (!bOK)
            return 0;
        n = (n << 8) | static_cast<quint8>(b);
    }
    return n;
}

} // namespace

void NvmeClient::idCtrlCapacity(const QString &device, std::function<void(qint64)> cb)
{
    run({QStringLiteral("id-ctrl"), device, QStringLiteral("-o"), QStringLiteral("json")},
        [cb](QByteArray out, QString, int exitCode) {
            if (exitCode != 0 || out.isEmpty()) {
                cb(0);
                return;
            }
            QJsonParseError perr;
            const QJsonDocument doc = QJsonDocument::fromJson(out, &perr);
            if (!doc.isObject()) {
                cb(0);
                return;
            }
            cb(parseTnvmcap(doc.object().value("tnvmcap")));
        });
}
