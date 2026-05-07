#include "MainWindow.h"
#include "LogTextProxyModel.h"
#include "ModbusFunctions.h"
#include "ModbusParsedCommand.h"
#include "DbInterface.h"
#include "EditMessageDialog.h"
#include "ModbusMasterService.h"

#include <QModbusPdu>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QHBoxLayout>
#include <QFile>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QListView>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSerialPortInfo>
#include <QSplitter>
#include <QSpinBox>
#include <QStandardPaths>
#include <QSqlTableModel>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

static const char *kLogTimestampFormat = "yyyy-MM-dd HH:mm:ss";

namespace {

bool isReadPollCommand(QModbusPdu::FunctionCode fn) {
    switch (fn) {
    case QModbusPdu::ReadCoils:
    case QModbusPdu::ReadDiscreteInputs:
    case QModbusPdu::ReadHoldingRegisters:
    case QModbusPdu::ReadInputRegisters:
        return true;
    default:
        return false;
    }
}

void scrollListViewToBottom(QListView *view) {
    if (!view) {
        return;
    }
    QAbstractItemModel *m = view->model();
    if (!m) {
        return;
    }
    const int n = m->rowCount();
    if (n <= 0) {
        return;
    }
    const QModelIndex idx = m->index(n - 1, 0);
    if (idx.isValid()) {
        view->scrollTo(idx, QAbstractItemView::PositionAtBottom);
    }
}

}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent), cache_(new DbInterface()) {
    pollTimer_ = new QTimer(this);
    pollTimer_->setTimerType(Qt::CoarseTimer);
    service_ = new ModbusMasterService(cache_, this);
    setupUi();
    setupMenu();

    const auto appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(appData);
    if (!cache_->init(appData + "/messages.db")) {
        appLog("ОШИБКА: не удалось открыть базу данных кэша");
    }
    logModel_ = cache_->logModel();
    rawProxyModel_->setSourceModel(logModel_);
    exchangeProxyModel_->setSourceModel(logModel_);
    initTestTemplates();
    refreshLogViews();

    if (logModel_) {
        connect(logModel_, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &, int, int) {
            QTimer::singleShot(0, this, [this]() { scrollMessageLogsToBottom(); });
        });
        connect(logModel_, &QAbstractItemModel::modelReset, this, [this]() {
            QTimer::singleShot(0, this, [this]() { scrollMessageLogsToBottom(); });
        });
    }

    connect(service_, &ModbusMasterService::errorMessage, this, &MainWindow::handleServiceError);
    connect(service_, &ModbusMasterService::replyError, this, [this](const QString &e) {
        appLog("Ошибка ответа Modbus: " + e);
    });

    connect(pollTimer_, &QTimer::timeout, this, &MainWindow::onPollTick);
    connect(pollCheck_, &QCheckBox::toggled, this, [this](bool) { updatePollTimerState(); });
    connect(pollIntervalSpin_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int) { updatePollTimerState(); });

    connect(connectBtn_, &QPushButton::clicked, this, &MainWindow::handleConnectClicked);

    connect(sendSelectedCommandBtn_, &QPushButton::clicked, this, [this]() {
        sendCommandByIndex(commandList_->currentRow());
    });
    connect(sendManualCommandBtn_, &QPushButton::clicked, this, [this]() { sendManualCommandViaDialog(); });
    connect(addCommandBtn_, &QPushButton::clicked, this, [this]() { addCommandTemplateViaDialog(); });
    connect(deleteSelectedCommandBtn_, &QPushButton::clicked, this, [this]() { deleteSelectedCommand(); });
    connect(commandList_, &QListWidget::itemDoubleClicked, this, &MainWindow::editCommandByItem);

    connect(refreshPortsBtn_, &QPushButton::clicked, this, [this]() { refreshPorts(); });
    connect(connectionModeBox_, &QComboBox::currentIndexChanged, this, [this](int) {
        const bool tcp = connectionModeBox_->currentData().toString() == "tcp";
        updateConnectionModeControls(tcp);
    });

    refreshPorts();
    connectionModeBox_->setCurrentIndex(0);
}

