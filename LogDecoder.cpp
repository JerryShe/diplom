#include "LogDecoder.h"
#include "ModbusFunctions.h"

#include <QModbusDeviceIdentification>
#include <QModbusPdu>
#include <QStringList>

static QString hexByte(int b);

static quint16 pduU16BE(const QByteArray &f, int i) {
    if (i + 1 >= f.size()) {
        return 0;
    }
    return quint16((quint16(quint8(f.at(i))) << 8) | quint16(quint8(f.at(i + 1))));
}

namespace {

static QList<quint16> registersBigEndianWords(const QByteArray &bytes) {
    QList<quint16> out;
    for (int i = 0; i + 1 < bytes.size(); i += 2) {
        out.push_back(pduU16BE(bytes, i));
    }
    return out;
}

static void appendDecimalRegisterList(QString *decoded, const QList<quint16> &values, const QString &label) {
    if (values.isEmpty() || !decoded) {
        return;
    }
    QStringList printed;
    printed.reserve(values.size());
    for (quint16 v : values) {
        printed << QString::number(v);
    }
    *decoded += QString(" %1=[%2]").arg(label, printed.join(", "));
}

static QByteArray pduWithoutTransportPad(const QByteArray &frame) {
    if (frame.size() <= 2) {
        return {};
    }
    const int n = frame.size();
    if (n >= 4 && frame.at(n - 1) == '\0' && frame.at(n - 2) == '\0') {
        return frame.mid(2, n - 4);
    }
    return frame.mid(2);
}

static bool extractReadFifoQueueInner(const QByteArray &pd, QByteArray *inner, QString *lenDesc) {
    if (!inner || !lenDesc || pd.isEmpty()) {
        return false;
    }
    if (pd.size() >= 3) {
        const int bc = quint8(pd.at(0));
        if (bc >= 2 && pd.size() == 1 + bc) {
            *inner = pd.mid(1, bc);
            *lenDesc = QString("ByteCount=%1").arg(bc);
            return inner->size() >= 2;
        }
    }
    if (pd.size() >= 4) {
        const quint16 innerLen = pduU16BE(pd, 0);
        if (innerLen >= 2 && pd.size() >= 2 + innerLen) {
            *inner = pd.mid(2, innerLen);
            *lenDesc = QString("TotalFollowBytes=%1").arg(innerLen);
            return true;
        }
    }
    return false;
}

static void appendReadFifoQueueResponseDetails(QString *decoded, const QByteArray &pd) {
    if (!decoded) {
        return;
    }
    QByteArray inner;
    QString lenDesc;
    if (!extractReadFifoQueueInner(pd, &inner, &lenDesc) || inner.size() < 2) {
        return;
    }
    const quint16 fifoCountWord = pduU16BE(inner, 0);
    const QByteArray regBytes = inner.mid(2);
    const auto regs = registersBigEndianWords(regBytes);
    *decoded += QLatin1Char(' ') + lenDesc;
    *decoded += QString(" FifoCount=%1").arg(fifoCountWord);
    appendDecimalRegisterList(decoded, regs, "FifoData");
}

static QString exceptionCodeTag(unsigned char c) {
    switch (static_cast<QModbusPdu::ExceptionCode>(c)) {
    case QModbusPdu::IllegalFunction:
        return "IllegalFunction";
    case QModbusPdu::IllegalDataAddress:
        return "IllegalDataAddress";
    case QModbusPdu::IllegalDataValue:
        return "IllegalDataValue";
    case QModbusPdu::ServerDeviceFailure:
        return "ServerDeviceFailure";
    case QModbusPdu::Acknowledge:
        return "Acknowledge";
    case QModbusPdu::ServerDeviceBusy:
        return "ServerDeviceBusy";
    case QModbusPdu::NegativeAcknowledge:
        return "NegativeAcknowledge";
    case QModbusPdu::MemoryParityError:
        return "MemoryParityError";
    case QModbusPdu::GatewayPathUnavailable:
        return "GatewayPathUnavailable";
    case QModbusPdu::GatewayTargetDeviceFailedToRespond:
        return "GatewayTargetDeviceFailedToRespond";
    default:
        return {};
    }
}

static void appendReadFileRecordResponseDetails(QString *decoded, const QByteArray &pd) {
    if (!decoded || pd.size() < 3) {
        return;
    }
    const int subLen = quint8(pd.at(0));
    if (subLen < 3 || pd.size() < 1 + subLen) {
        return;
    }
    const QByteArray sub = pd.mid(1, subLen);
    const int grpLen = quint8(sub.at(0));
    if (grpLen < 2 || sub.size() < 1 + grpLen) {
        return;
    }
    if (quint8(sub.at(1)) != FileRecordReferenceType) {
        return;
    }
    const QByteArray regBytes = sub.mid(2, grpLen - 1);
    appendDecimalRegisterList(decoded, registersBigEndianWords(regBytes), "FileRegs");
}

static void appendReadFileRecordRequestDetails(QString *decoded, const QByteArray &pd) {
    if (!decoded || pd.size() < 8) {
        return;
    }
    const int innerSize = quint8(pd.at(0));
    if (innerSize < 7 || pd.size() < 1 + innerSize) {
        return;
    }
    const QByteArray sub = pd.mid(1, innerSize);
    if (quint8(sub.at(0)) != FileRecordReferenceType || sub.size() < 7) {
        return;
    }
    const quint16 fileNo = pduU16BE(sub, 1);
    const quint16 recNo = pduU16BE(sub, 3);
    const quint16 wordLen = pduU16BE(sub, 5);
    *decoded += QString(" File=%1 Record=%2 ReqWords=%3").arg(fileNo).arg(recNo).arg(wordLen);
}

static void appendWriteFileRecordDetails(QString *decoded, const QByteArray &pd) {
    if (!decoded || pd.size() < 3) {
        return;
    }
    const int innerSize = quint8(pd.at(0));
    if (innerSize < 9 || pd.size() < 1 + innerSize) {
        return;
    }
    const QByteArray sub = pd.mid(1, innerSize);
    if (quint8(sub.at(0)) != FileRecordReferenceType || sub.size() < 8) {
        return;
    }
    const quint16 fileNo = pduU16BE(sub, 1);
    const quint16 recNo = pduU16BE(sub, 3);
    const quint16 nWords = pduU16BE(sub, 5);
    const int bc = quint8(sub.at(7));
    if (bc != int(nWords) * 2 || sub.size() < 8 + bc) {
        return;
    }
    *decoded += QString(" File=%1 Record=%2 Words=%3").arg(fileNo).arg(recNo).arg(nWords);
    appendDecimalRegisterList(decoded, registersBigEndianWords(sub.mid(8, bc)), "FileRegs");
}

static QString quotedLatin1ForLog(const QByteArray &raw) {
    QString s = QString::fromLatin1(raw.constData(), raw.size());
    s.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    s.replace(QLatin1Char('"'), QLatin1String("\\\""));
    return s;
}

static QString meiDeviceIdentificationObjectLabel(quint8 id) {
    using Oid = QModbusDeviceIdentification::ObjectId;
    switch (static_cast<Oid>(quint32(id))) {
    case QModbusDeviceIdentification::VendorNameObjectId:
        return "VendorName";
    case QModbusDeviceIdentification::ProductCodeObjectId:
        return "ProductCode";
    case QModbusDeviceIdentification::MajorMinorRevisionObjectId:
        return "MajorMinorRevision";
    case QModbusDeviceIdentification::VendorUrlObjectId:
        return "VendorUrl";
    case QModbusDeviceIdentification::ProductNameObjectId:
        return "ProductName";
    case QModbusDeviceIdentification::ModelNameObjectId:
        return "ModelName";
    case QModbusDeviceIdentification::UserApplicationNameObjectId:
        return "UserApplicationName";
    case QModbusDeviceIdentification::ReservedObjectId:
        return "Reserved";
    default:
        if (id >= QModbusDeviceIdentification::ProductDependentObjectId) {
            return "ProductDependent";
        }
        return QString("ObjectId_0x%1").arg(hexByte(id));
    }
}

static QString readDeviceIdCodeLabel(quint8 c) {
    using Rdi = QModbusDeviceIdentification::ReadDeviceIdCode;
    switch (static_cast<Rdi>(quint32(c))) {
    case QModbusDeviceIdentification::BasicReadDeviceIdCode:
        return "Basic";
    case QModbusDeviceIdentification::RegularReadDeviceIdCode:
        return "Regular";
    case QModbusDeviceIdentification::ExtendedReadDeviceIdCode:
        return "Extended";
    case QModbusDeviceIdentification::IndividualReadDeviceIdCode:
        return "Individual";
    default:
        return QString("0x%1").arg(hexByte(c));
    }
}

static void appendEncapsulatedMeiReadDeviceIdResponse(QString *decoded, const QByteArray &pd) {
    if (!decoded || pd.isEmpty()) {
        return;
    }
    const quint8 mei = quint8(pd.at(0));
    if (mei != 0x0E) {
        *decoded += QString(" MEI=0x%1 Rest(hex)=%2").arg(hexByte(mei), LogDecoder::bytesToHex(pd.mid(1)));
        return;
    }
    if (pd.size() < 6) {
        *decoded += QString(" MEI=ReadDeviceId Payload(hex)=%1").arg(LogDecoder::bytesToHex(pd));
        return;
    }
    const quint8 rdi = quint8(pd.at(1));
    const quint8 conf = quint8(pd.at(2));
    const quint8 more = quint8(pd.at(3));
    const quint8 nextObj = quint8(pd.at(4));
    const quint8 nObj = quint8(pd.at(5));
    *decoded += QString(" ReadDeviceId rdi=%1 Conformity=0x%2 MoreFollows=%3 NextObjectId=0x%4 Objects=%5")
                     .arg(readDeviceIdCodeLabel(rdi))
                     .arg(hexByte(conf))
                     .arg(more ? "yes" : "no")
                     .arg(hexByte(nextObj))
                     .arg(nObj);
    int pos = 6;
    for (int i = 0; i < int(nObj) && pos + 2 <= pd.size(); ++i) {
        const quint8 oid = quint8(pd.at(pos));
        const quint8 olen = quint8(pd.at(pos + 1));
        pos += 2;
        if (int(olen) > pd.size() - pos) {
            *decoded += QString(" [объект %1: несогласованная длина]").arg(i);
            break;
        }
        const QByteArray val = pd.mid(pos, olen);
        pos += olen;
        *decoded += QString(" %1=\"%2\"").arg(meiDeviceIdentificationObjectLabel(oid), quotedLatin1ForLog(val));
    }
    if (pos < pd.size()) {
        *decoded += QString(" Tail(hex)=%1").arg(LogDecoder::bytesToHex(pd.mid(pos)));
    }
}

}

