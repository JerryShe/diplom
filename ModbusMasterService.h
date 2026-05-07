#pragma once

#include <QModbusClient>
#include <QModbusPdu>
#include <QObject>
#include <QVector>

#include "ModbusMasterClients.h"
#include "ModbusParsedCommand.h"

class DbInterface;

class ModbusMasterService : public QObject {
    Q_OBJECT
public:
    explicit ModbusMasterService(DbInterface *dbInterface, QObject *parent = nullptr);
    void setRtuConnection(const QString &portName, int baudRate, int slaveId);
    void setTcpConnection(const QString &host, int port, int slaveId);
    bool connectDevice();
    void disconnectDevice();

    void executeParsed(const ModbusParsedCommand &command);
    void executeLegacy(QModbusPdu::FunctionCode functionCode, int startAddress, int count, const QVector<quint16> &values);

    bool isTcpMode() const;

signals:
    void errorMessage(const QString &errorText);
    void replyError(const QString &errorText);

private:
    void logAduPdu(const QModbusPdu &pdu, bool isRequest);
    void logRawAdu(const QByteArray &fullFrameWithoutMbap, bool isRequest);

    MasterModbusRtuClient rtuClient_;
    MasterModbusTcpClient tcpClient_;
    QModbusClient *activeClient_ = nullptr;
    DbInterface *dbInterface_ = nullptr;
    int slaveId_ = 1;
};
