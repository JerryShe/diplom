#pragma once

#include <QModbusDataUnit>
#include <QModbusResponse>
#include <QModbusRtuSerialClient>
#include <QModbusTcpClient>

class MasterModbusTcpClient : public QModbusTcpClient {
public:
    explicit MasterModbusTcpClient(QObject *parent = nullptr);

    bool processResponse(const QModbusResponse &response, QModbusDataUnit *data) override;
};

class MasterModbusRtuClient : public QModbusRtuSerialClient {
public:
    explicit MasterModbusRtuClient(QObject *parent = nullptr);

    bool processResponse(const QModbusResponse &response, QModbusDataUnit *data) override;
};