static QString hexByte(int b) {
    return QString::number(b & 0xFF, 16).toUpper().rightJustified(2, QLatin1Char('0'));
}

static QString hexWord(quint16 v) {
    return QString::number(v, 16).toUpper().rightJustified(4, QLatin1Char('0'));
}

QString LogDecoder::bytesToHex(const QByteArray &data) {
    QStringList parts;
    for (unsigned char b : data) {
        parts << QString("%1").arg(static_cast<int>(b), 2, 16, QLatin1Char('0')).toUpper();
    }
    return parts.join(QLatin1Char(' '));
}

QString LogDecoder::bytesToBinaryBytes(const QByteArray &data) {
    QStringList parts;
    parts.reserve(data.size());
    for (unsigned char uc : data) {
        unsigned char mirrored = 0;
        for (int i = 0; i < 8; ++i) {
            mirrored |= static_cast<unsigned char>(((uc >> i) & 1u) << (7 - i));
        }
        QString s;
        s.reserve(8);
        for (int bit = 7; bit >= 0; --bit) {
            s.append(((mirrored >> bit) & 1) ? QLatin1Char('1') : QLatin1Char('0'));
        }
        parts << s;
    }
    return parts.join(QLatin1Char(' '));
}

QString LogDecoder::decodeModbusRtuFrame(const QByteArray &frame, bool isRequest) {
    if (frame.size() < 4) {
        return "Кадр слишком короткий";
    }
    const auto addr = static_cast<unsigned char>(frame[0]);
    const auto fn = static_cast<unsigned char>(frame[1]);
    QString decoded = QString("%1 | Addr=%2 Fn=0x%3")
                          .arg(isRequest ? "REQ" : "RESP")
                          .arg(addr)
                          .arg(QString("%1").arg(fn, 2, 16, QLatin1Char('0')).toUpper());

    auto appendCoilDiscreteReq = [&](const char *hint) {
        if (frame.size() >= 6) {
            const quint16 st = pduU16BE(frame, 2);
            const quint16 q = pduU16BE(frame, 4);
            decoded += QString(" %1 Start=%2 Qty=%3").arg(QString::fromUtf8(hint)).arg(st).arg(q);
        }
    };

    if (fn & QModbusPdu::ExceptionByte) {
        if (frame.size() >= 3) {
            const unsigned char exc = static_cast<unsigned char>(frame[2]);
            const QString tag = exceptionCodeTag(exc);
            decoded += QString(" ExceptionCode=0x%1")
                           .arg(QString("%1").arg(exc, 2, 16, QLatin1Char('0')).toUpper());
            if (!tag.isEmpty()) {
                decoded += QString(" (%1)").arg(tag);
            }
        }
        return decoded;
    }

    if (isRequest) {
        switch (fn) {
        case QModbusPdu::ReadCoils:
            appendCoilDiscreteReq("ReadCoils");
            break;
        case QModbusPdu::ReadDiscreteInputs:
            appendCoilDiscreteReq("ReadDiscrete");
            break;
        case QModbusPdu::ReadHoldingRegisters:
        case QModbusPdu::ReadInputRegisters:
            if (frame.size() >= 6) {
                const quint16 reg = pduU16BE(frame, 2);
                const quint16 cnt = pduU16BE(frame, 4);
                decoded += QString(" ReadRegs Start=%1 Count=%2").arg(reg).arg(cnt);
            }
            break;
        case QModbusPdu::WriteSingleCoil:
            if (frame.size() >= 6) {
                const quint16 a = pduU16BE(frame, 2);
                const quint16 v = pduU16BE(frame, 4);
                decoded += QString(" WriteCoil Addr=%1 Value=0x%2").arg(a).arg(hexWord(v));
            }
            break;
        case QModbusPdu::WriteSingleRegister:
            if (frame.size() >= 6) {
                const quint16 reg = pduU16BE(frame, 2);
                const quint16 value = pduU16BE(frame, 4);
                decoded += QString(" WriteReg Reg=%1 Value=%2").arg(reg).arg(value);
            }
            break;
        case QModbusPdu::ReadExceptionStatus:
            decoded += " ReadExceptionStatus";
            break;
        case QModbusPdu::Diagnostics: {
            if (frame.size() < 4) {
                break;
            }
            QByteArray pd = pduWithoutTransportPad(frame);
            if (pd.isEmpty() && frame.size() > 2) {
                pd = frame.mid(2);
            }
            if (pd.size() >= 2) {
                const quint16 sub = pduU16BE(pd, 0);
                decoded += " Diagnostics SubFn=0x" + hexWord(sub);
                decoded += QString(" PDU_bytes=%1").arg(pd.size());
                if (pd.size() > 2) {
                    decoded += QString(" Data=%1").arg(LogDecoder::bytesToHex(pd.mid(2)));
                }
            }
        } break;
        case QModbusPdu::GetCommEventCounter:
            decoded += " GetCommEventCounter";
            break;
        case QModbusPdu::GetCommEventLog:
            decoded += " GetCommEventLog";
            break;
        case QModbusPdu::WriteMultipleCoils:
            if (frame.size() >= 7) {
                const quint16 st = pduU16BE(frame, 2);
                const quint16 q = pduU16BE(frame, 4);
                const int bc = static_cast<unsigned char>(frame[6]);
                decoded += QString(" WriteMultipleCoils Start=%1 Qty=%2 ByteCount=%3").arg(st).arg(q).arg(bc);
                if (bc > 0 && frame.size() >= 7 + bc) {
                    const QByteArray coilChunk = frame.mid(7, bc);
                    decoded += QString(" CoilData(hex)=%1 CoilData(bin)=%2")
                                   .arg(LogDecoder::bytesToHex(coilChunk), bytesToBinaryBytes(coilChunk));
                }
            }
            break;
        case QModbusPdu::WriteMultipleRegisters:
            if (frame.size() >= 9) {
                const quint16 reg = pduU16BE(frame, 2);
                const quint16 count = pduU16BE(frame, 4);
                const int byteCount = static_cast<unsigned char>(frame[6]);
                decoded += QString(" WriteMultipleRegs Reg=%1 Count=%2 Bytes=%3").arg(reg).arg(count).arg(byteCount);
                if (byteCount > 0 && frame.size() >= 7 + byteCount) {
                    const auto regs = registersBigEndianWords(frame.mid(7, byteCount));
                    appendDecimalRegisterList(&decoded, regs, "Values");
                }
            }
            break;
        case QModbusPdu::ReportServerId:
            decoded += " ReportServerId";
            break;
        case QModbusPdu::ReadFileRecord:
            if (frame.size() >= 3) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                decoded += QString(" FileRecord PDU_bytes=%1").arg(pd.size());
                decoded += QString(" Payload=%1").arg(LogDecoder::bytesToHex(pd));
                appendReadFileRecordRequestDetails(&decoded, pd);
            }
            break;
        case QModbusPdu::WriteFileRecord:
            if (frame.size() >= 3) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                decoded += QString(" FileRecord PDU_bytes=%1").arg(pd.size());
                decoded += QString(" Payload=%1").arg(LogDecoder::bytesToHex(pd));
                appendWriteFileRecordDetails(&decoded, pd);
            }
            break;
        case QModbusPdu::MaskWriteRegister:
            if (frame.size() >= 8) {
                const quint16 r = pduU16BE(frame, 2);
                const quint16 mAnd = pduU16BE(frame, 4);
                const quint16 mOr = pduU16BE(frame, 6);
                decoded += QString(" MaskWrite Reg=%1 AND=0x%2 OR=0x%3")
                               .arg(r)
                               .arg(hexWord(mAnd))
                               .arg(hexWord(mOr));
            }
            break;
        case QModbusPdu::ReadWriteMultipleRegisters:
            if (frame.size() >= 11) {
                const quint16 rAddr = pduU16BE(frame, 2);
                const quint16 rCnt = pduU16BE(frame, 4);
                const quint16 wAddr = pduU16BE(frame, 6);
                const quint16 wCnt = pduU16BE(frame, 8);
                decoded += QString(" ReadWrite Read@%1*%2 Write@%3*%4")
                               .arg(rAddr)
                               .arg(rCnt)
                               .arg(wAddr)
                               .arg(wCnt);
                const int wbc = static_cast<unsigned char>(frame[10]);
                if (wbc > 0 && frame.size() >= 11 + wbc) {
                    const auto regs = registersBigEndianWords(frame.mid(11, wbc));
                    appendDecimalRegisterList(&decoded, regs, "WriteValues");
                }
            }
            break;
        case QModbusPdu::ReadFifoQueue:
            if (frame.size() >= 4) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                if (pd.size() >= 2) {
                    decoded += QString(" ReadFifo PtrReg=%1").arg(pduU16BE(pd, 0));
                }
            }
            break;
        case QModbusPdu::EncapsulatedInterfaceTransport:
            if (frame.size() >= 5) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                const QByteArray pr = pd.isEmpty() && frame.size() > 2 ? frame.mid(2) : pd;
                if (pr.size() >= 3) {
                    const quint8 mei = quint8(pr.at(0));
                    const quint8 rdi = quint8(pr.at(1));
                    const quint8 obj = quint8(pr.at(2));
                    decoded += QString(" MEI mei=0x%1 rdi=0x%2 objectId=0x%3")
                                     .arg(hexByte(mei), hexByte(rdi), hexByte(obj));
                    if (mei == 0x0E) {
                        decoded += QString(" (%1)").arg(meiDeviceIdentificationObjectLabel(obj));
                    }
                }
            }
            break;
        default:
            if (frame.size() > 2) {
                decoded += QString(" UnknownFn Payload(hex)=%1").arg(LogDecoder::bytesToHex(frame.mid(2)));
            }
            break;
        }
    } else {
        switch (fn) {
        case QModbusPdu::ReadCoils:
        case QModbusPdu::ReadDiscreteInputs:
            if (frame.size() >= 3) {
                const int byteCount = static_cast<unsigned char>(frame[2]);
                decoded += QString(" ByteCount=%1").arg(byteCount);
                if (byteCount > 0 && frame.size() >= 3 + byteCount) {
                    QByteArray coilBytes = frame.mid(3, byteCount);
                    decoded += QString(" CoilBytes(hex)=%1 CoilBytes(bin)=%2")
                                   .arg(LogDecoder::bytesToHex(coilBytes), bytesToBinaryBytes(coilBytes));
                }
            }
            break;
        case QModbusPdu::ReadHoldingRegisters:
        case QModbusPdu::ReadInputRegisters:
            if (frame.size() >= 5) {
                const int byteCount = static_cast<unsigned char>(frame[2]);
                decoded += QString(" ByteCount=%1").arg(byteCount);
                const auto values = extractRegisterValues(frame, false);
                appendDecimalRegisterList(&decoded, values, "Values");
            }
            break;
        case QModbusPdu::WriteSingleCoil:
        case QModbusPdu::WriteSingleRegister:
            if (frame.size() >= 6) {
                const quint16 a = pduU16BE(frame, 2);
                const quint16 v = pduU16BE(frame, 4);
                decoded += QString(" Echo Addr=%1 Value=0x%2").arg(a).arg(hexWord(v));
            }
            break;
        case QModbusPdu::ReadExceptionStatus:
            if (frame.size() >= 3) {
                decoded +=
                    QString(" ExceptionStatus=0x%1").arg(hexByte(static_cast<unsigned char>(frame[2])));
            }
            break;
        case QModbusPdu::ReportServerId: {
            QByteArray pd = pduWithoutTransportPad(frame);
            if (pd.isEmpty() && frame.size() > 2) {
                pd = frame.mid(2);
            }
            if (pd.isEmpty()) {
                break;
            }
            const int bc = quint8(pd.at(0));
            decoded += QString(" ByteCount=%1").arg(bc);
            if (bc < 1 || pd.size() < 1 + bc) {
                decoded += QString(" Payload(hex)=%1").arg(LogDecoder::bytesToHex(pd.mid(1)));
                break;
            }
            const QByteArray payload = pd.mid(1, bc);
            const quint8 runInd = quint8(payload.at(payload.size() - 1));
            const QByteArray idRaw = payload.size() > 1 ? payload.left(payload.size() - 1) : QByteArray();
            decoded += QString(" Id=\"%1\"").arg(quotedLatin1ForLog(idRaw));
            decoded += QString(" RunIndicator=0x%1").arg(hexByte(runInd));
        } break;
        case QModbusPdu::Diagnostics: {
            if (frame.size() < 3) {
                break;
            }
            QByteArray pd = pduWithoutTransportPad(frame);
            if (pd.isEmpty() && frame.size() > 2) {
                pd = frame.mid(2);
            }
            if (pd.size() >= 2) {
                const quint16 sub = pduU16BE(pd, 0);
                decoded += QString(" SubFn=0x%1").arg(hexWord(sub));
                decoded += QString(" PDU_bytes=%1").arg(pd.size());
                if (pd.size() > 2) {
                    decoded += QString(" Data=%1").arg(LogDecoder::bytesToHex(pd.mid(2)));
                }
            }
        } break;
        case QModbusPdu::GetCommEventCounter:
        case QModbusPdu::GetCommEventLog:
            if (frame.size() >= 3) {
                QByteArray pd = pduWithoutTransportPad(frame);
                if (pd.isEmpty() && frame.size() > 2) {
                    pd = frame.mid(2);
                }
                decoded += QString(" DataLen=%1").arg(pd.size());
                if (!pd.isEmpty()) {
                    decoded += QString(" Payload=%1").arg(LogDecoder::bytesToHex(pd));
                }
            }
            break;
        case QModbusPdu::EncapsulatedInterfaceTransport: {
            QByteArray pd = pduWithoutTransportPad(frame);
            if (pd.isEmpty() && frame.size() > 2) {
                pd = frame.mid(2);
            }
            if (!pd.isEmpty()) {
                appendEncapsulatedMeiReadDeviceIdResponse(&decoded, pd);
            }
        } break;
        case QModbusPdu::ReadFileRecord:
            if (frame.size() >= 3) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                decoded += QString(" DataLen=%1").arg(pd.size());
                decoded += QString(" Payload=%1").arg(LogDecoder::bytesToHex(pd));
                appendReadFileRecordResponseDetails(&decoded, pd);
            }
            break;
        case QModbusPdu::WriteFileRecord:
            if (frame.size() >= 3) {
                const QByteArray pd = pduWithoutTransportPad(frame);
                decoded += QString(" DataLen=%1").arg(pd.size());
                decoded += QString(" Payload=%1").arg(LogDecoder::bytesToHex(pd));
                appendWriteFileRecordDetails(&decoded, pd);
            }
            break;
        case QModbusPdu::WriteMultipleCoils:
        case QModbusPdu::WriteMultipleRegisters:
            if (frame.size() >= 6) {
                const quint16 a = pduU16BE(frame, 2);
                const quint16 c = pduU16BE(frame, 4);
                decoded += QString(" Echo Start=%1 Count=%2").arg(a).arg(c);
            }
            break;
        case QModbusPdu::MaskWriteRegister:
            if (frame.size() >= 6) {
                const quint16 r = pduU16BE(frame, 2);
                const quint16 v = pduU16BE(frame, 4);
                decoded += QString(" MaskWrite Echo Reg=%1 Value=0x%2").arg(r).arg(hexWord(v));
            }
            break;
        case QModbusPdu::ReadWriteMultipleRegisters:
            if (frame.size() >= 5) {
                const int byteCount = static_cast<unsigned char>(frame[2]);
                decoded += QString(" ByteCount=%1").arg(byteCount);
                const auto values = extractRegisterValues(frame, false);
                appendDecimalRegisterList(&decoded, values, "Read");
            }
            break;
        case QModbusPdu::ReadFifoQueue: {
            const QByteArray pd = pduWithoutTransportPad(frame);
            if (pd.size() >= 3) {
                appendReadFifoQueueResponseDetails(&decoded, pd);
            }
        } break;
        default:
            if (frame.size() > 2) {
                decoded += QString(" UnknownFn Payload(hex)=%1").arg(LogDecoder::bytesToHex(frame.mid(2)));
            }
            break;
        }
    }
    return decoded;
}

QList<quint16> LogDecoder::extractRegisterValues(const QByteArray &frame, bool isRequest) {
    QList<quint16> values;
    if (isRequest || frame.size() < 5) {
        return values;
    }
    const auto fn = static_cast<unsigned char>(frame[1]);
    if (fn == static_cast<unsigned char>(QModbusPdu::ReadHoldingRegisters)
        || fn == static_cast<unsigned char>(QModbusPdu::ReadInputRegisters)
        || fn == static_cast<unsigned char>(QModbusPdu::ReadWriteMultipleRegisters)) {
        const int byteCount = static_cast<unsigned char>(frame[2]);
        if (byteCount <= 0 || frame.size() < 3 + byteCount) {
            return values;
        }
        for (int i = 0; i + 1 < byteCount; i += 2) {
            values.push_back(pduU16BE(frame, 3 + i));
        }
    }
    return values;
}
