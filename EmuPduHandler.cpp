#include "EmuPduHandler.h"
#include "EmuState.h"
#include "ModbusFunctions.h"

#include <QDataStream>
#include <QModbusDataUnit>
#include <QModbusDeviceIdentification>
#include <QModbusPdu>
#include <QModbusServer>
#include <QVariant>

static void appendU16Be(QByteArray *b, quint16 v) {
    b->append(char((v >> 8) & 0xFF));
    b->append(char(v & 0xFF));
}

static bool hrRead(QModbusServer *srv, int addr, int count, QVector<quint16> *out) {
    if (!srv || !out || count <= 0 || addr < 0) {
        return false;
    }
    out->resize(count);
    for (int i = 0; i < count; ++i) {
        quint16 v = 0;
        if (!srv->data(QModbusDataUnit::HoldingRegisters, quint16(addr + i), &v)) {
            return false;
        }
        (*out)[i] = v;
    }
    return true;
}

static bool hrWrite(QModbusServer *srv, int addr, const QVector<quint16> &vals) {
    if (!srv) {
        return false;
    }
    for (int i = 0; i < vals.size(); ++i) {
        if (!srv->setData(QModbusDataUnit::HoldingRegisters, quint16(addr + i), vals[i])) {
            return false;
        }
    }
    return true;
}

void emuPushDeviceIdentificationFromState(QModbusServer *srv, const EmuState *state) {
    if (!srv || !state) {
        return;
    }
    QModbusDeviceIdentification pool;
    for (auto it = state->deviceIdentification.constBegin(); it != state->deviceIdentification.constEnd(); ++it) {
        pool.insert(quint16(it.key()), it.value());
    }
    pool.setConformityLevel(QModbusDeviceIdentification::ExtendedIndividualConformityLevel);
    srv->setValue(QModbusServer::DeviceIdentification, QVariant::fromValue(pool));
}

