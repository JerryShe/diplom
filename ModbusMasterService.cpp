#include "ModbusMasterService.h"
#include "DbInterface.h"
#include "LogDecoder.h"
#include "ModbusFunctions.h"

#include <QDataStream>
#include <QDateTime>
#include <QIODevice>
#include <QModbusDataUnit>
#include <QModbusPdu>
#include <QModbusReply>
#include <QModbusRequest>
#include <QModbusResponse>
#include <QSerialPort>
#include <QVariant>

static const char *kLogTimestampFormat = "yyyy-MM-dd HH:mm:ss";

static void appendU16Be(QByteArray *b, quint16 v) {
    b->append(char((v >> 8) & 0xFF));
    b->append(char(v & 0xFF));
}

// Qt Serial Bus для ответа-исключения выставляет ProtocolError до пользовательской обработки;
// валидный exception PDU — штатный ответ устройства, не сбой канала.
static bool isValidModbusExceptionReply(const QModbusReply *reply) {
    if (!reply || reply->error() == QModbusDevice::NoError) {
        return false;
    }
    const QModbusResponse pdu = reply->rawResult();
    return pdu.isValid() && pdu.isException();
}

static QByteArray buildReadFifoPointerPdu(quint16 fifoPointerRegister) {
    QByteArray body;
    QDataStream ds(&body, QIODevice::WriteOnly);
    ds.setByteOrder(QDataStream::BigEndian);
    ds << fifoPointerRegister;
    return body;
}

static QByteArray buildReadFileSubPdu(const ModbusParsedCommand &c) {
    QByteArray sub;
    {
        QDataStream ds(&sub, QIODevice::WriteOnly);
        ds.setByteOrder(QDataStream::BigEndian);
        ds << quint8(FileRecordReferenceType) << c.fileread_file << c.fileread_record << c.fileread_length;
    }
    QByteArray pdu;
    pdu.append(quint8(sub.size()));
    pdu.append(sub);
    return pdu;
}

static QByteArray buildWriteFileSubPdu(const ModbusParsedCommand &c) {
    const int n = c.values.size();
    QByteArray sub;
    {
        QDataStream ds(&sub, QIODevice::WriteOnly);
        ds.setByteOrder(QDataStream::BigEndian);
        ds << quint8(FileRecordReferenceType) << c.filewrite_file << c.filewrite_record << quint16(n) << quint8(n * 2);
        for (quint16 v : c.values) {
            ds << v;
        }
    }
    QByteArray pdu;
    pdu.append(quint8(sub.size()));
    pdu.append(sub);
    return pdu;
}

ModbusMasterService::ModbusMasterService(DbInterface *dbInterface, QObject *parent) : QObject(parent), dbInterface_(dbInterface) {
    connect(&rtuClient_, &QModbusClient::errorOccurred, this, [this](QModbusDevice::Error) {
        emit errorMessage(rtuClient_.errorString());
    });
    connect(&tcpClient_, &QModbusClient::errorOccurred, this, [this](QModbusDevice::Error) {
        emit errorMessage(tcpClient_.errorString());
    });
}

void ModbusMasterService::logRawAdu(const QByteArray &frame, bool isRequest) {
    if (!dbInterface_) {
        emit errorMessage("База данных не инициализирована в сервисе");
        return;
    }
    LogEntry entry;
    entry.timestamp = QDateTime::currentDateTime().toString(kLogTimestampFormat);
    entry.direction = isRequest ? "TX" : "RX";
    entry.rawHex = LogDecoder::bytesToHex(frame);
    entry.decoded = LogDecoder::decodeModbusRtuFrame(frame, isRequest);
    if (!dbInterface_->insert(entry)) {
        emit errorMessage("Не удалось записать кадр в БД");
    }
}

void ModbusMasterService::logAduPdu(const QModbusPdu &pdu, bool isRequest) {
    QByteArray frame;
    frame.append(char(slaveId_));
    frame.append(char(quint8(quint16(pdu.functionCode()) & 0xFF)));
    frame.append(pdu.data());
    frame.append(char(0));
    frame.append(char(0));
    logRawAdu(frame, isRequest);
}

