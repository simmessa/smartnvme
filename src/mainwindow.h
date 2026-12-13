#pragma once

#include "nvme.h"

#include <QMainWindow>
#include <QProcess>

class QListWidget;
class QListWidgetItem;
class QTextEdit;
class QPushButton;
class QCheckBox;
class QLabel;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private slots:
    void refresh();
    void onDriveSelected();
    void setBusy(bool busy);

private:
    void populateDrives(const QList<NvmeDrive> &drives, const QString &error);
    void showSmartLog(const QString &hostPath, const SmartLog &log);
    static QString humanBytes(qint64 bytes);

    NvmeClient *m_client;
    QListWidget *m_driveList;
    QTextEdit *m_details;
    QPushButton *m_refreshButton;
    QCheckBox *m_sudoCheck;
    QLabel *m_statusLabel;

    QList<NvmeDrive> m_drives;
    bool m_busy = false;
};