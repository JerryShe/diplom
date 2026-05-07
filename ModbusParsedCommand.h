#pragma once

#include <QByteArray>
#include <QModbusPdu>
#include <QString>
#include <QVector>

struct ModbusParsedCommand {
    /// Код функции Modbus; до успешного разбора шаблона — UndefinedFunctionCode.
    QModbusPdu::FunctionCode fn = QModbusPdu::UndefinedFunctionCode;

    int startAddr = 0;
    int count = 0;
    QVector<quint16> values;

    quint16 maskAnd = 0;
    quint16 maskOr = 0;

    int readAddr = 0;
    int readCount = 0;

    quint16 diagSubFn = 0;
    QByteArray diagData;

    quint8 meiType = 0x0E;
    quint8 readDeviceId = 1;
    quint8 objectId = 0;

    quint16 fileread_file = 0;
    quint16 fileread_record = 0;
    quint16 fileread_length = 0;
    quint16 filewrite_file = 0;
    quint16 filewrite_record = 0;

    QString parseError;
};

bool parseModbusCommandTemplate(const QString &data, ModbusParsedCommand *out);
