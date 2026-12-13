#include "mainwindow.h"

#include <QCheckBox>
#include <QJsonDocument>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QStatusBar>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("SmartNVMe — NVMe Health Viewer"));
    resize(980, 620);

    m_client = new NvmeClient(false, this);

    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);

    // Top toolbar row
    auto *toolbar = new QHBoxLayout;
    m_refreshButton = new QPushButton(tr("Refresh"), central);
    m_sudoCheck = new QCheckBox(tr("Run nvme via sudo (needed for SMART access)"), central);
    auto *hint = new QLabel(tr("Backed by nvme-cli (nvme list / nvme smart-log)"), central);
    hint->setStyleSheet("color: gray;");
    toolbar->addWidget(m_refreshButton);
    toolbar->addWidget(m_sudoCheck);
    toolbar->addStretch();
    toolbar->addWidget(hint);
    root->addLayout(toolbar);

    auto *splitter = new QSplitter(Qt::Horizontal, central);

    m_driveList = new QListWidget(splitter);
    m_driveList->setMinimumWidth(260);

    m_details = new QTextEdit(splitter);
    m_details->setReadOnly(true);
    m_details->setFrameStyle(QFrame::NoFrame);
    m_details->setPlaceholderText(tr("Select a drive to view its SMART health log."));

    splitter->addWidget(m_driveList);
    splitter->addWidget(m_details);
    splitter->setSizes({300, 680});
    root->addWidget(splitter, 1);

    setCentralWidget(central);
    m_statusLabel = new QLabel(tr("Ready"), this);
    statusBar()->addWidget(m_statusLabel);

    connect(m_refreshButton, &QPushButton::clicked, this, &MainWindow::refresh);
    connect(m_driveList, &QListWidget::itemSelectionChanged, this, &MainWindow::onDriveSelected);
    connect(m_sudoCheck, &QCheckBox::toggled, this, [this](bool on) {
        m_client->setUseSudo(on);
        refresh();
    });

    // Initial scan shortly after startup.
    QTimer::singleShot(100, this, &MainWindow::refresh);
}

void MainWindow::setBusy(bool busy)
{
    m_busy = busy;
    m_refreshButton->setEnabled(!busy);
    m_sudoCheck->setEnabled(!busy);
    m_statusLabel->setText(busy ? tr("Running nvme…") : tr("Ready"));
}

void MainWindow::refresh()
{
    if (m_busy)
        return;
    setBusy(true);
    m_details->clear();
    m_client->listDrives([this](QList<NvmeDrive> drives, QString error) {
        setBusy(false);
        populateDrives(drives, error);
    });
}

void MainWindow::populateDrives(const QList<NvmeDrive> &drives, const QString &error)
{
    m_driveList->clear();
    m_drives = drives;

    if (!error.isEmpty()) {
        m_details->setHtml(QStringLiteral("<p style='color:#c0392b'>%1</p>"
                                           "<p style='color:gray'>Tip: SMART access usually "
                                           "requires root — tick the “Run nvme via sudo” box.</p>")
                               .arg(error.toHtmlEscaped()));
        return;
    }
    if (drives.isEmpty()) {
        m_details->setHtml("<p style='color:gray'>No NVMe drives detected.</p>");
        return;
    }

    for (const NvmeDrive &d : drives) {
        QString label = d.hostPath;
        if (!d.model.isEmpty())
            label += QStringLiteral("  —  %1").arg(d.model);
        auto *item = new QListWidgetItem(label, m_driveList);
        item->setData(Qt::UserRole, d.hostPath);
        if (d.capacityBytes > 0)
            item->setToolTip(QStringLiteral("%1\nSN: %2\nFW: %3")
                                 .arg(humanBytes(d.capacityBytes), d.serial, d.firmware));
    }
    m_driveList->setCurrentRow(0); // triggers onDriveSelected
}

void MainWindow::onDriveSelected()
{
    auto *item = m_driveList->currentItem();
    if (!item || m_busy)
        return;
    const QString hostPath = item->data(Qt::UserRole).toString();
    m_details->setHtml(QStringLiteral("<p style='color:gray'>Loading SMART data for %1 …</p>")
                           .arg(hostPath.toHtmlEscaped()));
    m_client->smartLog(hostPath, [this, hostPath](SmartLog log) {
        showSmartLog(hostPath, log);
    });
}

