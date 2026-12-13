#include "drivecard.h"

#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QVBoxLayout>

QColor healthColor(const QString &verdict)
{
    if (verdict == "OK")
        return QColor("#2ecc71");
    if (verdict == "Caution")
        return QColor("#f39c12");
    if (verdict == "Critical")
        return QColor("#e74c3c");
    return QColor("#8b93a5");
}

// ---------- HealthRing ----------

HealthRing::HealthRing(QWidget *parent) : QWidget(parent)
{
}

void HealthRing::setValue(int percent)
{
    m_value = qBound(0, percent, 100);
    update();
}

void HealthRing::setColor(const QColor &color)
{
    m_color = color;
    update();
}

void HealthRing::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r(6, 6, width() - 12, height() - 12);
    constexpr int w = 9;

    // Track
    QPen track(palette().color(QPalette::Mid));
    track.setWidth(w);
    p.setPen(track);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(r.adjusted(w / 2.0, w / 2.0, -w / 2.0, -w / 2.0));

    // Value arc, starting at 12 o'clock
    QPen arc(m_color);
    arc.setWidth(w);
    arc.setCapStyle(Qt::RoundCap);
    p.setPen(arc);
    const int span = -qRound(360.0 * 16.0 * m_value / 100.0);
    p.drawArc(r.adjusted(w / 2.0, w / 2.0, -w / 2.0, -w / 2.0), 90 * 16, span);

    // Center text (explicit light color: stylesheet doesn't restyle the palette)
    p.setPen(QColor("#e8eaf0"));
    QFont f = font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() + 2);
    p.setFont(f);
    p.drawText(r, Qt::AlignCenter, QStringLiteral("%1%").arg(m_value));
}

// ---------- TempSparkline ----------

TempSparkline::TempSparkline(QWidget *parent) : QWidget(parent)
{
}

void TempSparkline::setData(const QList<double> &celsius)
{
    m_data = celsius;
    update();
}

void TempSparkline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_data.isEmpty()) {
        p.setPen(palette().color(QPalette::PlaceholderText));
        p.drawText(rect(), Qt::AlignCenter, tr("no samples yet"));
        return;
    }

    double lo = m_data.first(), hi = m_data.first();
    for (double v : m_data) {
        lo = qMin(lo, v);
        hi = qMax(hi, v);
    }
    if (hi - lo < 1.0) {
        lo -= 0.5;
        hi += 0.5;
    }

    const double barW = double(width()) / m_data.size();
    QColor base = QColor("#4f8cff");
    for (int i = 0; i < m_data.size(); ++i) {
        const double norm = (m_data[i] - lo) / (hi - lo);
        const double h = qMax(2.0, norm * (height() - 2));
        QRectF bar(i * barW + 0.5, height() - h, qMax(1.0, barW - 1.5), h);
        QColor c = base;
        c.setAlphaF(0.45 + 0.55 * norm);
        p.fillRect(bar, c);
    }
}

// ---------- DriveCard ----------

