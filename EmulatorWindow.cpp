#include "EmulatorWindow.h"

#include "EmuModbusRtuSerialServer.h"
#include "EmuModbusTcpServer.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QModbusDataUnitMap>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QSignalBlocker>
#include <QComboBox>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QHeaderView>
#include <QVBoxLayout>

namespace {
constexpr int kEmuTableRows = 128;

void initBitTable(QTableWidget *tw, const QString &title) {
    tw->setColumnCount(2);
    tw->setHorizontalHeaderLabels({title, "Значение (0/1)"});
    tw->horizontalHeader()->setStretchLastSection(true);
    tw->verticalHeader()->setVisible(false);
    tw->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    tw->setSelectionBehavior(QAbstractItemView::SelectItems);
}

void initWordTable(QTableWidget *tw, const QString &title) {
    tw->setColumnCount(2);
    tw->setHorizontalHeaderLabels({title, "Значение (0..65535)"});
    tw->horizontalHeader()->setStretchLastSection(true);
    tw->verticalHeader()->setVisible(false);
    tw->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    tw->setSelectionBehavior(QAbstractItemView::SelectItems);
}
}

EmulatorWindow::EmulatorWindow(QWidget *parent) : QMainWindow(parent) {
    emuState_.deviceIdentification[quint8(0)] = QByteArray("Vendor");
    emuState_.deviceIdentification[quint8(1)] = QByteArray("QtEmu");
    emuState_.deviceIdentification[quint8(2)] = QByteArray("1.0.0");
    setupUi();

    connect(startBtn_, &QPushButton::clicked, this, [this]() {
        if (server_ && server_->state() == QModbusDevice::ConnectedState) {
            statusLabel_->setText("Эмулятор уже запущен");
            log("Старт пропущен: сервер уже запущен");
            return;
        }

        destroyServer();
        const bool tcpMode = modeBox_->currentData().toString() == "tcp";
        if (tcpMode) {
            auto *tcp = new EmuModbusTcpServer(&emuState_, this);
            server_ = tcp;
            server_->setConnectionParameter(QModbusDevice::NetworkPortParameter, portBox_->value());
            server_->setConnectionParameter(QModbusDevice::NetworkAddressParameter, QString("0.0.0.0"));
        } else {
            auto *rtu = new EmuModbusRtuSerialServer(&emuState_, this);
            server_ = rtu;
            server_->setConnectionParameter(QModbusDevice::SerialPortNameParameter, comPortBox_->currentText());
            server_->setConnectionParameter(QModbusDevice::SerialBaudRateParameter, 9600);
            server_->setConnectionParameter(QModbusDevice::SerialDataBitsParameter, QSerialPort::Data8);
            server_->setConnectionParameter(QModbusDevice::SerialParityParameter, QSerialPort::NoParity);
            server_->setConnectionParameter(QModbusDevice::SerialStopBitsParameter, QSerialPort::OneStop);
        }

        server_->setServerAddress(slaveBox_->value());
        setupServerMap();
        setupServerSignals();
        updateRegisterValues();

        if (server_->connectDevice()) {
            statusLabel_->setText("Эмулятор запущен");
            if (tcpMode) {
                log(QString("TCP сервер запущен на 0.0.0.0:%1 (slave=%2)").arg(portBox_->value()).arg(slaveBox_->value()));
            } else {
                log(QString("RTU сервер запущен на %1 (slave=%2)").arg(comPortBox_->currentText()).arg(slaveBox_->value()));
            }
        } else {
            statusLabel_->setText("Ошибка запуска");
            QString detail = server_ ? server_->errorString().trimmed() : QString();
            if (detail.isEmpty()) {
                detail = "Неизвестная ошибка";
            }
            log(QString("Ошибка запуска: ") + detail);
        }
    });

    connect(stopBtn_, &QPushButton::clicked, this, [this]() {
        if (server_) {
            server_->disconnectDevice();
        }
        statusLabel_->setText("Эмулятор остановлен");
        log("Сервер остановлен");
    });

    connect(modeBox_, &QComboBox::currentIndexChanged, this, [this](int) {
        const bool tcpMode = modeBox_->currentData().toString() == "tcp";
        portBox_->setEnabled(tcpMode);
        comPortBox_->setEnabled(!tcpMode);
    });

    auto bindEditor = [this](QTableWidget *tw, QModbusDataUnit::RegisterType tableType, bool bitMode) {
        connect(tw, &QTableWidget::cellChanged, this, [this, tw, tableType, bitMode](int row, int column) {
            if (column != 1 || !server_ || row < 0) {
                return;
            }
            auto *item = tw->item(row, column);
            if (!item) {
                return;
            }
            bool ok = false;
            const int value = item->text().toInt(&ok);
            quint16 currentValue = 0;
            server_->data(tableType, quint16(row), &currentValue);
            if (!ok) {
                const QSignalBlocker blocker(tw);
                item->setText(bitMode ? QString::number(currentValue & 1) : QString::number(currentValue));
                return;
            }
            if (bitMode) {
                if (value != 0 && value != 1) {
                    const QSignalBlocker blocker(tw);
                    item->setText(QString::number(currentValue & 1));
                    log(QString("Некорректное битовое значение адреса %1").arg(row));
                    return;
                }
                server_->setData(tableType, quint16(row), quint16(value));
            } else {
                if (value < 0 || value > 65535) {
                    const QSignalBlocker blocker(tw);
                    item->setText(QString::number(currentValue));
                    log(QString("Некорректное значение адреса %1").arg(row));
                    return;
                }
                server_->setData(tableType, quint16(row), quint16(value));
            }
            log(QString("Изменено table=%1 addr=%2").arg(int(tableType)).arg(row));
        });
    };

    bindEditor(holdingTable_, QModbusDataUnit::HoldingRegisters, false);
    bindEditor(inputTable_, QModbusDataUnit::InputRegisters, false);
    bindEditor(coilTable_, QModbusDataUnit::Coils, true);
    bindEditor(discreteTable_, QModbusDataUnit::DiscreteInputs, true);

    connect(exceptionByteSpin_, &QSpinBox::valueChanged, this, [this](int v) { emuState_.exceptionStatusByte = quint8(v); });
    connect(diagnosticRegSpin_, &QSpinBox::valueChanged, this, [this](int v) { emuState_.diagnosticRegister = quint16(v); });
    connect(listenOnlyCheck_, &QCheckBox::toggled, this, [this](bool on) { emuState_.listenOnlyMode = on; });
    connect(serverIdEdit_, &QLineEdit::textChanged, this, [this](const QString &t) { emuState_.reportServerIdText = t; });
    connect(runIndicatorSpin_, &QSpinBox::valueChanged, this, [this](int v) { emuState_.runIndicatorStatus = quint8(v); });

    connect(fileWriteApplyBtn_, &QPushButton::clicked, this, [this]() { applyFileRecordFromUi(); });

    connect(deviceIdTable_, &QTableWidget::cellChanged, this, [this](int row, int column) {
        if (column != 1) {
            return;
        }
        auto *idItem = deviceIdTable_->item(row, 0);
        auto *valItem = deviceIdTable_->item(row, 1);
        if (!idItem || !valItem) {
            return;
        }
        const auto id = quint8(idItem->text().toUInt());
        emuState_.deviceIdentification[id] = valItem->text().toUtf8();
    });

    modeBox_->setCurrentIndex(0);
}