void MainWindow::setupMenu() {
    menuBar()->clear();
    auto *templatesMenu = menuBar()->addMenu("Шаблоны");
    auto *exportTemplatesAction = templatesMenu->addAction("Экспорт команд (JSON)");
    auto *importTemplatesAction = templatesMenu->addAction("Импорт команд (JSON)");

    auto *databaseMenu = menuBar()->addMenu("База данных");
    auto *exportDbAction = databaseMenu->addAction("Экспорт базы данных (CSV)");
    auto *clearDbAction = databaseMenu->addAction("Очистить базу данных");

    connect(exportTemplatesAction, &QAction::triggered, this, [this]() { exportTemplatesToJson(); });
    connect(importTemplatesAction, &QAction::triggered, this, [this]() { importTemplatesFromJson(); });
    connect(exportDbAction, &QAction::triggered, this, [this]() { exportDatabaseToCsv(); });
    connect(clearDbAction, &QAction::triggered, this, [this]() { clearDatabase(); });
}

void MainWindow::setupUi() {
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    statusLabel_ = new QLabel(this);
    connectionIndicator_ = new QLabel(this);
    connectionIndicator_->setFixedSize(14, 14);
    rawProxyModel_ = new LogTextProxyModel(LogTextProxyModel::Mode::Raw, this);
    exchangeProxyModel_ = new LogTextProxyModel(LogTextProxyModel::Mode::Exchange, this);

    createBottomTabs();
    auto *topControls = createTopControlsWidget();
    auto *mainContent = createMainContentWidget();
    verticalSplitter_ = new QSplitter(Qt::Vertical, this);
    verticalSplitter_->addWidget(mainContent);
    verticalSplitter_->addWidget(bottomTabs_);
    verticalSplitter_->setStretchFactor(0, 3);
    verticalSplitter_->setStretchFactor(1, 2);
    verticalSplitter_->setChildrenCollapsible(false);

    layout->addWidget(topControls);
    layout->addWidget(verticalSplitter_, 1);

    setCentralWidget(central);
    setWindowTitle("Монитор Modbus");
    resize(1250, 820);
    setConnectionState(false, "Не подключено");
}

QWidget *MainWindow::createTopControlsWidget() {
    auto *w = new QWidget(this);
    auto *root = new QVBoxLayout(w);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto *statusRow = new QHBoxLayout();
    statusRow->addWidget(new QLabel("Состояние подключения:", this));
    statusRow->addWidget(connectionIndicator_);
    statusRow->addWidget(statusLabel_, 1);

    auto *topRow = new QHBoxLayout();
    topRow->setAlignment(Qt::AlignLeft);

    connectionModeBox_ = new QComboBox(this);
    connectionModeBox_->addItem("TCP", "tcp");
    connectionModeBox_->addItem("RTU", "rtu");
    portBox_ = new QComboBox(this);
    refreshPortsBtn_ = new QPushButton("Обновить порты", this);
    tcpHostBox_ = new QComboBox(this);
    tcpHostBox_->setEditable(true);
    tcpHostBox_->addItem("127.0.0.1");
    tcpPortBox_ = new QSpinBox(this);
    tcpPortBox_->setRange(1, 65535);
    tcpPortBox_->setValue(1502);
    baudBox_ = new QSpinBox(this);
    baudBox_->setRange(1200, 115200);
    baudBox_->setValue(9600);
    slaveBox_ = new QSpinBox(this);
    slaveBox_->setRange(1, 247);
    slaveBox_->setValue(1);
    connectBtn_ = new QPushButton("Подключиться", this);

    topRow->addWidget(new QLabel("Режим:"));
    topRow->addWidget(connectionModeBox_);
    topRow->addWidget(new QLabel("COM-порт:"));
    topRow->addWidget(portBox_);
    topRow->addWidget(refreshPortsBtn_);
    topRow->addWidget(new QLabel("Хост:"));
    topRow->addWidget(tcpHostBox_);
    topRow->addWidget(new QLabel("TCP-порт:"));
    topRow->addWidget(tcpPortBox_);
    topRow->addWidget(new QLabel("Скорость:"));
    topRow->addWidget(baudBox_);
    topRow->addWidget(new QLabel("Узел (slave):"));
    topRow->addWidget(slaveBox_);
    topRow->addWidget(connectBtn_);
    root->addLayout(statusRow);
    root->addLayout(topRow);
    return w;
}

