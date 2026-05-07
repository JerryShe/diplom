#include "ModbusParsedCommand.h"
#include "ModbusFunctions.h"

#include <QModbusPdu>

static void hexOrDecU16(QString s, ushort *value, bool *ok) {
    s = s.trimmed();
    if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        *value = ushort(s.mid(2).toUInt(ok, 16));
    } else {
        *value = ushort(s.toUInt(ok, 10));
    }
}

static bool hexToBin(const QString &hex, QByteArray *out) {
    QString s = hex.trimmed();
    if (s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        s = s.mid(2);
    }
    s.remove(QLatin1Char(' '));
    if (s.size() % 2 != 0 || s.isEmpty()) {
        return false;
    }
    QByteArray bin;
    for (int i = 0; i + 1 < s.size(); i += 2) {
        bool ok = false;
        const uchar b = uchar(s.slice(i, 2).toUShort(&ok, 16));
        if (!ok) {
            return false;
        }
        bin.append(char(b));
    }
    if (out) {
        *out = bin;
    }
    return true;
}

bool parseModbusCommandTemplate(const QString &data, ModbusParsedCommand *out) {
    if (!out) {
        return false;
    }
    *out = ModbusParsedCommand{};

    bool fnOk = false;
    bool startOk = false;
    bool maskAndOk = false;
    bool maskOrOk = false;
    bool readAddrOk = false;
    bool readCountOk = false;
    bool countOk = false;
    bool filereadOk = false;
    bool filewriteOk = false;

    QStringList diagnosticsHexParts;

    const auto chunks = data.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (QString chunk : chunks) {
        const auto kv = chunk.split(QLatin1Char('='));
        if (kv.size() != 2) {
            continue;
        }
        const QString key = kv[0].trimmed().toLower();
        const QString val = kv[1].trimmed();
        if (key == "fn") {
            QString normalized = val;
            if (normalized.startsWith("0x", Qt::CaseInsensitive)) {
                normalized = normalized.mid(2);
            }
            const int fnParsed = normalized.toInt(&fnOk, 16);
            out->fn = static_cast<QModbusPdu::FunctionCode>(fnParsed);
        } else if (key == "start") {
            out->startAddr = val.toInt(&startOk);
        } else if (key == "count") {
            out->count = val.toInt(&countOk);
        } else if (key == "values" || key == "registers") {
            out->values.clear();
            for (QString part : val.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                bool okv = false;
                const int p = part.trimmed().toInt(&okv);
                if (!okv || p < 0 || p > 65535) {
                    out->parseError = "Неверное число в values";
                    return false;
                }
                out->values.push_back(quint16(p));
            }
        } else if (key == "maskand") {
            ushort v = 0;
            hexOrDecU16(val, &v, &maskAndOk);
            out->maskAnd = v;
        } else if (key == "maskor") {
            ushort v = 0;
            hexOrDecU16(val, &v, &maskOrOk);
            out->maskOr = v;
        } else if (key == "readstart") {
            out->readAddr = val.toInt(&readAddrOk);
        } else if (key == "readcount") {
            out->readCount = val.toInt(&readCountOk);
        } else if (key == "writestart") {
            bool okws = false;
            out->startAddr = val.toInt(&okws);
            if (okws) {
                startOk = true;
            }
        } else if (key == "writevalues") {
            out->values.clear();
            for (QString part : val.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                bool okv = false;
                const int p = part.trimmed().toInt(&okv);
                if (!okv || p < 0 || p > 65535) {
                    out->parseError = "Неверное число в writevalues";
                    return false;
                }
                out->values.push_back(quint16(p));
            }
        } else if (key == "diagsub") {
            QString n = val;
            if (n.startsWith("0x", Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            bool dOk = false;
            out->diagSubFn = quint16(n.toUInt(&dOk, 16));
            if (!dOk) {
                out->diagSubFn = quint16(n.toUInt(&dOk, 10));
            }
        } else if (key == "diaghex") {
            diagnosticsHexParts << val;
        } else if (key == "meitype") {
            QString n = val;
            if (n.startsWith("0x", Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            out->meiType = uchar(n.toUInt(nullptr, 16));
        } else if (key == "readdevid") {
            out->readDeviceId = uchar(val.toUInt(nullptr));
        } else if (key == "objectid") {
            out->objectId = uchar(val.toUInt(nullptr));
        } else if (key == "fileread") {
            const auto pts = val.split(QLatin1Char(','));
            if (pts.size() != 3) {
                out->parseError = "fileread: ожид.file,record,length";
                return false;
            }
            bool ok1 = false, ok2 = false, ok3 = false;
            out->fileread_file = ushort(pts[0].trimmed().toUInt(&ok1));
            out->fileread_record = ushort(pts[1].trimmed().toUInt(&ok2));
            out->fileread_length = ushort(pts[2].trimmed().toUInt(&ok3));
            if (!ok1 || !ok2 || !ok3) {
                out->parseError = "fileread: неверные числа";
                return false;
            }
            filereadOk = true;
        } else if (key == "filewrite") {
            const auto pts = val.split(QLatin1Char(','));
            if (pts.size() != 2) {
                out->parseError = "filewrite: ожид.file,record";
                return false;
            }
            bool ok1 = false, ok2 = false;
            out->filewrite_file = ushort(pts[0].trimmed().toUInt(&ok1));
            out->filewrite_record = ushort(pts[1].trimmed().toUInt(&ok2));
            if (!ok1 || !ok2) {
                out->parseError = "filewrite: неверные числа";
                return false;
            }
            filewriteOk = true;
        }
    }

    const QString mergedDiagHex = diagnosticsHexParts.join(QString());
    if (!mergedDiagHex.isEmpty()) {
        if (!hexToBin(mergedDiagHex, &out->diagData)) {
            out->parseError = "diaghex: некорректная hex строка";
            return false;
        }
    }

    if (!fnOk || static_cast<int>(out->fn) < 1 || static_cast<int>(out->fn) > 255) {
        out->parseError = "Неверный fn";
        return false;
    }

    const auto fcNeedsWritableStart = [&](QModbusPdu::FunctionCode code) -> bool {
        switch (code) {
        case QModbusPdu::WriteSingleCoil:
        case QModbusPdu::WriteSingleRegister:
        case QModbusPdu::WriteMultipleCoils:
        case QModbusPdu::WriteMultipleRegisters:
        case QModbusPdu::MaskWriteRegister:
        case QModbusPdu::ReadWriteMultipleRegisters:
            return true;
        default:
            return false;
        }
    };

    const auto fcNeedsReadableStart = [&](QModbusPdu::FunctionCode code) -> bool {
        switch (code) {
        case QModbusPdu::ReadCoils:
        case QModbusPdu::ReadDiscreteInputs:
        case QModbusPdu::ReadHoldingRegisters:
        case QModbusPdu::ReadInputRegisters:
        case QModbusPdu::ReadFifoQueue:
            return true;
        default:
            return false;
        }
    };

    if ((fcNeedsReadableStart(out->fn) || fcNeedsWritableStart(out->fn)) && !startOk) {
        out->parseError = "Ожидался start или writestart";
        return false;
    }

    const auto needsCount = [](QModbusPdu::FunctionCode fc) -> bool {
        switch (fc) {
        case QModbusPdu::ReadCoils:
        case QModbusPdu::ReadDiscreteInputs:
        case QModbusPdu::ReadHoldingRegisters:
        case QModbusPdu::ReadInputRegisters:
            return true;
        default:
            return false;
        }
    };

    if (needsCount(out->fn)) {
        if (!countOk && !out->values.isEmpty()) {
            out->count = int(out->values.size());
            countOk = true;
        }
        if (!countOk || out->count <= 0) {
            out->parseError = "Для функции чтения нужен count";
            return false;
        }
    }

    if (out->fn == QModbusPdu::WriteMultipleCoils || out->fn == QModbusPdu::WriteMultipleRegisters) {
        if (out->values.isEmpty()) {
            out->parseError = "Для записи нужны values";
            return false;
        }
    }

    if (out->fn == QModbusPdu::WriteSingleCoil || out->fn == QModbusPdu::WriteSingleRegister) {
        if (out->values.size() != 1) {
            out->parseError = "Для одиночной записи нужно одно значение values";
            return false;
        }
    }

    if (out->fn == QModbusPdu::WriteSingleCoil && out->values[0] > 1u) {
        out->parseError = "Для 0x05 в values допустимы только 0 или 1.";
        return false;
    }
    if (out->fn == QModbusPdu::WriteMultipleCoils) {
        for (quint16 v : out->values) {
            if (v > 1u) {
                out->parseError = "Для 0x0F каждое значение в values — только 0 или 1.";
                return false;
            }
        }
    }

    if (out->fn == QModbusPdu::MaskWriteRegister && !(maskAndOk && maskOrOk)) {
        out->parseError = "Для Mask Write нужны maskAnd и maskOr";
        return false;
    }

    if (out->fn == QModbusPdu::ReadWriteMultipleRegisters) {
        if (!readAddrOk || !readCountOk || out->readCount <= 0) {
            out->parseError = "Для 0x17 нужны readStart и readCount>0";
            return false;
        }
        if (!startOk || out->values.isEmpty()) {
            out->parseError = "Для 0x17 нужны writestart и writevalues/values";
            return false;
        }
    }

    if (out->fn == QModbusPdu::ReadFileRecord && (!filereadOk || out->fileread_length == 0)) {
        out->parseError = "Для 0x14 нужен fileread=file,record,length";
        return false;
    }

    if (out->fn == QModbusPdu::WriteFileRecord) {
        if (!filewriteOk || out->values.isEmpty()) {
            out->parseError = "Для 0x15 нужны filewrite=file,record и values";
            return false;
        }
        if (countOk && int(out->values.size()) != out->count) {
            out->parseError = "Для 0x15 число значений в values должно совпадать с count";
            return false;
        }
    }

    return true;
}
