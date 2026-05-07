#pragma once
#include <QMainWindow>
class QComboBox; class QLabel; class QPlainTextEdit; class QSpinBox; class QPushButton; class QListWidget; class QTabWidget; class QSplitter; class QWidget; class QListView;
class QTimer; class QCheckBox;
class QSqlTableModel;
class QListWidgetItem;
class ModbusMasterService; class DbInterface;
class LogTextProxyModel;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

private:
    void setupUi();
    void setupMenu();
    void handleConnectClicked();
    void handleServiceError(const QString &error);
    QWidget *createTopControlsWidget();
    QWidget *createMainContentWidget();
    void createBottomTabs();
    void refreshLogViews();
    void refreshCommandList();
    void refreshPorts();
    void updateConnectionModeControls(bool tcpMode);
    void exportTemplatesToJson();
    void importTemplatesFromJson();
    void exportDatabaseToCsv();
    void clearDatabase();
    void addCommandTemplateViaDialog();
    void deleteSelectedCommand();
    void sendCommandByIndex(int index);
    void sendManualCommandViaDialog();
    bool executeCommandTemplateData(const QString &data);
    void editCommandByItem(QListWidgetItem *item);
    void setConnectionState(bool connected, const QString &statusText);
    void appLog(const QString &line);
    void initTestTemplates();
    void onPollTick();
    void updatePollTimerState();
    void scrollMessageLogsToBottom();

    struct MessageTemplate {
        QString name;
        QString description;
        QString data;
    };

    QTimer *pollTimer_{};
    QCheckBox *pollCheck_{};
    QSpinBox *pollIntervalSpin_{};
    QString lastPollTemplateData_;
    bool linkUp_{false};

    QComboBox *connectionModeBox_{}; QComboBox *portBox_{}; QSpinBox *baudBox_{}; QSpinBox *slaveBox_{}; QComboBox *tcpHostBox_{}; QSpinBox *tcpPortBox_{};
    QLabel *statusLabel_{}; QLabel *connectionIndicator_{}; QPushButton *connectBtn_{}; QPushButton *addCommandBtn_{}; QPushButton *sendSelectedCommandBtn_{}; QPushButton *sendManualCommandBtn_{}; QPushButton *deleteSelectedCommandBtn_{};
    QPushButton *refreshPortsBtn_{};

    QListWidget *commandList_{};
    QListView *exchangeLogView_{};

    QTabWidget *bottomTabs_{};
    QPlainTextEdit *connectionLogView_{};
    QListView *rawLogView_{};
    QSplitter *verticalSplitter_{};
    QSqlTableModel *logModel_{};
    LogTextProxyModel *rawProxyModel_{};
    LogTextProxyModel *exchangeProxyModel_{};

    QList<MessageTemplate> commandTemplates_;

    ModbusMasterService *service_{}; DbInterface *cache_{};
};
