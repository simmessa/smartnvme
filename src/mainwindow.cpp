#include "mainwindow.h"

#include <QApplication>
#include "drivecard.h"

#include <QLineEdit>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QSystemTrayIcon>
#include <QPainter>
#include <QTime>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <unistd.h>

namespace {

const int kIntervalSeconds[] = {0, 10, 30, 60, 300, 3600}; // index 6 = custom
constexpr int kMaxCustomIntervalSecs = 3600; // 1 hour
const char *kIntervalLabels[] = {
    QT_TR_NOOP("Off (manual only)"),
    "Every 10 seconds",
    "Every 30 seconds",
    "Every minute",
    "Every 5 minutes",
    "Every hour",
    "Custom…",
};

constexpr int kHistorySamples = 90;

QIcon makeTrayIcon(const QColor &dot)
{
    // Stylized M.2 drive glyph with a health-colored status dot.
    QPixmap pm(22, 22);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    // Board
    p.setPen(QPen(QColor("#8b93a5"), 1.4));
    p.setBrush(QColor("#1e222b"));
    p.drawRoundedRect(QRectF(2.5, 6.5, 15, 9), 2, 2);
    // Connector pins
    p.setPen(QPen(QColor("#8b93a5"), 1.2));
    for (int i = 0; i < 3; ++i)
        p.drawLine(QPointF(5.5 + i * 3.5, 15.5), QPointF(5.5 + i * 3.5, 18.5));
    // Status dot
    p.setPen(Qt::NoPen);
    p.setBrush(dot);
    p.drawEllipse(QRectF(13, 1.5, 7.5, 7.5));
    p.setPen(QPen(QColor("#0f1115"), 1));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(13, 1.5, 7.5, 7.5));
    return QIcon(pm);
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("SmartNVMe"));

    QApplication::setQuitOnLastWindowClosed(false); // tray keeps the app alive

    m_client = new NvmeClient(this);
    m_timer = new QTimer(this);
    connect(m_timer, &QTimer::timeout, this, &MainWindow::refresh);

    // Persist window geometry (size AND position) continuously, debounced.
    m_geometryTimer = new QTimer(this);
    m_geometryTimer->setSingleShot(true);
    m_geometryTimer->setInterval(500);
    connect(m_geometryTimer, &QTimer::timeout, this, [this]() {
        QSettings().setValue("windowGeometry", saveGeometry());
    });
    connect(this, static_cast<void (QWidget::*)(const QPoint &)>(&QWidget::move),
            this, [this]() { m_geometryTimer->start(); });
    connect(this, static_cast<void (QWidget::*)(int, int)>(&QWidget::resize),
            this, [this]() { m_geometryTimer->start(); });

    buildUi();
    buildTray();

    // Restore persisted settings.
    QSettings settings;
    if (!settings.value("windowGeometry").toByteArray().isEmpty())
        restoreGeometry(settings.value("windowGeometry").toByteArray());
    else
        resize(760, 640);
    m_intervalIndex = settings.value("intervalIndex", 4).toInt(); // default: 5 min
    if (m_intervalIndex < 0 || m_intervalIndex > 6)
        m_intervalIndex = 4;
    m_intervalCombo->setCurrentIndex(m_intervalIndex);
    applyInterval();

    // SMART log access needs root: ask for the root password on launch
    // (unless we are already running as root). Cancelled → limited mode.
    QTimer::singleShot(100, this, [this]() {
        if (geteuid() == 0) {
            m_statusLabel->setText(tr("Running as root"));
            refresh();
            return;
        }
        promptRootPassword(true);
    });
}

