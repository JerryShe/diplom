#pragma once

#include <QtGlobal>
#include <QModbusPdu>
#include <QString>
#include <map>

constexpr unsigned char FileRecordReferenceType = 6;

inline const std::map<uint, QString> kFunctionMap = {
    {QModbusPdu::ReadCoils, "01 Read Coils (0x01)"},
    {QModbusPdu::ReadDiscreteInputs, "02 Read Discrete Inputs (0x02)"},
    {QModbusPdu::ReadHoldingRegisters, "03 Read Holding Registers (0x03)"},
    {QModbusPdu::ReadInputRegisters, "04 Read Input Registers (0x04)"},
    {QModbusPdu::WriteSingleCoil, "05 Write Single Coil (0x05)"},
    {QModbusPdu::WriteSingleRegister, "06 Write Single Register (0x06)"},
    {QModbusPdu::ReadExceptionStatus, "07 Read Exception Status (0x07)"},
    {QModbusPdu::Diagnostics, "08 Diagnostics (0x08)"},
    {QModbusPdu::GetCommEventCounter, "11 Get Comm Event Counter (0x0B)"},
    {QModbusPdu::GetCommEventLog, "12 Get Comm Event Log (0x0C)"},
    {QModbusPdu::WriteMultipleCoils, "15 Write Multiple Coils (0x0F)"},
    {QModbusPdu::WriteMultipleRegisters, "16 Write Multiple Registers (0x10)"},
    {QModbusPdu::ReportServerId, "17 Report Server ID (0x11)"},
    {QModbusPdu::ReadFileRecord, "20 Read File Record (0x14)"},
    {QModbusPdu::WriteFileRecord, "21 Write File Record (0x15)"},
    {QModbusPdu::MaskWriteRegister, "22 Mask Write Register (0x16)"},
    {QModbusPdu::ReadWriteMultipleRegisters, "23 Read/Write Multiple Registers (0x17)"},
    {QModbusPdu::ReadFifoQueue, "24 Read FIFO Queue (0x18)"},
    {QModbusPdu::EncapsulatedInterfaceTransport, "43 MEI Transport (0x2B / Read Device Identification)"},
};

inline bool codeIsExplicitlyImplemented(QModbusPdu::FunctionCode fn) {
    switch (fn) {
    case QModbusPdu::ReadCoils:
    case QModbusPdu::ReadDiscreteInputs:
    case QModbusPdu::ReadHoldingRegisters:
    case QModbusPdu::ReadInputRegisters:
    case QModbusPdu::WriteSingleCoil:
    case QModbusPdu::WriteSingleRegister:
    case QModbusPdu::WriteMultipleCoils:
    case QModbusPdu::WriteMultipleRegisters:
    case QModbusPdu::ReadExceptionStatus:
    case QModbusPdu::Diagnostics:
    case QModbusPdu::GetCommEventCounter:
    case QModbusPdu::GetCommEventLog:
    case QModbusPdu::ReportServerId:
    case QModbusPdu::ReadFileRecord:
    case QModbusPdu::WriteFileRecord:
    case QModbusPdu::MaskWriteRegister:
    case QModbusPdu::ReadWriteMultipleRegisters:
    case QModbusPdu::ReadFifoQueue:
    case QModbusPdu::EncapsulatedInterfaceTransport:
        return true;
    default:
        return false;
    }
}