QWidget *MainWindow::createMainContentWidget() {
    auto *w = new QWidget(this);
    auto *middleRow = new QHBoxLayout(w);
    middleRow->setContentsMargins(0, 0, 0, 0);
    auto *contentSplitter = new QSplitter(Qt::Horizontal, w);

    commandList_ = new QListWidget(this);
    addCommandBtn_ = new QPushButton("Добавить команду", this);
    sendSelectedCommandBtn_ = new QPushButton("Отправить выбранную команду", this);
    sendSelectedCommandBtn_->setEnabled(false);
    sendManualCommandBtn_ = new QPushButton("Отправить команду вручную", this);
    sendManualCommandBtn_->setEnabled(false);
    deleteSelectedCommandBtn_ = new QPushButton("Удалить выбранную команду", this);
    auto *leftWidget = new QWidget(this);
    auto *leftCol = new QVBoxLayout();
    leftCol->setContentsMargins(0, 0, 0, 0);
    leftCol->addWidget(new QLabel("Список команд"));
    leftCol->addWidget(commandList_);
    leftCol->addWidget(addCommandBtn_);
    leftCol->addWidget(deleteSelectedCommandBtn_);
    leftCol->addWidget(sendSelectedCommandBtn_);
    leftCol->addWidget(sendManualCommandBtn_);
    pollCheck_ = new QCheckBox("Опрос последнего чтения (fn 01–04)", this);
    pollIntervalSpin_ = new QSpinBox(this);
    pollIntervalSpin_->setRange(50, 600000);
    pollIntervalSpin_->setValue(1000);
    pollIntervalSpin_->setSuffix(" мс");
    pollIntervalSpin_->setSingleStep(50);
    auto *pollRow = new QHBoxLayout();
    pollRow->addWidget(pollCheck_);
    pollRow->addWidget(new QLabel("Интервал:", this));
    pollRow->addWidget(pollIntervalSpin_);
    leftCol->addLayout(pollRow);
    leftWidget->setLayout(leftCol);

    exchangeLogView_ = new QListView(this);
    exchangeLogView_->setModel(exchangeProxyModel_);
    auto *rightWidget = new QWidget(this);
    auto *rightCol = new QVBoxLayout();
    rightCol->setContentsMargins(0, 0, 0, 0);
    rightCol->addWidget(new QLabel("Лог команд и сообщений"));
    rightCol->addWidget(exchangeLogView_);
    rightWidget->setLayout(rightCol);

    contentSplitter->addWidget(leftWidget);
    contentSplitter->addWidget(rightWidget);
    contentSplitter->setStretchFactor(0, 1);
    contentSplitter->setStretchFactor(1, 2);
    contentSplitter->setChildrenCollapsible(false);

    middleRow->addWidget(contentSplitter);
    return w;
}

void MainWindow::createBottomTabs() {
    connectionLogView_ = new QPlainTextEdit(this);
    connectionLogView_->setReadOnly(true);
    rawLogView_ = new QListView(this);
    rawLogView_->setModel(rawProxyModel_);

    bottomTabs_ = new QTabWidget(this);
    bottomTabs_->addTab(connectionLogView_, "Лог приложения");
    bottomTabs_->addTab(rawLogView_, "Оригинальные кадры");
    bottomTabs_->setMinimumHeight(250);
}