void MainWindow::promptRootPassword(bool atLaunch)
{
    bool ok = false;
    const QString password = QInputDialog::getText(
        this, tr("Root password required"),
        tr("SMART health data requires root privileges.\n"
           "Enter the root password for this session "
           "(it is never stored on disk):"),
        QLineEdit::Password, QString(), &ok);
    if (!ok || password.isEmpty()) {
        if (atLaunch)
            QMessageBox::information(
                this, tr("Limited mode"),
                tr("Continuing without root: drive list works, but SMART "
                   "health data will not be available.\n\n"
                   "Use tray menu → Enter root password to retry."));
        m_statusLabel->setText(tr("No root password — SMART data unavailable"));
        refresh();
        return;
    }

    m_statusLabel->setText(tr("Verifying root password…"));
    NvmeClient::validateRootPassword(password, [this, password](bool valid) {
        if (!valid) {
            QMessageBox::warning(this, tr("Authentication failed"),
                                 tr("sudo rejected the password."));
            m_statusLabel->setText(tr("Root authentication failed"));
            if (!m_client->hasRootPassword())
                refresh();
            return;
        }
        m_client->setRootPassword(password);
        m_statusLabel->setText(tr("Root access granted"));
        refresh();
    });
}

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    central->setObjectName("central");
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);

    // Toolbar
    auto *toolbar = new QHBoxLayout;
    auto *intervalLabel = new QLabel(tr("Refresh:"), central);
    m_intervalCombo = new QComboBox(central);
    for (const char *label : kIntervalLabels)
        m_intervalCombo->addItem(tr(label));
    auto *refreshBtn = new QToolButton(central);
    refreshBtn->setText(tr("⟳ Refresh now"));
    auto *spacer = new QLabel(central);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    toolbar->addWidget(intervalLabel);
    toolbar->addWidget(m_intervalCombo);
    toolbar->addWidget(refreshBtn);
    toolbar->addWidget(spacer);
    root->addLayout(toolbar);

    // Scrollable card dashboard
    m_scroll = new QScrollArea(central);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_cardsHost = new QWidget;
    m_cardsHost->setObjectName("cardsHost");
    m_cardsLayout = new QVBoxLayout(m_cardsHost);
    m_cardsLayout->setContentsMargins(0, 0, 4, 0);
    m_cardsLayout->setSpacing(12);
    m_cardsLayout->addStretch(); // keeps cards top-aligned
    m_scroll->setWidget(m_cardsHost);
    root->addWidget(m_scroll, 1);

    // Message overlay (errors / empty state)
    m_messageLabel = new QLabel(tr("Scanning for NVMe drives…"), central);
    m_messageLabel->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
    m_messageLabel->setWordWrap(true);
    m_messageLabel->setStyleSheet("color:gray; font-size:14px;");
    root->addWidget(m_messageLabel);

    setCentralWidget(central);

    m_statusLabel = new QLabel(tr("Ready"), this);
    statusBar()->addWidget(m_statusLabel);

    connect(refreshBtn, &QToolButton::clicked, this, &MainWindow::refresh);
    connect(m_intervalCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &MainWindow::onIntervalChanged);
}

void MainWindow::buildTray()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable())
        return;

    m_tray = new QSystemTrayIcon(makeTrayIcon(QColor("#8b93a5")), this);
    m_tray->setToolTip(tr("SmartNVMe — scanning…"));

    m_trayMenu = new QMenu(this);
    auto *showAction = m_trayMenu->addAction(tr("Show SmartNVMe"));
    connect(showAction, &QAction::triggered, this, &MainWindow::toggleMainWindow);
    m_trayMenu->addSeparator();

    auto *intervalMenu = m_trayMenu->addMenu(tr("Refresh interval"));
    for (int i = 0; i < 7; ++i) {
        auto *act = intervalMenu->addAction(tr(kIntervalLabels[i]));
        act->setData(i);
        connect(act, &QAction::triggered, this, [this, i]() {
            if (i == 6)
                setCustomInterval();
            else {
                m_intervalCombo->setCurrentIndex(i);
                onIntervalChanged(i);
            }
        });
    }
    m_trayMenu->addSeparator();
    auto *refreshAction = m_trayMenu->addAction(tr("⟳ Refresh now"));
    connect(refreshAction, &QAction::triggered, this, &MainWindow::refresh);
    auto *rootAction = m_trayMenu->addAction(tr("🔑 Enter root password…"));
    connect(rootAction, &QAction::triggered, this, [this]() { promptRootPassword(false); });
    m_trayMenu->addSeparator();
    auto *aboutAction = m_trayMenu->addAction(tr("About SmartNVMe…"));
    connect(aboutAction, &QAction::triggered, this, [this]() {
        QMessageBox::about(
            this, tr("About SmartNVMe"),
            tr("<b>SmartNVMe %1</b><br>"
               "NVMe drive health viewer powered by nvme-cli.<br><br>"
               "MIT licensed. Data via nvme list / nvme smart-log / nvme id-ctrl.")
                .arg(QString::fromUtf8(SMARTNVME_VERSION)));
    });
    auto *quitAction = m_trayMenu->addAction(tr("Quit"));
    connect(quitAction, &QAction::triggered, this, [this]() {
        m_quitting = true;
        QSettings().setValue("windowGeometry", saveGeometry());
        qApp->quit();
    });



    m_tray->setContextMenu(m_trayMenu);
    connect(m_tray, &QSystemTrayIcon::activated, this, &MainWindow::onTrayActivated);
    m_tray->show();
}

