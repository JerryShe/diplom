#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVector>
#include <QtGlobal>

struct EmuState {
    quint8 exceptionStatusByte = 0;
    quint16 diagnosticRegister = 0;
    quint16 commEventCounter = 0;
    QVector<quint16> commEventBuffer;
    bool listenOnlyMode = false;

    QString reportServerIdText = "ModbusEmu";
    quint8 runIndicatorStatus = 0xFF;

    QHash<QString, QVector<quint16>> fileRecords;

    QHash<quint8, QByteArray> deviceIdentification;

    void touchCommEvent(quint16 code = 0);
    QString fileKey(quint16 fileNo, quint16 recordNo) const;
};