void MainWindow::refreshLogViews() {
    if (!logModel_) {
        return;
    }
    logModel_->select();
    QTimer::singleShot(0, this, [this]() { scrollMessageLogsToBottom(); });
}

void MainWindow::scrollMessageLogsToBottom() {
    scrollListViewToBottom(exchangeLogView_);
    scrollListViewToBottom(rawLogView_);
}

void MainWindow::refreshCommandList() {
    commandList_->clear();
    for (const auto &item : commandTemplates_) {
        commandList_->addItem(QString("%1 | %2").arg(item.name, item.data));
    }
}

void MainWindow::refreshPorts() {
    const auto selected = portBox_->currentText();
    portBox_->clear();
    for (const auto &port : QSerialPortInfo::availablePorts()) {
        portBox_->addItem(port.portName());
    }
    if (!selected.isEmpty()) {
        const auto idx = portBox_->findText(selected);
        if (idx >= 0) {
            portBox_->setCurrentIndex(idx);
        }
    }
}

void MainWindow::updateConnectionModeControls(bool tcpMode) {
    portBox_->setEnabled(!tcpMode);
    refreshPortsBtn_->setEnabled(!tcpMode);
    baudBox_->setEnabled(!tcpMode);
    tcpHostBox_->setEnabled(tcpMode);
    tcpPortBox_->setEnabled(tcpMode);
}

void MainWindow::handleConnectClicked() {
    const auto mode = connectionModeBox_->currentData().toString();
    if (mode == "tcp") {
        service_->setTcpConnection(tcpHostBox_->currentText(), tcpPortBox_->value(), slaveBox_->value());
        appLog(QString("Попытка подключения TCP %1:%2 узел(slave)=%3").arg(tcpHostBox_->currentText()).arg(tcpPortBox_->value()).arg(slaveBox_->value()));
    } else {
        service_->setRtuConnection(portBox_->currentText(), baudBox_->value(), slaveBox_->value());
        appLog(QString("Попытка подключения RTU %1 скорость=%2 узел(slave)=%3").arg(portBox_->currentText()).arg(baudBox_->value()).arg(slaveBox_->value()));
    }
    const bool ok = service_->connectDevice();
    linkUp_ = ok;
    setConnectionState(ok, ok ? "Подключено" : "Не удалось подключиться");
    sendSelectedCommandBtn_->setEnabled(ok);
    sendManualCommandBtn_->setEnabled(ok);
    updatePollTimerState();
    appLog(ok ? "Подключение установлено" : "Не удалось подключиться");
}

void MainWindow::handleServiceError(const QString &error) {
    setConnectionState(false, QString("Ошибка: ") + error);
    appLog(QString("ОШИБКА: ") + error);
}

void MainWindow::exportTemplatesToJson() {
    const QString filePath = QFileDialog::getSaveFileName(this, "Экспорт команд", QString(), "JSON (*.json)");
    if (filePath.isEmpty()) {
        return;
    }

    QJsonArray commandsArray;
    for (const auto &cmd : commandTemplates_) {
        QJsonObject obj;
        obj["name"] = cmd.name;
        obj["description"] = cmd.description;
        obj["data"] = cmd.data;
        commandsArray.append(obj);
    }

    QJsonObject root;
    root["commands"] = commandsArray;

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, "Ошибка", "Не удалось сохранить файл JSON.");
        return;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.close();
    appLog(QString("Команды экспортированы: ") + filePath);
}

void MainWindow::importTemplatesFromJson() {
    const QString filePath = QFileDialog::getOpenFileName(this, "Импорт команд", QString(), "JSON (*.json)");
    if (filePath.isEmpty()) {
        return;
    }

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Ошибка", "Не удалось открыть файл JSON.");
        return;
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        QMessageBox::warning(this, "Ошибка", "Некорректный формат JSON.");
        return;
    }

    const QJsonObject root = doc.object();
    const QJsonArray commandsArray = root.value("commands").toArray();

    commandTemplates_.clear();

    for (const auto &entry : commandsArray) {
        const QJsonObject obj = entry.toObject();
        commandTemplates_.push_back({
            obj.value("name").toString(),
            obj.value("description").toString(),
            obj.value("data").toString()
        });
    }

    refreshCommandList();
    appLog(QString("Команды импортированы: ") + filePath);
}