void EmulatorWindow::setupUi() {
    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    auto *top = new QHBoxLayout();

    modeBox_ = new QComboBox(this);
    modeBox_->addItem("TCP", "tcp");
    modeBox_->addItem("RTU", "rtu");

    comPortBox_ = new QComboBox(this);
    for (const auto &port : QSerialPortInfo::availablePorts()) {
        comPortBox_->addItem(port.portName());
    }
    if (comPortBox_->count() == 0) {
        comPortBox_->addItem("COM1");
    }

    portBox_ = new QSpinBox(this);
    portBox_->setRange(1, 65535);
    portBox_->setValue(1502);

    slaveBox_ = new QSpinBox(this);
    slaveBox_->setRange(1, 247);
    slaveBox_->setValue(1);

    startBtn_ = new QPushButton("Старт", this);
    stopBtn_ = new QPushButton("Стоп", this);
    statusLabel_ = new QLabel("Готов", this);

    dataTabs_ = new QTabWidget(this);
    holdingTable_ = new QTableWidget(this);
    inputTable_ = new QTableWidget(this);
    coilTable_ = new QTableWidget(this);
    discreteTable_ = new QTableWidget(this);
    initWordTable(holdingTable_, "Holding №");
    initWordTable(inputTable_, "Input №");
    initBitTable(coilTable_, "Coil №");
    initBitTable(discreteTable_, "Discrete №");

    dataTabs_->addTab(holdingTable_, "Holding");
    dataTabs_->addTab(inputTable_, "Input");
    dataTabs_->addTab(coilTable_, "Coils");
    dataTabs_->addTab(discreteTable_, "Discrete");

    specialTab_ = new QWidget(this);
    auto *spLayout = new QVBoxLayout(specialTab_);
    exceptionByteSpin_ = new QSpinBox(specialTab_);
    exceptionByteSpin_->setRange(0, 255);
    exceptionByteSpin_->setValue(int(emuState_.exceptionStatusByte));
    diagnosticRegSpin_ = new QSpinBox(specialTab_);
    diagnosticRegSpin_->setRange(0, 65535);
    listenOnlyCheck_ = new QCheckBox("Listen only", specialTab_);
    serverIdEdit_ = new QLineEdit(emuState_.reportServerIdText, specialTab_);
    runIndicatorSpin_ = new QSpinBox(specialTab_);
    runIndicatorSpin_->setRange(0, 255);
    runIndicatorSpin_->setValue(0xFF);

    fileWriteFileSpin_ = new QSpinBox(specialTab_);
    fileWriteFileSpin_->setRange(0, 65535);
    fileWriteRecordSpin_ = new QSpinBox(specialTab_);
    fileWriteRecordSpin_->setRange(0, 65535);
    fileWriteValuesEdit_ = new QLineEdit(specialTab_);
    fileWriteValuesEdit_->setPlaceholderText("Слова файла через запятую");
    fileWriteApplyBtn_ = new QPushButton("Записать файл/запись", specialTab_);

    deviceIdTable_ = new QTableWidget(specialTab_);
    deviceIdTable_->setColumnCount(2);
    deviceIdTable_->setHorizontalHeaderLabels({"Object ID", "ASCII значение"});
    deviceIdTable_->setRowCount(4);
    for (int r = 0; r < 4; ++r) {
        auto *idIt = new QTableWidgetItem(QString::number(r));
        idIt->setFlags(idIt->flags() & ~Qt::ItemIsEditable);
        deviceIdTable_->setItem(r, 0, idIt);
        auto *vIt = new QTableWidgetItem(QString::fromUtf8(emuState_.deviceIdentification.value(quint8(r))));
        deviceIdTable_->setItem(r, 1, vIt);
    }
    deviceIdTable_->horizontalHeader()->setStretchLastSection(true);

    spLayout->addWidget(new QLabel("Exception status (0x07), байт"));
    spLayout->addWidget(exceptionByteSpin_);
    spLayout->addWidget(new QLabel("Diagnostic register (0x08 0x0002)"));
    spLayout->addWidget(diagnosticRegSpin_);
    spLayout->addWidget(listenOnlyCheck_);
    spLayout->addWidget(new QLabel("Report Server ID (строка)"));
    spLayout->addWidget(serverIdEdit_);
    spLayout->addWidget(new QLabel("Run indicator (0xFF=ON)"));
    spLayout->addWidget(runIndicatorSpin_);
    spLayout->addWidget(new QLabel("Файл: номер / запись + слова (0x14/0x15)"));
    {
        auto *row = new QHBoxLayout();
        row->addWidget(fileWriteFileSpin_);
        row->addWidget(fileWriteRecordSpin_);
        spLayout->addLayout(row);
    }
    spLayout->addWidget(fileWriteValuesEdit_);
    spLayout->addWidget(fileWriteApplyBtn_);
    spLayout->addWidget(new QLabel("Device Identification (MEI)"));
    spLayout->addWidget(deviceIdTable_);
    dataTabs_->addTab(specialTab_, "Сервисные");

    logView_ = new QPlainTextEdit(this);
    logView_->setReadOnly(true);

    top->addWidget(new QLabel("Режим:"));
    top->addWidget(modeBox_);
    top->addWidget(new QLabel("TCP порт:"));
    top->addWidget(portBox_);
    top->addWidget(new QLabel("COM порт:"));
    top->addWidget(comPortBox_);
    top->addWidget(new QLabel("Узел (slave):"));
    top->addWidget(slaveBox_);
    top->addWidget(startBtn_);
    top->addWidget(stopBtn_);
    top->addStretch(1);

    layout->addLayout(top);
    layout->addWidget(statusLabel_);
    layout->addWidget(dataTabs_, 3);
    layout->addWidget(logView_, 1);
    setCentralWidget(central);
    setWindowTitle("Эмулятор Modbus");
    resize(950, 720);
}