DriveCard::DriveCard(const NvmeDrive &drive, QWidget *parent)
    : QFrame(parent), m_hostPath(drive.hostPath)
{
    setObjectName("driveCard");
    setFrameShape(QFrame::StyledPanel);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(10);

    // --- Header row ---
    auto *header = new QHBoxLayout;
    auto *icon = new QLabel(QStringLiteral("🗲"), this);
    icon->setStyleSheet("font-size:20px;");
    auto *titleBox = new QVBoxLayout;
    titleBox->setSpacing(0);
    auto *title = new QLabel(this);
    title->setTextFormat(Qt::RichText);
    QString titleText = QStringLiteral("<b>%1</b>").arg(drive.hostPath.toHtmlEscaped());
    if (!drive.model.isEmpty())
        titleText += QStringLiteral(" <span style='color:gray'>· %1</span>")
                         .arg(drive.model.toHtmlEscaped());
    title->setText(titleText);
    auto *sub = new QLabel(this);
    QStringList subParts;
    if (!drive.serial.isEmpty())
        subParts << QStringLiteral("SN %1").arg(drive.serial);
    if (!drive.firmware.isEmpty())
        subParts << QStringLiteral("FW %1").arg(drive.firmware);
    if (drive.capacityBytes > 0)
        subParts << QStringLiteral("%1 GiB").arg(drive.capacityBytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 0);
    sub->setText(subParts.join(" · "));
    sub->setStyleSheet("color:gray; font-size:11px;");
    titleBox->addWidget(title);
    titleBox->addWidget(sub);

    m_statusPill = new QLabel(tr("…"), this);
    m_statusPill->setAlignment(Qt::AlignCenter);

    header->addWidget(icon, 0, Qt::AlignTop);
    header->addLayout(titleBox, 1);
    header->addWidget(m_statusPill, 0, Qt::AlignTop);
    root->addLayout(header);

    // --- Body row: ring + stats ---
    auto *body = new QHBoxLayout;
    body->setSpacing(18);

    auto *ringBox = new QVBoxLayout;
    ringBox->setSpacing(2);
    m_ring = new HealthRing(this);
    auto *ringCap = new QLabel(tr("available spare"), this);
    ringCap->setStyleSheet("color:gray; font-size:10px;");
    ringCap->setAlignment(Qt::AlignCenter);
    ringBox->addWidget(m_ring, 0, Qt::AlignHCenter);
    ringBox->addWidget(ringCap);
    body->addLayout(ringBox);

    auto *stats = new QGridLayout;
    stats->setVerticalSpacing(4);
    stats->setColumnStretch(1, 1);

    auto *tempKey = new QLabel(tr("Temperature"), this);
    tempKey->setStyleSheet("color:gray;");
    m_tempValue = new QLabel(tr("—"), this);
    stats->addWidget(tempKey, 0, 0);
    stats->addWidget(m_tempValue, 0, 1);

    auto *lifeKey = new QLabel(tr("Life used"), this);
    lifeKey->setStyleSheet("color:gray;");
    m_lifeValue = new QLabel(tr("—"), this);
    stats->addWidget(lifeKey, 1, 0);
    stats->addWidget(m_lifeValue, 1, 1);

    auto *writeKey = new QLabel(tr("Written"), this);
    writeKey->setStyleSheet("color:gray;");
    m_writeBar = new QProgressBar(this);
    m_writeBar->setRange(0, 100);
    m_writeBar->setValue(0);
    m_writeBar->setTextVisible(false);
    m_writeBar->setFixedHeight(7);
    m_writeBar->setStyleSheet(
        "QProgressBar{border:none;background:#232834;border-radius:4px;}"
        "QProgressBar::chunk{border-radius:4px;background:#4f8cff;}");
    m_writeValue = new QLabel(tr("—"), this);
    m_writeValue->setStyleSheet("color:gray;");
    m_writeHint = new QLabel(this);
    m_writeHint->setStyleSheet("color:gray; font-size:10px;");
    m_writeHint->setWordWrap(true);
    auto *writeRow = new QHBoxLayout;
    writeRow->setSpacing(8);
    writeRow->addWidget(m_writeBar, 1);
    writeRow->addWidget(m_writeValue, 0);
    auto *writeBox = new QVBoxLayout;
    writeBox->setSpacing(3);
    writeBox->addLayout(writeRow);
    writeBox->addWidget(m_writeHint);
    auto *writeHost = new QWidget(this);
    writeHost->setLayout(writeBox);
    stats->addWidget(writeKey, 2, 0);
    stats->addWidget(writeHost, 2, 1);

    auto *powerKey = new QLabel(tr("Power on"), this);
    powerKey->setStyleSheet("color:gray;");
    m_powerValue = new QLabel(tr("—"), this);
    stats->addWidget(powerKey, 3, 0);
    stats->addWidget(m_powerValue, 3, 1);

    body->addLayout(stats, 1);
    root->addLayout(body);

    // Sparkline + warnings
    m_spark = new TempSparkline(this);
    root->addWidget(m_spark);

    m_warnLabel = new QLabel(this);
    m_warnLabel->setWordWrap(true);
    m_warnLabel->setStyleSheet("color:gray; font-size:12px;");
    m_warnLabel->hide();
    root->addWidget(m_warnLabel);

    setPill(tr("…"), QColor("#8b93a5"));
    applyFrameStyle("#2a2f3a");
}

void DriveCard::setPill(const QString &text, const QColor &bg)
{
    m_statusPill->setText(text);
    m_statusPill->setStyleSheet(QStringLiteral(
        "background:%1;color:white;padding:3px 12px;border-radius:11px;"
        "font-weight:bold;font-size:11px;")
                                    .arg(bg.name()));
}

void DriveCard::applyFrameStyle(const QString &borderColor)
{
    setStyleSheet(QStringLiteral(
        "QFrame#driveCard{background:#171a21;border:1px solid %1;border-radius:10px;}")
                      .arg(borderColor));
}

void DriveCard::setTemperatureHistory(const QList<double> &celsius)
{
    m_spark->setData(celsius);
}

void DriveCard::setCapacityBytes(qint64 bytes)
{
    m_capacityBytes = bytes;
    if (m_writtenTb > 0) {
        updateWriteLabel();
        m_writeBar->setValue(qBound(0, int(endurancePercent(m_writtenTb)), 100));
    }
}

