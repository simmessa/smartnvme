#include "mainwindow.h"

#include <QApplication>

static const char *kDarkTheme = R"(
QWidget#central, QScrollArea, #cardsHost { background: #0f1115; }
QMainWindow { background: #0f1115; }
QLabel { color: #e8eaf0; }
QStatusBar { background: #0f1115; color: #8b93a5; }
QStatusBar QLabel { color: #8b93a5; }
QComboBox, QToolButton {
    background: #1e222b; color: #e8eaf0;
    border: 1px solid #2a2f3a; border-radius: 7px; padding: 4px 10px;
}
QComboBox:hover, QToolButton:hover { border-color: #4f8cff; }
QComboBox::drop-down { border: none; width: 18px; }
QComboBox QAbstractItemView {
    background: #1e222b; color: #e8eaf0;
    border: 1px solid #2a2f3a; selection-background-color: #2a2f3a;
}
QCheckBox { color: #8b93a5; spacing: 5px; }
QScrollBar:vertical { background: #0f1115; width: 10px; margin: 0; }
QScrollBar::handle:vertical { background: #2a2f3a; border-radius: 5px; min-height: 30px; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
QToolTip { background: #1e222b; color: #e8eaf0; border: 1px solid #2a2f3a; }
)";

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName("SmartNVMe");
    app.setOrganizationName("SmartNVMe");
    app.setApplicationDisplayName("SmartNVMe");
    app.setStyleSheet(QString::fromUtf8(kDarkTheme));

    // Dark base palette so palette()-based painting (custom widgets) matches.
    QPalette pal;
    pal.setColor(QPalette::Window, QColor("#0f1115"));
    pal.setColor(QPalette::Base, QColor("#171a21"));
    pal.setColor(QPalette::AlternateBase, QColor("#1e222b"));
    pal.setColor(QPalette::Text, QColor("#e8eaf0"));
    pal.setColor(QPalette::Button, QColor("#1e222b"));
    pal.setColor(QPalette::ButtonText, QColor("#e8eaf0"));
    pal.setColor(QPalette::Highlight, QColor("#4f8cff"));
    pal.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    pal.setColor(QPalette::PlaceholderText, QColor("#8b93a5"));
    app.setPalette(pal);

    MainWindow w;
    w.show();
    return app.exec();
}