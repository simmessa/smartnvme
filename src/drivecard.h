#pragma once

#include <QColor>
#include <QFrame>
#include <QList>
#include <QWidget>

#include "nvme.h"

class QLabel;
class QProgressBar;

// Color for a health verdict string ("OK" / "Caution" / "Critical" / other).
QColor healthColor(const QString &verdict);

// Circular gauge showing a percentage (used for available spare).
class HealthRing : public QWidget {
    Q_OBJECT
public:
    explicit HealthRing(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {96, 96}; }

    void setValue(int percent);
    void setColor(const QColor &color);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    int m_value = 0;
    QColor m_color = QColor("#2ecc71");
};

// Small temperature history sparkline.
class TempSparkline : public QWidget {
    Q_OBJECT
public:
    explicit TempSparkline(QWidget *parent = nullptr);
    QSize sizeHint() const override { return {180, 34}; }

    void setData(const QList<double> &celsius);

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QList<double> m_data;
};

// One drive's health card for the dashboard.
class DriveCard : public QFrame {
    Q_OBJECT
public:
    explicit DriveCard(const NvmeDrive &drive, QWidget *parent = nullptr);

    void applySmart(const SmartLog &log);
    void setTemperatureHistory(const QList<double> &celsius);

    QString lastVerdict() const { return m_verdict; }

    QString hostPath() const { return m_hostPath; }

private:
    void setPill(const QString &text, const QColor &bg);
    void applyFrameStyle(const QString &borderColor);

    QString m_hostPath;
    HealthRing *m_ring = nullptr;
    TempSparkline *m_spark = nullptr;
    QLabel *m_statusPill = nullptr;
    QLabel *m_tempValue = nullptr;
    QLabel *m_lifeValue = nullptr;
    QLabel *m_writeValue = nullptr;
    QLabel *m_powerValue = nullptr;
    QLabel *m_warnLabel = nullptr;
    QProgressBar *m_writeBar = nullptr;
    QString m_verdict;
};