double DriveCard::estimatedRatedTbw() const
{
    if (m_capacityBytes <= 0)
        return 0;
    return m_capacityBytes / (1024.0 * 1024.0 * 1024.0 * 1024.0) * 400.0;
}

void DriveCard::updateWriteLabel()
{
    const double rated = estimatedRatedTbw();
    const QString tip = tr("NVMe drives do not expose a rated endurance (TBW) "
                           "field. The estimate assumes ~400 TBW per TiB of "
                           "drive capacity (typical for consumer TLC/QLC SSDs). "
                           "Check your drive's datasheet for the exact rating.");
    m_writeBar->setToolTip(tip);
    m_writeValue->setToolTip(tip);
    if (rated > 0) {
        m_writeValue->setText(QStringLiteral("%1 / ~%2 TB (est.)")
                                  .arg(m_writtenTb, 0, 'f', 1)
                                  .arg(rated, 0, 'f', 0));
        m_writeHint->setText(tr("rated TBW estimated: %1 TiB capacity × ~400 TBW/TiB")
                                 .arg(m_capacityBytes / (1024.0 * 1024.0 * 1024.0 * 1024.0),
                                      0, 'f', 1));
    } else {
        m_writeValue->setText(QStringLiteral("%1 TB").arg(m_writtenTb, 0, 'f', 1));
        m_writeHint->setText(tr("capacity unknown — bar uses a 1 PiB reference scale"));
    }
    m_writeHint->setToolTip(tip);
}

double DriveCard::endurancePercent(double writtenTb) const
{
    // NVMe exposes no standard TBW field, so estimate the rated endurance from
    // total capacity using a typical consumer TLC/QLC heuristic of ~400 TBW per
    // TiB of capacity. With no capacity info, fall back to a 1 PiB scale.
    const double ratedTbw = estimatedRatedTbw();
    if (ratedTbw <= 0)
        return writtenTb / 1024.0 * 100.0;
    return writtenTb / ratedTbw * 100.0;
}

void DriveCard::applySmart(const SmartLog &log)
{
    if (!log.ok) {
        setPill(tr("Error"), QColor("#e74c3c"));
        applyFrameStyle("#e74c3c");
        m_warnLabel->setText(log.error);
        m_warnLabel->setStyleSheet("color:#e74c3c; font-size:12px;");
        m_warnLabel->show();
        return;
    }

    const QString verdict = log.healthVerdict();
    m_verdict = verdict;
    const QColor color = healthColor(verdict);
    setPill(verdict, color);
    applyFrameStyle(verdict == "OK" ? "#2a2f3a" : color.name());

    // Ring: available spare (invert to "remaining life" style fill).
    m_ring->setValue(log.availableSpare() > 0 ? log.availableSpare() : 0);
    m_ring->setColor(color);

    // Temperature
    const double t = log.temperatureCelsius();
    if (t >= 0) {
        QString colorStyle = "#e8eaf0";
        if (t >= 70)
            colorStyle = "#e74c3c";
        else if (t >= 60)
            colorStyle = "#f39c12";
        m_tempValue->setText(QStringLiteral("<b style='color:%1'>%2 °C</b>")
                                 .arg(colorStyle)
                                 .arg(t, 0, 'f', 1));
    } else {
        m_tempValue->setText("n/a");
    }

    // Life used
    const int used = log.percentageUsed();
    m_lifeValue->setText(used >= 100
                             ? QStringLiteral("<b style='color:#e74c3c'>%1 %</b>").arg(used)
                             : QStringLiteral("%1 %").arg(used));

    // Written vs estimated rated endurance (TBW heuristic, see endurancePercent).
    m_writtenTb = log.dataUnitsWritten() * 512000.0 / 1e12;
    updateWriteLabel();
    m_writeBar->setValue(qBound(0, int(endurancePercent(m_writtenTb)), 100));

    // Power on
    m_powerValue->setText(QStringLiteral("%1 h · %2 power cycles · %3 unsafe shutdowns")
                               .arg(log.powerOnHours())
                               .arg(log.powerCycleCount())
                               .arg(log.unsafeShutdowns()));

    // Warnings / detail
    if (verdict != "OK") {
        m_warnLabel->setText(QStringLiteral("⚠ %1").arg(log.healthDetail()));
        m_warnLabel->setStyleSheet(QStringLiteral("color:%1; font-size:12px;").arg(color.name()));
        m_warnLabel->show();
    } else {
        m_warnLabel->setText(log.healthDetail());
        m_warnLabel->setStyleSheet("color:gray; font-size:12px;");
        m_warnLabel->show();
    }
}