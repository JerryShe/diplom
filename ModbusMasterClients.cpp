#include "ModbusMasterClients.h"

#include <QModbusPdu>

namespace {

// Ответ-исключение: FC = базовый | 0x80
static QModbusPdu::FunctionCode baseFunctionCode(QModbusPdu::FunctionCode fc)
{
    return static_cast<QModbusPdu::FunctionCode>(quint8(fc) & ~QModbusPdu::ExceptionByte);
}

bool isRawOnlyFunction(QModbusPdu::FunctionCode fc) {
    switch (baseFunctionCode(fc)) {
    case QModbusPdu::ReadExceptionStatus:
    case QModbusPdu::Diagnostics:
    case QModbusPdu::GetCommEventCounter:
    case QModbusPdu::GetCommEventLog:
    case QModbusPdu::ReportServerId:
    case QModbusPdu::ReadFileRecord:
    case QModbusPdu::WriteFileRecord:
    case QModbusPdu::ReadWriteMultipleRegisters:
    case QModbusPdu::MaskWriteRegister:
    case QModbusPdu::ReadFifoQueue:
    case QModbusPdu::EncapsulatedInterfaceTransport:
        return true;
    default:
        return false;
    }
}

}

MasterModbusTcpClient::MasterModbusTcpClient(QObject *parent) : QModbusTcpClient(parent) {}

bool MasterModbusTcpClient::processResponse(const QModbusResponse &response, QModbusDataUnit *data) {
    if (isRawOnlyFunction(response.functionCode())) {
        Q_UNUSED(data);
        return true;
    }
    return QModbusTcpClient::processResponse(response, data);
}

MasterModbusRtuClient::MasterModbusRtuClient(QObject *parent) : QModbusRtuSerialClient(parent) {}

bool MasterModbusRtuClient::processResponse(const QModbusResponse &response, QModbusDataUnit *data) {
    if (isRawOnlyFunction(response.functionCode())) {
        Q_UNUSED(data);
        return true;
    }
    return QModbusRtuSerialClient::processResponse(response, data);
}
