#pragma once
#include <QByteArray>
#include <QString>
class LogDecoder {
public:
    static QString decodeModbusRtuFrame(const QByteArray &frame, bool isRequest);
    static QString bytesToHex(const QByteArray &data);
    static QString bytesToBinaryBytes(const QByteArray &data);
    static QList<quint16> extractRegisterValues(const QByteArray &frame, bool isRequest);
};
