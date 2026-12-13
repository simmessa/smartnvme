#pragma once

#include "nvme.h"

#include <QMainWindow>
#include <QMap>
#include <QSystemTrayIcon>

class QAction;
class QCheckBox;
class QComboBox;
class QDriveHistoryStore;
class DriveCard;
class QLabel;
class QMenu;
class QScrollArea;
class QTimer;
class QVBoxLayout;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *) override;

private slots:
    void refresh();
    void onIntervalChanged(int index);
    void onSudoToggled(bool on);
    void onTrayActivated(QSystemTrayIcon::ActivationReason reason);
    void setCustomInterval();

private:
    void buildUi();
    void buildTray();
    void setBusy(bool busy);
    void showDrives(const QList<NvmeDrive> &drives, const QString &error);
    void rebuildCards(const QList<NvmeDrive> &drives);
    void updateTrayState();
    void applyInterval();
    void toggleMainWindow();

    NvmeClient *m_client = nullptr;

    // Dashboard
    QScrollArea *m_scroll = nullptr;
    QWidget *m_cardsHost = nullptr;
    QVBoxLayout *m_cardsLayout = nullptr;
    QLabel *m_messageLabel = nullptr;
    QMap<QString, DriveCard *> m_cards;

    // Per-drive temperature history for the sparkline
    QMap<QString, QList<double>> m_tempHistory;

    // Toolbar
    QComboBox *m_intervalCombo = nullptr;
    QCheckBox *m_sudoCheck = nullptr;
    QAction *m_sudoTrayAction = nullptr;
    QLabel *m_statusLabel = nullptr;

    // Refresh timer & settings
    QTimer *m_timer = nullptr;
    QTimer *m_geometryTimer = nullptr;
    int m_intervalIndex = 2; // default: 30 s

    // Tray
    QSystemTrayIcon *m_tray = nullptr;
    QMenu *m_trayMenu = nullptr;
    QList<NvmeDrive> m_lastDrives;
    QString m_lastError;

    bool m_busy = false;
    bool m_quitting = false;
};