void EmulatorWindow::log(const QString &line) {
    const auto ts = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    logView_->appendPlainText(QString("[%1] %2").arg(ts, line));
}

void EmulatorWindow::applyFileRecordFromUi() {
    QVector<quint16> words;
    for (const QString &p : fileWriteValuesEdit_->text().split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int v = p.trimmed().toInt(&ok);
        if (ok && v >= 0 && v <= 65535) {
            words.push_back(quint16(v));
        }
    }
    const QString key = emuState_.fileKey(quint16(fileWriteFileSpin_->value()), quint16(fileWriteRecordSpin_->value()));
    emuState_.fileRecords.insert(key, words);
    log(QString("Файл %1").arg(key));
}

void EmulatorWindow::updateRegisterValues() {
    if (!server_) {
        return;
    }
    for (int i = 0; i < kEmuTableRows; ++i) {
        server_->setData(QModbusDataUnit::Coils, quint16(i), quint16(i % 2));
        server_->setData(QModbusDataUnit::DiscreteInputs, quint16(i), quint16((i + 1) % 2));
        server_->setData(QModbusDataUnit::InputRegisters, quint16(i), quint16(i + 1000));
        server_->setData(QModbusDataUnit::HoldingRegisters, quint16(i), quint16(0));
    }
    refreshAllTables();
}