static QString verdictColor(const QString &verdict)
{
    if (verdict == "OK")
        return "#27ae60";
    if (verdict == "Caution")
        return "#e67e22";
    return "#c0392b";
}

void MainWindow::showSmartLog(const QString &hostPath, const SmartLog &log)
{
    QString html = QStringLiteral("<h2>%1</h2>").arg(hostPath.toHtmlEscaped());

    if (!log.ok) {
        html += QStringLiteral("<p style='color:#c0392b'>%1</p>")
                    .arg(log.error.toHtmlEscaped());
        m_details->setHtml(html);
        return;
    }

    const QString verdict = log.healthVerdict();
    html += QStringLiteral("<p><span style='background:%1;color:white;padding:4px 12px;"
                           "border-radius:4px;font-weight:bold'>Health: %2</span>"
                           "&nbsp; %3</p>")
                .arg(verdictColor(verdict), verdict.toHtmlEscaped(),
                     log.healthDetail().toHtmlEscaped());

    const double temp = log.temperatureCelsius();
    auto row = [&html](const QString &key, const QString &value, const QString &color = "black") {
        html += QStringLiteral("<tr><td style='padding:2px 16px 2px 0;color:gray'>%1</td>"
                               "<td style='color:%2'><b>%3</b></td></tr>")
                    .arg(key.toHtmlEscaped(), color, value.toHtmlEscaped());
    };

    const QString tempStr = temp >= 0 ? QStringLiteral("%1 °C").arg(temp, 0, 'f', 1)
                                      : QStringLiteral("n/a");
    const QString tempColor = temp >= 70 ? "#c0392b" : (temp >= 60 ? "#e67e22" : "black");

    html += "<table>";
    row(tr("Critical warning"), log.criticalWarning() ? QStringLiteral("YES (0x%1)")
                                                          .arg(log.criticalWarning(), 0, 16)
                                                      : "none",
        log.criticalWarning() ? "#c0392b" : "#27ae60");
    row(tr("Temperature"), tempStr, tempColor);
    row(tr("Life used"), QStringLiteral("%1 %").arg(log.percentageUsed()),
        log.percentageUsed() >= 100 ? "#c0392b" : "black");
    row(tr("Available spare"),
        QStringLiteral("%1 % (threshold %2 %)").arg(log.availableSpare())
            .arg(log.availableSpareThreshold()),
        log.availableSpare() > 0 && log.availableSpare() < log.availableSpareThreshold()
            ? "#c0392b" : "black");
    row(tr("Data read"), QStringLiteral("%1 TB")
                             .arg(log.dataUnitsRead() * 512000.0 / 1e12, 0, 'f', 2));
    row(tr("Data written"), QStringLiteral("%1 TB")
                                .arg(log.dataUnitsWritten() * 512000.0 / 1e12, 0, 'f', 2));
    row(tr("Media errors"), QString::number(log.mediaErrors()),
        log.mediaErrors() ? "#c0392b" : "#27ae60");
    row(tr("Error log entries"), QString::number(log.numErrLogEntries()));
    row(tr("Power-on hours"), QStringLiteral("%1 h (%2 power cycles, %3 unsafe shutdowns)")
                                  .arg(log.powerOnHours())
                                  .arg(log.powerCycleCount())
                                  .arg(log.unsafeShutdowns()));
    if (log.compositeTempTime() > 0)
        row(tr("Time above warning temp"), QStringLiteral("%1 min").arg(log.compositeTempTime()),
            "#e67e22");
    html += "</table>";

    // Raw JSON for completeness.
    html += QStringLiteral("<h3>Raw smart-log (JSON)</h3><pre style='white-space:pre-wrap; color:gray'>%1</pre>")
                .arg(QString::fromUtf8(QJsonDocument(log.raw).toJson(QJsonDocument::Indented))
                         .toHtmlEscaped());

    m_details->setHtml(html);
}

QString MainWindow::humanBytes(qint64 bytes)
{
    const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB"};
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 5) {
        v /= 1024.0;
        ++u;
    }
    return QStringLiteral("%1 %2").arg(v, 0, 'f', u == 0 ? 0 : 1).arg(QLatin1String(units[u]));
}