void MainWindow::onTrayActivated(QSystemTrayIcon::ActivationReason reason)
{
    if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
        toggleMainWindow();
}

void MainWindow::toggleMainWindow()
{
    if (isVisible() && !isMinimized()) {
        hide();
    } else {
        showNormal();
        raise();
        activateWindow();
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    QSettings().setValue("windowGeometry", saveGeometry());

    // Minimize to tray instead of quitting when a tray is available.
    if (m_tray && !m_quitting) {
        hide();
        event->ignore();
        return;
    }
    event->accept();
    if (m_tray)
        m_tray->hide();
}

void MainWindow::onIntervalChanged(int index)
{
    if (index == 6) {
        // Restore previous index while asking for a custom value.
        m_intervalCombo->setCurrentIndex(m_intervalIndex < 6 ? m_intervalIndex : 4);
        setCustomInterval();
        return;
    }
    m_intervalIndex = index;
    QSettings().setValue("intervalIndex", index);
    applyInterval();
}

void MainWindow::setCustomInterval()
{
    bool ok = false;
    const int secs = QInputDialog::getInt(this, tr("Custom refresh interval"),
                                           tr("Interval (seconds):"), 300, 5,
                                           kMaxCustomIntervalSecs, 5, &ok);
    if (!ok)
        return;
    // Custom intervals live in settings; combo shows "Custom…".
    m_intervalIndex = 6;
    m_intervalCombo->setCurrentIndex(6);
    QSettings s;
    s.setValue("intervalIndex", 6);
    s.setValue("customIntervalSeconds", secs);
    m_timer->start(secs * 1000);
    m_statusLabel->setText(tr("Auto-refresh every %1 s").arg(secs));
}

void MainWindow::applyInterval()
{
    if (m_intervalIndex == 6) {
        const int secs =
            qBound(5, QSettings().value("customIntervalSeconds", 300).toInt(),
                   kMaxCustomIntervalSecs);
        if (secs >= 5)
            m_timer->start(secs * 1000);
        m_statusLabel->setText(tr("Auto-refresh every %1 s (custom)").arg(secs));
        return;
    }
    const int secs = kIntervalSeconds[m_intervalIndex];
    if (secs <= 0) {
        m_timer->stop();
        m_statusLabel->setText(tr("Auto-refresh off"));
    } else {
        m_timer->start(secs * 1000);
        m_statusLabel->setText(tr("Auto-refresh every %1 s").arg(secs));
    }
}

void MainWindow::setBusy(bool busy)
{
    m_busy = busy;
    m_statusLabel->setText(busy ? tr("Running nvme…") : m_statusLabel->text());
}

void MainWindow::refresh()
{
    if (m_busy)
        return;
    setBusy(true);
    m_client->listDrives([this](QList<NvmeDrive> drives, QString error) {
        m_lastDrives = drives;
        m_lastError = error;
        showDrives(drives, error);
        if (!error.isEmpty() || drives.isEmpty()) {
            setBusy(false);
            return;
        }
        // Fetch SMART logs for all drives, then finalize.
        auto pending = std::make_shared<int>(drives.size());
        for (const NvmeDrive &d : drives) {
            m_client->smartLog(d.hostPath, [this, path = d.hostPath, pending](SmartLog log) {
                if (auto *card = m_cards.value(path)) {
                    card->applySmart(log);
                    const double t = log.temperatureCelsius();
                    if (t > 0) {
                        auto &hist = m_tempHistory[path];
                        hist.append(t);
                        while (hist.size() > kHistorySamples)
                            hist.removeFirst();
                        card->setTemperatureHistory(hist);
                    }
                }
                if (--(*pending) == 0) {
                    setBusy(false);
                    updateTrayState();
                }
            });
        }
    });
}

void MainWindow::showDrives(const QList<NvmeDrive> &drives, const QString &error)
{
    if (!error.isEmpty()) {
        m_messageLabel->setText(tr("nvme list failed: %1\n\n"
                                   "Tip: SMART access requires root — use the "
                                   "tray menu → “Enter root password…”.").arg(error));
        m_messageLabel->setStyleSheet("color:#e74c3c; font-size:13px;");
        m_messageLabel->show();
        m_scroll->hide();
        return;
    }
    if (drives.isEmpty()) {
        m_messageLabel->setText(tr("No NVMe drives detected."));
        m_messageLabel->setStyleSheet("color:gray; font-size:14px;");
        m_messageLabel->show();
        m_scroll->hide();
        return;
    }
    m_messageLabel->hide();
    m_scroll->show();
    rebuildCards(drives);

    // Fetch total capacity (id-ctrl tnvmcap) so the written-TB bar can be
    // scaled against estimated rated endurance. Cached per drive.
    for (const NvmeDrive &d : drives) {
        if (m_capacityBytes.contains(d.hostPath))
            continue;
        m_client->idCtrlCapacity(d.hostPath, [this, path = d.hostPath](qint64 bytes) {
            if (bytes > 0)
                m_capacityBytes.insert(path, bytes);
            if (auto *card = m_cards.value(path))
                card->setCapacityBytes(bytes);
        });
    }
}

void MainWindow::rebuildCards(const QList<NvmeDrive> &drives)
{
    // Remove cards that are no longer present.
    QList<QString> present;
    for (const NvmeDrive &d : drives)
        present << d.hostPath;
    for (auto it = m_cards.begin(); it != m_cards.end();) {
        if (!present.contains(it.key())) {
            const QString path = it.key();
            it.value()->deleteLater();
            it = m_cards.erase(it);
            m_tempHistory.remove(path);
            m_capacityBytes.remove(path);
        } else {
            ++it;
        }
    }

    // Add new cards (inserted before the trailing stretch).
    for (const NvmeDrive &d : drives) {
        if (m_cards.contains(d.hostPath))
            continue;
        auto *card = new DriveCard(d, m_cardsHost);
        m_cards.insert(d.hostPath, card);
        m_cardsLayout->insertWidget(m_cardsLayout->count() - 1, card);
    }
}

void MainWindow::updateTrayState()
{
    if (!m_tray)
        return;

    QString worst = QStringLiteral("OK");
    QStringList lines;
    lines << QStringLiteral("<b>SmartNVMe</b> — %1 drive(s)").arg(m_lastDrives.size());
    for (const NvmeDrive &d : m_lastDrives) {
        const QString verdict = m_cards.contains(d.hostPath)
                                    ? m_cards.value(d.hostPath)->lastVerdict()
                                    : QStringLiteral("Unknown");
        if (verdict == "Critical")
            worst = "Critical";
        else if (verdict == "Caution" && worst != "Critical")
            worst = "Caution";
        const QColor dot = healthColor(verdict);
        lines << QStringLiteral("<span style='color:%1'>●</span> %2 — %3")
                     .arg(dot.name(), d.model.isEmpty() ? d.hostPath : d.model,
                          verdict.toHtmlEscaped());
    }
    lines << QStringLiteral("<span style='font-size:10px'>Updated %1</span>")
                 .arg(QTime::currentTime().toString("HH:mm:ss"));

    m_tray->setIcon(makeTrayIcon(healthColor(worst)));
    m_tray->setToolTip(lines.join("<br>"));
}