void EmulatorWindow::refreshDataTable(QModbusDataUnit::RegisterType tableType, QTableWidget *table) {
    if (!server_ || !table) {
        return;
    }
    const QSignalBlocker blocker(table);
    table->setRowCount(kEmuTableRows);
    for (int i = 0; i < kEmuTableRows; ++i) {
        quint16 value = 0;
        server_->data(tableType, quint16(i), &value);
        auto *addressItem = table->item(i, 0);
        if (!addressItem) {
            addressItem = new QTableWidgetItem();
            addressItem->setFlags(addressItem->flags() & ~Qt::ItemIsEditable);
            table->setItem(i, 0, addressItem);
        }
        addressItem->setText(QString::number(i));

        auto *valueItem = table->item(i, 1);
        if (!valueItem) {
            valueItem = new QTableWidgetItem();
            table->setItem(i, 1, valueItem);
        }
        if (tableType == QModbusDataUnit::Coils || tableType == QModbusDataUnit::DiscreteInputs) {
            valueItem->setText(QString::number(value & 1));
        } else {
            valueItem->setText(QString::number(value));
        }
    }
}

void EmulatorWindow::refreshAllTables() {
    refreshDataTable(QModbusDataUnit::HoldingRegisters, holdingTable_);
    refreshDataTable(QModbusDataUnit::InputRegisters, inputTable_);
    refreshDataTable(QModbusDataUnit::Coils, coilTable_);
    refreshDataTable(QModbusDataUnit::DiscreteInputs, discreteTable_);
}

void EmulatorWindow::setupServerMap() {
    if (!server_) {
        return;
    }
    QModbusDataUnitMap map;
    map.insert(QModbusDataUnit::Coils, QModbusDataUnit(QModbusDataUnit::Coils, 0, kEmuTableRows));
    map.insert(QModbusDataUnit::DiscreteInputs, QModbusDataUnit(QModbusDataUnit::DiscreteInputs, 0, kEmuTableRows));
    map.insert(QModbusDataUnit::InputRegisters, QModbusDataUnit(QModbusDataUnit::InputRegisters, 0, kEmuTableRows));
    map.insert(QModbusDataUnit::HoldingRegisters, QModbusDataUnit(QModbusDataUnit::HoldingRegisters, 0, kEmuTableRows));
    server_->setMap(map);
}

void EmulatorWindow::setupServerSignals() {
    if (!server_) {
        return;
    }
    connect(server_, &QModbusServer::dataWritten, this, [this](QModbusDataUnit::RegisterType table, int address, int size) {
        log(QString("Данные записаны: table=%1 addr=%2 size=%3").arg(int(table)).arg(address).arg(size));
        refreshAllTables();
    });
    connect(server_, &QModbusDevice::errorOccurred, this, [this](QModbusDevice::Error err) {
        if (err == QModbusDevice::NoError || !server_) {
            return;
        }
        QString detail = server_->errorString().trimmed();
        if (detail.isEmpty()) {
            detail = QString("Неизвестная ошибка (code=%1)").arg(static_cast<int>(err));
        }
        log(QString("Ошибка во время работы: ") + detail);
    });
    connect(server_, &QModbusDevice::stateChanged, this, [this](QModbusDevice::State state) {
        if (state == QModbusDevice::ConnectedState) {
            statusLabel_->setText("Эмулятор запущен");
        } else if (state == QModbusDevice::UnconnectedState) {
            statusLabel_->setText("Эмулятор остановлен");
        }
    });
}

void EmulatorWindow::destroyServer() {
    if (!server_) {
        return;
    }
    if (server_->state() == QModbusDevice::ConnectedState) {
        server_->disconnectDevice();
    }
    server_->deleteLater();
    server_ = nullptr;
}