void MainWindow::exportDatabaseToCsv() {
    const QString filePath = QFileDialog::getSaveFileName(this, "Экспорт базы данных", QString(), "CSV (*.csv)");
    if (filePath.isEmpty()) {
        return;
    }

    if (!cache_->exportToCsv(filePath)) {
        QMessageBox::warning(this, "Ошибка", "Не удалось сохранить файл CSV.");
        return;
    }
    appLog(QString("База данных экспортирована в CSV: ") + filePath);
}

void MainWindow::clearDatabase() {
    const auto answer = QMessageBox::question(
        this,
        "Очистка базы данных",
        "Удалить все записи из базы данных логов?",
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No
    );
    if (answer != QMessageBox::Yes) {
        return;
    }

    if (!cache_->clearAll()) {
        QMessageBox::warning(this, "Ошибка", "Не удалось очистить базу данных.");
        return;
    }

    refreshLogViews();
    appLog("База данных очищена");
}

void MainWindow::addCommandTemplateViaDialog() {
    EditMessageDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    if (dlg.templateName().isEmpty() || dlg.templateData().isEmpty()) {
        statusLabel_->setText("Команда не добавлена: пустые поля");
        return;
    }
    commandTemplates_.push_back({dlg.templateName(), dlg.templateDescription(), dlg.templateData()});
    refreshCommandList();
    appLog(QString("Добавлен шаблон команды: %1").arg(dlg.templateName()));
}

void MainWindow::sendCommandByIndex(int index) {
    if (index < 0 || index >= commandTemplates_.size()) {
        return;
    }
    executeCommandTemplateData(commandTemplates_[index].data);
}

void MainWindow::sendManualCommandViaDialog() {
    EditMessageDialog dlg(this, false);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    if (!executeCommandTemplateData(dlg.templateData())) {
        return;
    }
    appLog("Отправлена команда вручную");
}

bool MainWindow::executeCommandTemplateData(const QString &data) {
    ModbusParsedCommand cmd;
    if (!parseModbusCommandTemplate(data, &cmd)) {
        appLog(cmd.parseError.isEmpty() ? "Ошибка разбора шаблона команды" : cmd.parseError);
        return false;
    }
    if (isReadPollCommand(cmd.fn)) {
        lastPollTemplateData_ = data;
        updatePollTimerState();
    }
    service_->executeParsed(cmd);
    return true;
}

void MainWindow::deleteSelectedCommand() {
    const int idx = commandList_->currentRow();
    if (idx < 0 || idx >= commandTemplates_.size()) {
        return;
    }
    const auto name = commandTemplates_[idx].name;
    commandTemplates_.removeAt(idx);
    refreshCommandList();
    appLog(QString("Удален шаблон команды: %1").arg(name));
}

void MainWindow::editCommandByItem(QListWidgetItem *item) {
    if (!item || !commandList_) {
        return;
    }
    const int index = commandList_->row(item);
    if (index < 0 || index >= commandTemplates_.size()) {
        return;
    }
    auto &cmd = commandTemplates_[index];
    EditMessageDialog dlg(this);
    dlg.setTemplateFields(cmd.name, cmd.description, cmd.data);
    if (dlg.exec() != QDialog::Accepted) {
        return;
    }
    cmd.name = dlg.templateName();
    cmd.description = dlg.templateDescription();
    cmd.data = dlg.templateData();
    refreshCommandList();
    appLog(QString("Изменен шаблон команды: %1").arg(cmd.name));
}