void ModbusMasterService::setRtuConnection(const QString &portName, int baudRate, int slaveId) {
    slaveId_ = slaveId;
    activeClient_ = &rtuClient_;
    rtuClient_.setConnectionParameter(QModbusDevice::SerialPortNameParameter, QVariant(portName));
    rtuClient_.setConnectionParameter(QModbusDevice::SerialBaudRateParameter, QVariant(baudRate));
    rtuClient_.setConnectionParameter(QModbusDevice::SerialDataBitsParameter, QVariant::fromValue(QSerialPort::Data8));
    rtuClient_.setConnectionParameter(QModbusDevice::SerialParityParameter, QVariant::fromValue(QSerialPort::NoParity));
    rtuClient_.setConnectionParameter(QModbusDevice::SerialStopBitsParameter, QVariant::fromValue(QSerialPort::OneStop));
    rtuClient_.setTimeout(2000);
    rtuClient_.setNumberOfRetries(2);
}

void ModbusMasterService::setTcpConnection(const QString &host, int port, int slaveId) {
    slaveId_ = slaveId;
    activeClient_ = &tcpClient_;
    tcpClient_.setConnectionParameter(QModbusDevice::NetworkAddressParameter, QVariant(host));
    tcpClient_.setConnectionParameter(QModbusDevice::NetworkPortParameter, QVariant(port));
    tcpClient_.setTimeout(2000);
    tcpClient_.setNumberOfRetries(2);
}

bool ModbusMasterService::connectDevice() {
    if (!activeClient_) {
        emit errorMessage("Режим подключения не настроен");
        return false;
    }
    return activeClient_->connectDevice();
}

void ModbusMasterService::disconnectDevice() {
    if (activeClient_) {
        activeClient_->disconnectDevice();
    }
}

void ModbusMasterService::executeLegacy(QModbusPdu::FunctionCode functionCode, int startAddress, int count, const QVector<quint16> &values) {
    ModbusParsedCommand c;
    c.fn = functionCode;
    c.startAddr = startAddress;
    c.count = count;
    c.values = values;
    executeParsed(c);
}