std::optional<QModbusResponse> emuTryHandleSpecialPdu(QModbusServer *server, const QModbusPdu &request, EmuState *state) {
    if (!server || !state || request.isException()) {
        return std::nullopt;
    }
    const quint8 fcByte = quint8(quint16(request.functionCode()) & quint16(~quint16(QModbusPdu::ExceptionByte)));
    const QModbusPdu::FunctionCode fc = static_cast<QModbusPdu::FunctionCode>(int(fcByte));
    const QByteArray d = request.data();

    switch (fc) {
    case QModbusPdu::FunctionCode::ReadExceptionStatus: {
        state->touchCommEvent(7);
        QByteArray out;
        out.append(quint8(state->exceptionStatusByte));
        return QModbusResponse(fc, out);
    }
    case QModbusPdu::FunctionCode::Diagnostics: {
        state->touchCommEvent(8);
        if (d.size() < 2) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        QDataStream s(d);
        s.setByteOrder(QDataStream::BigEndian);
        quint16 sf = 0;
        s >> sf;
        const QByteArray tail = d.mid(2);

        QByteArray rspBody;
        appendU16Be(&rspBody, sf);
        if (sf == 0x0000) {
            rspBody.append(tail);
            return QModbusResponse(fc, rspBody);
        }
        if (sf == 0x0002) {
            appendU16Be(&rspBody, state->diagnosticRegister);
            return QModbusResponse(fc, rspBody);
        }
        rspBody.append(tail);
        return QModbusResponse(fc, rspBody);
    }
    case QModbusPdu::FunctionCode::GetCommEventCounter: {
        state->touchCommEvent(0x0B);
        QByteArray rsp;
        const quint16 st = state->listenOnlyMode ? quint16(0xFFFF) : quint16(0);
        appendU16Be(&rsp, st);
        appendU16Be(&rsp, state->commEventCounter);
        return QModbusResponse(fc, rsp);
    }
    case QModbusPdu::FunctionCode::GetCommEventLog: {
        state->touchCommEvent(0x0C);
        QByteArray rsp;
        const int bytesAfterCount = 6;
        QByteArray blob;
        for (auto v : state->commEventBuffer) {
            appendU16Be(&blob, v);
        }
        const int totalSz = bytesAfterCount + blob.size();
        if (totalSz > 253) {
            return QModbusExceptionResponse(fc, QModbusPdu::ServerDeviceFailure);
        }
        rsp.append(quint8(totalSz));
        const quint16 st = state->listenOnlyMode ? quint16(0xFFFF) : quint16(0);
        appendU16Be(&rsp, st);
        appendU16Be(&rsp, state->commEventCounter);
        appendU16Be(&rsp, quint16(qBound(0, state->commEventBuffer.size(), 65535)));
        rsp.append(blob);
        return QModbusResponse(fc, rsp);
    }
    case QModbusPdu::FunctionCode::ReportServerId: {
        state->touchCommEvent(0x11);
        const QByteArray id = state->reportServerIdText.toLatin1();
        if (id.size() > 247) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        QByteArray rsp;
        rsp.append(id);
        rsp.append(quint8(state->runIndicatorStatus));
        rsp.prepend(quint8(rsp.size()));
        return QModbusResponse(fc, rsp);
    }
    case QModbusPdu::FunctionCode::ReadFileRecord: {
        state->touchCommEvent(0x14);
        if (d.size() < 1 + 7) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint8 subLen = quint8(quint32(d.at(0)));
        if (int(subLen) != 7 || d.size() != 1 + int(subLen)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const QByteArray inner = d.mid(1);
        const quint8 ref = quint8(quint32(inner.at(0)));
        if (ref != FileRecordReferenceType) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint16 fileNo =
            quint16((quint8(inner.at(1)) << 8) | quint8(inner.at(2)));
        const quint16 recNo = quint16((quint8(inner.at(3)) << 8) | quint8(inner.at(4)));
        const quint16 lengthWords =
            quint16((quint8(inner.at(5)) << 8) | quint8(inner.at(6)));
        if (lengthWords == 0 || lengthWords > 125) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataAddress);
        }
        const QString key = state->fileKey(fileNo, recNo);
        QVector<quint16> recData = state->fileRecords.value(key);
        QVector<quint16> trimmed;
        trimmed.resize(int(lengthWords));
        for (quint16 i = 0; i < lengthWords; ++i) {
            trimmed[i] = (i < recData.size()) ? recData[i] : quint16(0);
        }

        QByteArray sub;
        QByteArray payload;
        for (auto v : trimmed) {
            appendU16Be(&payload, v);
        }
        if (payload.size() + 6 > 253) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        sub.append(quint8(payload.size() + 1));
        sub.append(quint8(FileRecordReferenceType));
        sub.append(payload);

        QByteArray rsp;
        rsp.append(quint8(sub.size()));
        rsp.append(sub);
        return QModbusResponse(fc, rsp);
    }
    case QModbusPdu::FunctionCode::WriteFileRecord: {
        state->touchCommEvent(0x15);
        if (d.size() < 10) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint8 subLen = quint8(quint32(d.at(0)));
        if (int(subLen) < 9 || d.size() != 1 + int(subLen)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const QByteArray inner = d.mid(1);
        if (inner.size() != int(subLen)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint8 ref = quint8(quint32(inner.at(0)));
        if (ref != FileRecordReferenceType) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint16 fileNo =
            quint16((quint8(inner.at(1)) << 8) | quint8(inner.at(2)));
        const quint16 recNo = quint16((quint8(inner.at(3)) << 8) | quint8(inner.at(4)));
        const quint16 lengthWords =
            quint16((quint8(inner.at(5)) << 8) | quint8(inner.at(6)));
        const quint8 dataBytes = quint8(quint32(inner.at(7)));
        if (int(dataBytes) != int(lengthWords) * 2) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        if (inner.size() < 8 + int(dataBytes)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        QVector<quint16> regs;
        regs.resize(int(lengthWords));
        for (int i = 0; i < int(lengthWords); ++i) {
            const int off = 8 + i * 2;
            regs[i] = quint16((quint8(inner.at(off)) << 8) | quint8(inner.at(off + 1)));
        }
        const QString key = state->fileKey(fileNo, recNo);
        state->fileRecords.insert(key, regs);
        return QModbusResponse(fc, d);
    }
    case QModbusPdu::FunctionCode::ReadFifoQueue: {
        state->touchCommEvent(0x18);
        if (d.size() != 2) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint16 ptrAddr = quint16((quint8(d.at(0)) << 8) | quint8(d.at(1)));
        quint16 countRaw = 0;
        if (!server->data(QModbusDataUnit::HoldingRegisters, ptrAddr, &countRaw)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataAddress);
        }
        const int nLimit = qMin(31, int(countRaw));
        QVector<quint16> vals;
        int n = 0;
        for (; n < nLimit; ++n) {
            quint16 v = 0;
            if (!server->data(QModbusDataUnit::HoldingRegisters, quint16(ptrAddr + 1 + n), &v)) {
                break;
            }
            vals.push_back(v);
        }
        const quint16 fifoCountOut = quint16(vals.size());
        return QModbusResponse(fc, quint16((fifoCountOut * 2u) + 2u), fifoCountOut, vals);
    }
    case QModbusPdu::FunctionCode::ReadWriteMultipleRegisters: {
        state->touchCommEvent(0x17);
        if (d.size() < 9) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        const quint16 rdAddr = quint16((quint8(d.at(0)) << 8) | quint8(d.at(1)));
        const quint16 rdQty = quint16((quint8(d.at(2)) << 8) | quint8(d.at(3)));
        const quint16 wrAddr = quint16((quint8(d.at(4)) << 8) | quint8(d.at(5)));
        const quint16 wrQty = quint16((quint8(d.at(6)) << 8) | quint8(d.at(7)));
        const quint8 bcnt = quint8(quint32(d.at(8)));
        if (int(wrQty) * 2 != int(bcnt) || d.size() != 9 + int(bcnt)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        QVector<quint16> writeVals;
        writeVals.resize(int(wrQty));
        for (int i = 0; i < int(wrQty); ++i) {
            const int off = 9 + i * 2;
            writeVals[i] = quint16((quint8(d.at(off)) << 8) | quint8(d.at(off + 1)));
        }
        QVector<quint16> reads;
        if (!hrRead(server, rdAddr, rdQty, &reads)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataAddress);
        }
        if (!hrWrite(server, wrAddr, writeVals)) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataAddress);
        }
        QByteArray rsp;
        const int nbytes = reads.size() * 2;
        if (nbytes > 251) {
            return QModbusExceptionResponse(fc, QModbusPdu::IllegalDataValue);
        }
        rsp.append(quint8(nbytes));
        for (auto v : reads) {
            appendU16Be(&rsp, v);
        }
        return QModbusResponse(fc, rsp);
    }
    default:
        break;
    }
    return std::nullopt;
}