void MainWindow::initTestTemplates() {
    if (!commandTemplates_.isEmpty()) {
        return;
    }
    commandTemplates_ = {
        {"01 Read Coils", "Пример чтения битов", "fn=0x01;start=0;count=8"},
        {"02 Read Discrete Inputs", "Пример чтения дискретных входов", "fn=0x02;start=0;count=8"},
        {"03 Read Holding Registers", "Пример чтения holding-регистров", "fn=0x03;start=0;count=4"},
        {"04 Read Input Registers", "Пример чтения input-регистров", "fn=0x04;start=0;count=4"},
        {"05 Write Single Coil", "Пример записи одного бита", "fn=0x05;start=1;values=1"},
        {"06 Write Single Register", "Пример записи одного регистра", "fn=0x06;start=1;values=123"},
        {"07 Read Exception Status", "Специальная функция", "fn=0x07"},
        {"08 Diagnostics", "Подфункция + опционально hex полезная нагрузка", "fn=0x08;diagsub=0x0000"},
        {"11 Get Comm Event Counter", "", "fn=0x0B"},
        {"12 Get Comm Event Log", "", "fn=0x0C"},
        {"15 Write Multiple Coils", "Пример записи нескольких битов", "fn=0x0F;start=2;values=1,0,1,0"},
        {"16 Write Multiple Registers", "Пример записи нескольких регистров", "fn=0x10;start=2;values=10,20,30,40"},
        {"17 Report Server ID", "", "fn=0x11"},
        {"20 Read File Record", "fileread=file,record,length (регистры слов)", "fn=0x14;fileread=0,0,4"},
        {"21 Write File Record", "filewrite=file,record + count + values", "fn=0x15;filewrite=0,1;count=2;values=100,101"},
        {"22 Mask Write Register", "maskAnd / maskOr", "fn=0x16;start=5;maskand=0x00FF;maskor=0x0100"},
        {"23 Read/Write Multiple Registers", "read и write участки", "fn=0x17;readstart=0;readcount=2;writestart=10;writevalues=3,4"},
        {"24 Read FIFO Queue", "Адрес указателя FIFO — start", "fn=0x18;start=0"},
        {"43 MEI Read Device ID", "mei / readDeviceId / objectId", "fn=0x2B;meitype=0x0E;readdevid=1;objectid=0"}
    };
    refreshCommandList();
    appLog("Загружены тестовые команды");
}

void MainWindow::appLog(const QString &line) {
    const auto ts = QDateTime::currentDateTime().toString(kLogTimestampFormat);
    connectionLogView_->appendPlainText(QString("[%1] %2").arg(ts, line));
    if (QScrollBar *sb = connectionLogView_->verticalScrollBar()) {
        sb->setValue(sb->maximum());
    }
}

void MainWindow::setConnectionState(bool connected, const QString &statusText) {
    statusLabel_->setText(statusText);
    const QString color = connected ? "#2E7D32" : "#C62828";
    connectionIndicator_->setStyleSheet(QString("background-color: %1; border-radius: 7px;").arg(color));
}

void MainWindow::onPollTick() {
    if (!linkUp_ || lastPollTemplateData_.isEmpty()) {
        return;
    }
    ModbusParsedCommand cmd;
    if (!parseModbusCommandTemplate(lastPollTemplateData_, &cmd) || !isReadPollCommand(cmd.fn)) {
        pollTimer_->stop();
        return;
    }
    service_->executeParsed(cmd);
}

void MainWindow::updatePollTimerState() {
    if (!pollTimer_ || !pollCheck_ || !pollIntervalSpin_) {
        return;
    }
    const bool run = linkUp_ && pollCheck_->isChecked() && !lastPollTemplateData_.isEmpty();
    if (run) {
        const int ms = qMax(50, pollIntervalSpin_->value());
        pollTimer_->setInterval(ms);
        if (!pollTimer_->isActive()) {
            pollTimer_->start();
        }
    } else {
        pollTimer_->stop();
    }
}