void ModbusMasterService::executeParsed(const ModbusParsedCommand &command) {
    if (!activeClient_) {
        emit errorMessage("Режим подключения не настроен");
        return;
    }
    if (!codeIsExplicitlyImplemented(command.fn)) {
        emit errorMessage("Неподдерживаемая функция Modbus");
        return;
    }

    const auto sendRaw = [this](const QModbusRequest &req) {
        logAduPdu(req, true);
        if (auto *reply = activeClient_->sendRawRequest(req, slaveId_)) {
            QObject::connect(reply, &QModbusReply::finished, this, [this, reply]() {
                const QModbusResponse pdu = reply->rawResult();
                if (pdu.isValid()) {
                    logAduPdu(pdu, false);
                }
                if (reply->error() != QModbusDevice::NoError && !isValidModbusExceptionReply(reply)) {
                    emit replyError(reply->errorString());
                }
                reply->deleteLater();
            });
        } else {
            emit errorMessage("Не удалось отправить Modbus-запрос");
        }
    };

    switch (command.fn) {
    case QModbusPdu::ReadCoils:
    case QModbusPdu::ReadDiscreteInputs:
    case QModbusPdu::ReadHoldingRegisters:
    case QModbusPdu::ReadInputRegisters: {
        if (command.count <= 0) {
            emit errorMessage("Некорректный count для функции чтения");
            return;
        }
        QModbusDataUnit::RegisterType type = QModbusDataUnit::HoldingRegisters;
        QModbusPdu::FunctionCode fc = QModbusPdu::ReadHoldingRegisters;
        if (command.fn == QModbusPdu::ReadCoils) {
            type = QModbusDataUnit::Coils;
            fc = QModbusPdu::ReadCoils;
        } else if (command.fn == QModbusPdu::ReadDiscreteInputs) {
            type = QModbusDataUnit::DiscreteInputs;
            fc = QModbusPdu::ReadDiscreteInputs;
        } else if (command.fn == QModbusPdu::ReadInputRegisters) {
            type = QModbusDataUnit::InputRegisters;
            fc = QModbusPdu::ReadInputRegisters;
        }
        QModbusRequest req(fc, quint16(command.startAddr), quint16(command.count));
        logAduPdu(req, true);
        QModbusDataUnit du(type, command.startAddr, quint16(command.count));
        if (auto *reply = activeClient_->sendReadRequest(du, slaveId_)) {
            QObject::connect(reply, &QModbusReply::finished, this, [this, reply, command]() {
                if (reply->error() != QModbusDevice::NoError) {
                    if (isValidModbusExceptionReply(reply)) {
                        logAduPdu(reply->rawResult(), false);
                    } else {
                        emit replyError(reply->errorString());
                    }
                    reply->deleteLater();
                    return;
                }
                const auto unit = reply->result();
                QByteArray pduData;
                if (command.fn == QModbusPdu::ReadCoils || command.fn == QModbusPdu::ReadDiscreteInputs) {
                    const int byteCount = (int(unit.valueCount()) + 7) / 8;
                    pduData.append(char(byteCount));
                    for (int b = 0; b < byteCount; ++b) {
                        quint8 packed = 0;
                        for (int bit = 0; bit < 8; ++bit) {
                            const int idx = b * 8 + bit;
                            if (idx < int(unit.valueCount()) && unit.value(idx)) {
                                packed |= quint8(1 << bit);
                            }
                        }
                        pduData.append(char(packed));
                    }
                } else {
                    pduData.append(char(int(unit.valueCount() * 2)));
                    for (uint i = 0; i < unit.valueCount(); ++i) {
                        const auto v = unit.value(i);
                        appendU16Be(&pduData, v);
                    }
                }
                const QModbusResponse resp(command.fn, pduData);
                logAduPdu(resp, false);
                reply->deleteLater();
            });
        } else {
            emit errorMessage("Не удалось отправить Modbus-запрос чтения");
        }
        return;
    }
    case QModbusPdu::WriteSingleCoil:
    case QModbusPdu::WriteSingleRegister:
    case QModbusPdu::WriteMultipleCoils:
    case QModbusPdu::WriteMultipleRegisters: {
        if (command.values.isEmpty()) {
            emit errorMessage("Для функции записи не переданы values");
            return;
        }
        if ((command.fn == QModbusPdu::WriteSingleCoil || command.fn == QModbusPdu::WriteSingleRegister)
            && command.values.size() != 1) {
            emit errorMessage("Для одиночной записи требуется ровно одно значение");
            return;
        }
        QModbusDataUnit::RegisterType type = QModbusDataUnit::HoldingRegisters;
        QModbusPdu::FunctionCode fc = QModbusPdu::WriteMultipleRegisters;
        if (command.fn == QModbusPdu::WriteSingleCoil) {
            type = QModbusDataUnit::Coils;
            fc = QModbusPdu::WriteSingleCoil;
        } else if (command.fn == QModbusPdu::WriteSingleRegister) {
            fc = QModbusPdu::WriteSingleRegister;
        } else if (command.fn == QModbusPdu::WriteMultipleCoils) {
            type = QModbusDataUnit::Coils;
            fc = QModbusPdu::WriteMultipleCoils;
        } else {
            fc = QModbusPdu::WriteMultipleRegisters;
        }

        if (command.fn == QModbusPdu::WriteSingleCoil) {
            const quint16 coilPdu =
                (command.values.size() >= 1 && command.values[0] == 1) ? quint16(0xFF00) : quint16(0x0000);
            QModbusRequest req(fc, quint16(command.startAddr), coilPdu);
            logAduPdu(req, true);
        } else if (command.fn == QModbusPdu::WriteSingleRegister) {
            QModbusRequest req(fc, quint16(command.startAddr), command.values[0]);
            logAduPdu(req, true);
        } else {
            QModbusRequest req(fc, quint16(command.startAddr), quint16(command.values.size()), command.values);
            logAduPdu(req, true);
        }

        QModbusDataUnit du(type, command.startAddr, quint16(command.values.size()));
        for (int i = 0; i < command.values.size(); ++i) {
            du.setValue(i, command.values[i]);
        }
        if (auto *reply = activeClient_->sendWriteRequest(du, slaveId_)) {
            QObject::connect(reply, &QModbusReply::finished, this, [this, reply]() {
                if (reply->error() != QModbusDevice::NoError) {
                    if (isValidModbusExceptionReply(reply)) {
                        logAduPdu(reply->rawResult(), false);
                    } else {
                        emit replyError(reply->errorString());
                    }
                    reply->deleteLater();
                    return;
                }
                logAduPdu(reply->rawResult(), false);
                reply->deleteLater();
            });
        } else {
            emit errorMessage("Не удалось отправить Modbus-запрос записи");
        }
        return;
    }
    case QModbusPdu::ReadExceptionStatus:
        sendRaw(QModbusRequest(QModbusPdu::ReadExceptionStatus));
        return;
    case QModbusPdu::Diagnostics: {
        QByteArray body;
        {
            QDataStream ds(&body, QIODevice::WriteOnly);
            ds.setByteOrder(QDataStream::BigEndian);
            ds << quint16(command.diagSubFn);
        }
        body.append(command.diagData);
        sendRaw(QModbusRequest(QModbusPdu::Diagnostics, body));
        return;
    }
    case QModbusPdu::GetCommEventCounter:
        sendRaw(QModbusRequest(QModbusPdu::GetCommEventCounter));
        return;
    case QModbusPdu::GetCommEventLog:
        sendRaw(QModbusRequest(QModbusPdu::GetCommEventLog));
        return;
    case QModbusPdu::ReportServerId:
        sendRaw(QModbusRequest(QModbusPdu::ReportServerId));
        return;
    case QModbusPdu::ReadFileRecord:
        sendRaw(QModbusRequest(QModbusPdu::ReadFileRecord, buildReadFileSubPdu(command)));
        return;
    case QModbusPdu::WriteFileRecord:
        sendRaw(QModbusRequest(QModbusPdu::WriteFileRecord, buildWriteFileSubPdu(command)));
        return;
    case QModbusPdu::MaskWriteRegister:
        sendRaw(QModbusRequest(QModbusPdu::MaskWriteRegister, quint16(command.startAddr), command.maskAnd, command.maskOr));
        return;
    case QModbusPdu::ReadFifoQueue:
        sendRaw(QModbusRequest(QModbusPdu::ReadFifoQueue, buildReadFifoPointerPdu(quint16(command.startAddr))));
        return;
    case QModbusPdu::EncapsulatedInterfaceTransport: {
        QByteArray mei;
        mei.append(char(quint32(command.meiType) & 0xFF));
        mei.append(char(quint32(command.readDeviceId) & 0xFF));
        mei.append(char(quint32(command.objectId) & 0xFF));
        sendRaw(QModbusRequest(QModbusPdu::EncapsulatedInterfaceTransport, mei));
        return;
    }
    case QModbusPdu::ReadWriteMultipleRegisters: {
        QModbusDataUnit read(QModbusDataUnit::HoldingRegisters, command.readAddr, quint16(command.readCount));
        QModbusDataUnit write(QModbusDataUnit::HoldingRegisters, command.startAddr, quint16(command.values.size()));
        for (int i = 0; i < command.values.size(); ++i) {
            write.setValue(i, command.values[i]);
        }
        QByteArray reqBody;
        {
            QDataStream ds(&reqBody, QIODevice::WriteOnly);
            ds.setByteOrder(QDataStream::BigEndian);
            ds << quint16(read.startAddress()) << quint16(read.valueCount()) << quint16(write.startAddress()) << quint16(write.valueCount())
                << quint8(write.valueCount() * 2);
            for (uint i = 0; i < write.valueCount(); ++i) {
                ds << quint16(write.value(i));
            }
        }
        const QModbusRequest reqPdu(QModbusPdu::ReadWriteMultipleRegisters, reqBody);
        logAduPdu(reqPdu, true);
        if (auto *reply = activeClient_->sendReadWriteRequest(read, write, slaveId_)) {
            QObject::connect(reply, &QModbusReply::finished, this, [this, reply]() {
                if (reply->error() != QModbusDevice::NoError) {
                    if (isValidModbusExceptionReply(reply)) {
                        logAduPdu(reply->rawResult(), false);
                    } else {
                        emit replyError(reply->errorString());
                    }
                    reply->deleteLater();
                    return;
                }
                const auto unit = reply->result();
                QByteArray pduData;
                pduData.append(quint8(int(unit.valueCount() * 2)));
                for (uint i = 0; i < unit.valueCount(); ++i) {
                    appendU16Be(&pduData, quint16(unit.value(i)));
                }
                const QModbusResponse rsp(QModbusPdu::ReadWriteMultipleRegisters, pduData);
                logAduPdu(rsp, false);
                reply->deleteLater();
            });
        } else {
            emit errorMessage("Не удалось отправить Read/Write (0x17)");
        }
        return;
    }
    default:
        emit errorMessage("Неподдерживаемая функция Modbus");
        return;
    }
}

bool ModbusMasterService::isTcpMode() const {
    return activeClient_ == &tcpClient_;
}
