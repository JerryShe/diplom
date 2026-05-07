#include "EditMessageDialog.h"
#include "ModbusFunctions.h"

#include <QModbusPdu>
#include <QVariant>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QComboBox>
#include <QFormLayout>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTextEdit>
#include <QVBoxLayout>

namespace {
static QString fnKey(QModbusPdu::FunctionCode fn) {
    return QString("fn=0x%1")
        .arg(QString::number(static_cast<int>(fn), 16).toUpper().rightJustified(2, QLatin1Char('0')));
}

static QString normalizeCsvInts(const QString &text) {
    QStringList normalized;
    const auto parts = text.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const auto &part : parts) {
        normalized << QString::number(part.trimmed().toInt());
    }
    return normalized.join(QLatin1Char(','));
}

static bool isHexByteString(const QString &s) {
    QString t = s.trimmed();
    if (t.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
        t = t.mid(2);
    }
    t.remove(QLatin1Char(' '));
    if (t.isEmpty()) {
        return true;
    }
    if (t.size() % 2 != 0) {
        return false;
    }
    static const QRegularExpression re("^[0-9A-Fa-f]+$");
    return re.match(t).hasMatch();
}
}

EditMessageDialog::EditMessageDialog(QWidget *parent, bool addCommand) : QDialog(parent), addCommand_(addCommand) {
    setWindowTitle(addCommand_ ? QLatin1String("Добавить команду") : QLatin1String("Отправить команду вручную"));
    auto *layout = new QVBoxLayout(this);

    if (addCommand_) {
        nameEdit_ = new QLineEdit(this);
        descriptionEdit_ = new QTextEdit(this);
        descriptionEdit_->setMaximumHeight(100);
        layout->addWidget(new QLabel("Название"));
        layout->addWidget(nameEdit_);
        layout->addWidget(new QLabel("Описание"));
        layout->addWidget(descriptionEdit_);
    }

    functionBox_ = new QComboBox(this);
    for (const auto &[code, title] : kFunctionMap) {
        functionBox_->addItem(title, code);
    }
    functionBox_->addItem("Кастомная функция", -1);
    customFunctionBox_ = new QSpinBox(this);
    customFunctionBox_->setRange(1, 255);
    customFunctionBox_->setValue(3);
    customFunctionBox_->setPrefix("0x");
    customFunctionBox_->setDisplayIntegerBase(16);
    customFunctionBox_->setEnabled(false);

    startLabel_ = new QLabel("Стартовый адрес (start / writestart для 0x17/файла)");
    startRegisterBox_ = new QSpinBox(this);
    startRegisterBox_->setRange(0, 65535);
    startRegisterBox_->setValue(0);

    countLabel_ = new QLabel("Количество");
    countBox_ = new QSpinBox(this);
    countBox_->setRange(1, 2000);
    countBox_->setValue(4);

    valuesLabel_ = new QLabel("Значения (values / writevalues)");
    valuesEdit_ = new QLineEdit(this);
    valuesEdit_->setPlaceholderText("Через запятую: 1,0,1 или 10,20,30");

    groupRw_ = new QGroupBox("Функция 0x17: чтение и запись", this);
    {
        auto *gf = new QFormLayout(groupRw_);
        readStartSpin_ = new QSpinBox(groupRw_);
        readStartSpin_->setRange(0, 65535);
        readCountSpin_ = new QSpinBox(groupRw_);
        readCountSpin_->setRange(1, 125);
        writeStartSpin_ = new QSpinBox(groupRw_);
        writeStartSpin_->setRange(0, 65535);
        rwReadStartLabel_ = new QLabel("readstart");
        rwReadCountLabel_ = new QLabel("readcount");
        rwWriteStartLabel_ = new QLabel("writestart");
        gf->addRow(rwReadStartLabel_, readStartSpin_);
        gf->addRow(rwReadCountLabel_, readCountSpin_);
        gf->addRow(rwWriteStartLabel_, writeStartSpin_);
    }

    groupMask_ = new QGroupBox("Функция 0x22: маска", this);
    {
        auto *gf = new QFormLayout(groupMask_);
        maskAndSpin_ = new QSpinBox(groupMask_);
        maskAndSpin_->setRange(0, 65535);
        maskAndSpin_->setDisplayIntegerBase(16);
        maskAndSpin_->setPrefix("0x");
        maskOrSpin_ = new QSpinBox(groupMask_);
        maskOrSpin_->setRange(0, 65535);
        maskOrSpin_->setDisplayIntegerBase(16);
        maskOrSpin_->setPrefix("0x");
        maskAndSpin_->setValue(0xFFFF);
        gf->addRow("maskAnd", maskAndSpin_);
        gf->addRow("maskOr", maskOrSpin_);
    }

    groupFileRead_ = new QGroupBox("Функция 0x14: fileread=file,record,length", this);
    {
        auto *row = new QHBoxLayout(groupFileRead_);
        fileReadFileSpin_ = new QSpinBox(groupFileRead_);
        fileReadRecordSpin_ = new QSpinBox(groupFileRead_);
        fileReadLengthSpin_ = new QSpinBox(groupFileRead_);
        for (auto *s : {fileReadFileSpin_, fileReadRecordSpin_, fileReadLengthSpin_}) {
            s->setRange(0, 65535);
        }
        fileReadLengthSpin_->setValue(4);
        row->addWidget(new QLabel("file"));
        row->addWidget(fileReadFileSpin_);
        row->addWidget(new QLabel("record"));
        row->addWidget(fileReadRecordSpin_);
        row->addWidget(new QLabel("length"));
        row->addWidget(fileReadLengthSpin_);
    }

    groupFileWrite_ = new QGroupBox("Функция 0x15: filewrite=file,record; поле «Количество» = число слов", this);
    {
        auto *row = new QHBoxLayout(groupFileWrite_);
        fileWriteFileSpin_ = new QSpinBox(groupFileWrite_);
        fileWriteRecordSpin_ = new QSpinBox(groupFileWrite_);
        fileWriteFileSpin_->setRange(0, 65535);
        fileWriteRecordSpin_->setRange(0, 65535);
        row->addWidget(new QLabel("file"));
        row->addWidget(fileWriteFileSpin_);
        row->addWidget(new QLabel("record"));
        row->addWidget(fileWriteRecordSpin_);
    }

    groupDiag_ = new QGroupBox("Функция 0x08: диагностика", this);
    {
        auto *gf = new QFormLayout(groupDiag_);
        diagSubSpin_ = new QSpinBox(groupDiag_);
        diagSubSpin_->setRange(0, 65535);
        diagSubSpin_->setDisplayIntegerBase(16);
        diagSubSpin_->setPrefix("0x");
        diagHexEdit_ = new QLineEdit(groupDiag_);
        diagHexEdit_->setPlaceholderText("diaghex, напр. AABBCC или 0x1122");
        gf->addRow("diagsub", diagSubSpin_);
        gf->addRow("diaghex", diagHexEdit_);
    }

    groupMei_ = new QGroupBox("Функция 0x2B: Read Device ID", this);
    {
        auto *gf = new QFormLayout(groupMei_);
        meiTypeSpin_ = new QSpinBox(groupMei_);
        readDeviceIdSpin_ = new QSpinBox(groupMei_);
        objectIdSpin_ = new QSpinBox(groupMei_);
        meiTypeSpin_->setRange(0, 255);
        readDeviceIdSpin_->setRange(0, 255);
        objectIdSpin_->setRange(0, 255);
        meiTypeSpin_->setValue(0x0E);
        readDeviceIdSpin_->setValue(1);
        objectIdSpin_->setValue(0);
        gf->addRow("meitype", meiTypeSpin_);
        gf->addRow("readdevid", readDeviceIdSpin_);
        gf->addRow("objectid", objectIdSpin_);
    }

    validationLabel_ = new QLabel(this);
    validationLabel_->setStyleSheet("color: #c62828;");
    validationLabel_->setWordWrap(true);

    layout->addWidget(new QLabel("Функция Modbus"));
    layout->addWidget(functionBox_);
    layout->addWidget(new QLabel("Кастомный код функции"));
    layout->addWidget(customFunctionBox_);
    layout->addWidget(startLabel_);
    layout->addWidget(startRegisterBox_);
    layout->addWidget(countLabel_);
    layout->addWidget(countBox_);
    layout->addWidget(valuesLabel_);
    layout->addWidget(valuesEdit_);
    layout->addWidget(groupMask_);
    layout->addWidget(groupRw_);
    layout->addWidget(groupFileRead_);
    layout->addWidget(groupFileWrite_);
    layout->addWidget(groupDiag_);
    layout->addWidget(groupMei_);
    layout->addWidget(validationLabel_);

    buttonBox_ = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox_, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox_, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(valuesEdit_, &QLineEdit::textChanged, this, &EditMessageDialog::updateValidationState);
    if (nameEdit_) {
        connect(nameEdit_, &QLineEdit::textChanged, this, &EditMessageDialog::updateValidationState);
    }
    connect(functionBox_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &EditMessageDialog::updateValidationState);
    for (auto *s : {customFunctionBox_, startRegisterBox_, countBox_, maskAndSpin_, maskOrSpin_, readStartSpin_,
            readCountSpin_, writeStartSpin_, fileReadFileSpin_, fileReadRecordSpin_, fileReadLengthSpin_,
            fileWriteFileSpin_, fileWriteRecordSpin_, diagSubSpin_, meiTypeSpin_, readDeviceIdSpin_, objectIdSpin_}) {
        connect(s, qOverload<int>(&QSpinBox::valueChanged), this, &EditMessageDialog::updateValidationState);
    }
    connect(diagHexEdit_, &QLineEdit::textChanged, this, &EditMessageDialog::updateValidationState);
    layout->addWidget(buttonBox_);
    updateValidationState();
}

QString EditMessageDialog::templateName() const {
    return nameEdit_ ? nameEdit_->text().trimmed() : QString();
}

QString EditMessageDialog::templateDescription() const {
    return descriptionEdit_ ? descriptionEdit_->toPlainText().trimmed() : QString();
}

QString EditMessageDialog::templateData() const {
    const QModbusPdu::FunctionCode fn = currentFunctionCode();
    const QString fk = fnKey(fn);

    switch (fn) {
    case QModbusPdu::ReadExceptionStatus:
    case QModbusPdu::GetCommEventCounter:
    case QModbusPdu::GetCommEventLog:
    case QModbusPdu::ReportServerId:
        return fk;
    case QModbusPdu::Diagnostics: {
        QString t = QString("%1;diagsub=0x%2")
                        .arg(fk)
                        .arg(QString::number(diagSubSpin_->value(), 16).toUpper().rightJustified(4, QLatin1Char('0')));
        const QString dh = diagHexEdit_->text().trimmed();
        if (!dh.isEmpty()) {
            t += QString(";diaghex=%1").arg(dh);
        }
        return t;
    }
    case QModbusPdu::ReadFileRecord:
        return QString("%1;fileread=%2,%3,%4")
            .arg(fk)
            .arg(fileReadFileSpin_->value())
            .arg(fileReadRecordSpin_->value())
            .arg(fileReadLengthSpin_->value());
    case QModbusPdu::WriteFileRecord:
        return QString("%1;filewrite=%2,%3;count=%4;values=%5")
            .arg(fk)
            .arg(fileWriteFileSpin_->value())
            .arg(fileWriteRecordSpin_->value())
            .arg(countBox_->value())
            .arg(normalizeCsvInts(valuesEdit_->text()));
    case QModbusPdu::MaskWriteRegister:
        return QString("%1;start=%2;maskand=0x%3;maskor=0x%4")
            .arg(fk)
            .arg(startRegisterBox_->value())
            .arg(QString::number(maskAndSpin_->value(), 16).toUpper().rightJustified(4, QLatin1Char('0')))
            .arg(QString::number(maskOrSpin_->value(), 16).toUpper().rightJustified(4, QLatin1Char('0')));
    case QModbusPdu::ReadWriteMultipleRegisters:
        return QString("%1;readstart=%2;readcount=%3;writestart=%4;writevalues=%5")
            .arg(fk)
            .arg(readStartSpin_->value())
            .arg(readCountSpin_->value())
            .arg(writeStartSpin_->value())
            .arg(normalizeCsvInts(valuesEdit_->text()));
    case QModbusPdu::ReadFifoQueue:
        return QString("%1;start=%2").arg(fk).arg(startRegisterBox_->value());
    case QModbusPdu::EncapsulatedInterfaceTransport:
        return QString("%1;meitype=0x%2;readdevid=%3;objectid=%4")
            .arg(fk)
            .arg(QString::number(meiTypeSpin_->value(), 16).toUpper().rightJustified(2, QLatin1Char('0')))
            .arg(readDeviceIdSpin_->value())
            .arg(objectIdSpin_->value());
    default:
        break;
    }

    const bool isRead = (fn == QModbusPdu::ReadCoils || fn == QModbusPdu::ReadDiscreteInputs
                         || fn == QModbusPdu::ReadHoldingRegisters || fn == QModbusPdu::ReadInputRegisters);
    if (isRead) {
        return QString("%1;start=%2;count=%3").arg(fk).arg(startRegisterBox_->value()).arg(countBox_->value());
    }
    return QString("%1;start=%2;values=%3")
        .arg(fk)
        .arg(startRegisterBox_->value())
        .arg(normalizeCsvInts(valuesEdit_->text()));
}

void EditMessageDialog::setTemplateFields(const QString &name, const QString &description, const QString &data) {
    if (addCommand_) {
        setWindowTitle("Редактировать команду");
    }

    maskAndSpin_->setValue(0xFFFF);
    maskOrSpin_->setValue(0);
    readStartSpin_->setValue(0);
    readCountSpin_->setValue(1);
    writeStartSpin_->setValue(0);
    fileReadFileSpin_->setValue(0);
    fileReadRecordSpin_->setValue(0);
    fileReadLengthSpin_->setValue(4);
    fileWriteFileSpin_->setValue(0);
    fileWriteRecordSpin_->setValue(0);
    diagSubSpin_->setValue(0);
    diagHexEdit_->clear();
    meiTypeSpin_->setValue(0x0E);
    readDeviceIdSpin_->setValue(1);
    objectIdSpin_->setValue(0);

    if (nameEdit_) {
        nameEdit_->setText(name);
    }
    if (descriptionEdit_) {
        descriptionEdit_->setPlainText(description);
    }

    int start = 0;
    int count = 4;
    int fnRaw = static_cast<int>(QModbusPdu::ReadHoldingRegisters);
    QString values;
    int writestart = -1;
    bool countKeySeen = false;

    const auto chunks = data.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const auto &chunk : chunks) {
        const auto kv = chunk.split(QLatin1Char('='), Qt::KeepEmptyParts);
        if (kv.size() != 2) {
            continue;
        }
        const auto key = kv[0].trimmed().toLower();
        const auto value = kv[1].trimmed();
        if (key == "fn") {
            bool ok = false;
            QString normalized = value;
            if (normalized.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
                normalized = normalized.mid(2);
            }
            fnRaw = normalized.toInt(&ok, 16);
            if (!ok) {
                fnRaw = static_cast<int>(QModbusPdu::ReadHoldingRegisters);
            }
        } else if (key == "start") {
            bool ok = false;
            const int parsed = value.toInt(&ok);
            if (ok && parsed >= 0 && parsed <= 65535) {
                start = parsed;
            }
        } else if (key == "count") {
            bool ok = false;
            const int parsed = value.toInt(&ok);
            if (ok && parsed > 0) {
                count = parsed;
                countKeySeen = true;
            }
        } else if (key == "values" || key == "registers") {
            values = value;
        } else if (key == "writevalues") {
            values = value;
        } else if (key == "maskand") {
            bool ok = false;
            QString n = value;
            if (n.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            const int v = n.toInt(&ok, 16);
            if (ok) {
                maskAndSpin_->setValue(v);
            }
        } else if (key == "maskor") {
            bool ok = false;
            QString n = value;
            if (n.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            const int v = n.toInt(&ok, 16);
            if (ok) {
                maskOrSpin_->setValue(v);
            }
        } else if (key == "readstart") {
            bool ok = false;
            const int v = value.toInt(&ok);
            if (ok) {
                readStartSpin_->setValue(v);
            }
        } else if (key == "readcount") {
            bool ok = false;
            const int v = value.toInt(&ok);
            if (ok) {
                readCountSpin_->setValue(v);
            }
        } else if (key == "writestart") {
            bool ok = false;
            writestart = value.toInt(&ok);
            if (!ok) {
                writestart = -1;
            }
        } else if (key == "diagsub") {
            QString n = value;
            if (n.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            bool ok = false;
            const int dv = n.toInt(&ok, 16);
            if (ok) {
                diagSubSpin_->setValue(dv);
            }
        } else if (key == "diaghex") {
            diagHexEdit_->setText(value);
        } else if (key == "meitype") {
            QString n = value;
            if (n.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) {
                n = n.mid(2);
            }
            bool ok = false;
            const uint mt = n.toUInt(&ok, 16);
            if (ok) {
                meiTypeSpin_->setValue(int(mt));
            }
        } else if (key == "readdevid") {
            readDeviceIdSpin_->setValue(value.toUInt());
        } else if (key == "objectid") {
            objectIdSpin_->setValue(value.toUInt());
        } else if (key == "fileread") {
            const auto pts = value.split(QLatin1Char(','));
            if (pts.size() == 3) {
                fileReadFileSpin_->setValue(pts[0].trimmed().toUInt());
                fileReadRecordSpin_->setValue(pts[1].trimmed().toUInt());
                fileReadLengthSpin_->setValue(pts[2].trimmed().toUInt());
            }
        } else if (key == "filewrite") {
            const auto pts = value.split(QLatin1Char(','));
            if (pts.size() == 2) {
                fileWriteFileSpin_->setValue(pts[0].trimmed().toUInt());
                fileWriteRecordSpin_->setValue(pts[1].trimmed().toUInt());
            }
        }
    }

    const QModbusPdu::FunctionCode fn = static_cast<QModbusPdu::FunctionCode>(fnRaw);

    if (fn == QModbusPdu::WriteFileRecord && !values.isEmpty() && !countKeySeen) {
        const int vs = QString(values).split(QLatin1Char(','), Qt::SkipEmptyParts).size();
        if (vs > 0) {
            count = vs;
        }
    }

    const int idx = functionBox_->findData(static_cast<uint>(fn));
    if (idx >= 0) {
        functionBox_->setCurrentIndex(idx);
    } else {
        const int customIdx = functionBox_->findData(-1);
        if (customIdx >= 0) {
            functionBox_->setCurrentIndex(customIdx);
        }
        customFunctionBox_->setValue(fnRaw);
    }
    startRegisterBox_->setValue(start);
    if (writestart >= 0 && writestart <= 65535) {
        writeStartSpin_->setValue(writestart);
        if (fn == QModbusPdu::ReadWriteMultipleRegisters) {
            startRegisterBox_->setValue(writestart);
        }
    }
    countBox_->setValue(count);
    valuesEdit_->setText(values);
    updateValidationState();
}

QModbusPdu::FunctionCode EditMessageDialog::currentFunctionCode() const {
    const QVariant v = functionBox_->currentData();
    if (v.toInt() == -1) {
        return static_cast<QModbusPdu::FunctionCode>(customFunctionBox_->value());
    }
    return static_cast<QModbusPdu::FunctionCode>(v.toUInt());
}

bool EditMessageDialog::validateByFunction(QString *errorText) const {
    const QModbusPdu::FunctionCode fn = currentFunctionCode();

    if (fn == QModbusPdu::ReadExceptionStatus || fn == QModbusPdu::GetCommEventCounter
        || fn == QModbusPdu::GetCommEventLog || fn == QModbusPdu::ReportServerId) {
        return true;
    }

    if (fn == QModbusPdu::Diagnostics) {
        if (!isHexByteString(diagHexEdit_->text())) {
            if (errorText) {
                *errorText = "diaghex: чётная длина, только hex-цифры.";
            }
            return false;
        }
        return true;
    }

    if (fn == QModbusPdu::ReadFileRecord) {
        if (fileReadLengthSpin_->value() <= 0) {
            if (errorText) {
                *errorText = "Длина чтения файла должна быть > 0.";
            }
            return false;
        }
        return true;
    }

    if (fn == QModbusPdu::WriteFileRecord) {
        const auto body = valuesEdit_->text().trimmed();
        if (body.isEmpty()) {
            if (errorText) {
                *errorText = "Укажите values для записи файла.";
            }
            return false;
        }
        static const QRegularExpression re("^\\s*\\d+\\s*(,\\s*\\d+\\s*)*$");
        if (!re.match(body).hasMatch()) {
            if (errorText) {
                *errorText = "Формат values: числа через запятую.";
            }
            return false;
        }
        const QStringList parts = body.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const auto &t : parts) {
            bool ok = false;
            const int v = t.trimmed().toInt(&ok);
            if (!ok || v < 0 || v > 65535) {
                if (errorText) {
                    *errorText = "Значения 0..65535.";
                }
                return false;
            }
        }
        if (parts.size() != countBox_->value()) {
            if (errorText) {
                *errorText = "Число слов в values должно совпадать с полем «Количество».";
            }
            return false;
        }
        return true;
    }

    if (fn == QModbusPdu::MaskWriteRegister) {
        return true;
    }

    if (fn == QModbusPdu::ReadWriteMultipleRegisters) {
        if (readCountSpin_->value() < 1 || readCountSpin_->value() > 125) {
            if (errorText) {
                *errorText = "readcount: 1..125.";
            }
            return false;
        }
        const auto body = valuesEdit_->text().trimmed();
        if (body.isEmpty()) {
            if (errorText) {
                *errorText = "Нужны writevalues (поле значений).";
            }
            return false;
        }
        static const QRegularExpression re("^\\s*\\d+\\s*(,\\s*\\d+\\s*)*$");
        if (!re.match(body).hasMatch()) {
            if (errorText) {
                *errorText = "Формат значений: числа через запятую.";
            }
            return false;
        }
        return true;
    }

    if (fn == QModbusPdu::EncapsulatedInterfaceTransport) {
        return true;
    }

    if (fn == QModbusPdu::ReadFifoQueue) {
        return true;
    }

    const bool isRead = (fn == QModbusPdu::ReadCoils || fn == QModbusPdu::ReadDiscreteInputs
                         || fn == QModbusPdu::ReadHoldingRegisters || fn == QModbusPdu::ReadInputRegisters);
    const bool isWrite = (fn == QModbusPdu::WriteSingleCoil || fn == QModbusPdu::WriteSingleRegister
                          || fn == QModbusPdu::WriteMultipleCoils || fn == QModbusPdu::WriteMultipleRegisters);

    if (isRead) {
        const int c = countBox_->value();
        const int limit =
            (fn == QModbusPdu::ReadCoils || fn == QModbusPdu::ReadDiscreteInputs) ? 2000 : 125;
        if (c < 1 || c > limit) {
            if (errorText) {
                *errorText = "Некорректное количество для функции чтения.";
            }
            return false;
        }
        return true;
    }

    if (!isWrite) {
        return true;
    }

    const auto body = valuesEdit_->text().trimmed();
    if (body.isEmpty()) {
        if (errorText) {
            *errorText = "Укажите значения для записи.";
        }
        return false;
    }
    static const QRegularExpression re("^\\s*\\d+\\s*(,\\s*\\d+\\s*)*$");
    if (!re.match(body).hasMatch()) {
        if (errorText) {
            *errorText = "Формат значений: числа через запятую.";
        }
        return false;
    }
    const auto vals = body.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if ((fn == QModbusPdu::WriteSingleCoil || fn == QModbusPdu::WriteSingleRegister) && vals.size() != 1) {
        if (errorText) {
            *errorText = "Для одиночной записи укажите ровно одно число.";
        }
        return false;
    }
    for (const auto &t : vals) {
        bool ok = false;
        const int v = t.trimmed().toInt(&ok);
        if (!ok || v < 0 || v > 65535) {
            if (errorText) {
                *errorText = "Значения 0..65535.";
            }
            return false;
        }
        if ((fn == QModbusPdu::WriteSingleCoil || fn == QModbusPdu::WriteMultipleCoils) && v != 0 && v != 1) {
            if (errorText) {
                *errorText = "Для coil значения только 0 или 1.";
            }
            return false;
        }
    }
    return true;
}

void EditMessageDialog::updateFieldAvailability() {
    const QModbusPdu::FunctionCode fn = currentFunctionCode();
    const bool isCustom = functionBox_->currentData().toInt() == -1;

    auto hideAllExtras = [&] {
        groupMask_->hide();
        groupRw_->hide();
        groupFileRead_->hide();
        groupFileWrite_->hide();
        groupDiag_->hide();
        groupMei_->hide();
    };

    hideAllExtras();

    const bool isRead = (fn == QModbusPdu::ReadCoils || fn == QModbusPdu::ReadDiscreteInputs
                         || fn == QModbusPdu::ReadHoldingRegisters || fn == QModbusPdu::ReadInputRegisters);
    const bool isWrite = (fn == QModbusPdu::WriteSingleCoil || fn == QModbusPdu::WriteSingleRegister
                          || fn == QModbusPdu::WriteMultipleCoils || fn == QModbusPdu::WriteMultipleRegisters);

    customFunctionBox_->setEnabled(isCustom);

    if (fn == QModbusPdu::MaskWriteRegister) {
        groupMask_->show();
        startLabel_->setText("Регистр для Mask Write (start)");
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }
    if (fn == QModbusPdu::ReadWriteMultipleRegisters) {
        groupRw_->show();
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->setText("writevalues");
        valuesLabel_->show();
        valuesEdit_->show();
        valuesEdit_->setEnabled(true);
        return;
    }
    if (fn == QModbusPdu::ReadFileRecord) {
        groupFileRead_->show();
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }
    if (fn == QModbusPdu::WriteFileRecord) {
        groupFileWrite_->show();
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->setText("Количество слов записи");
        countLabel_->show();
        countBox_->setRange(1, 125);
        countBox_->show();
        countBox_->setEnabled(true);
        valuesLabel_->setText("values (слова записи)");
        valuesLabel_->show();
        valuesEdit_->show();
        valuesEdit_->setEnabled(true);
        return;
    }
    if (fn == QModbusPdu::Diagnostics) {
        groupDiag_->show();
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }
    if (fn == QModbusPdu::EncapsulatedInterfaceTransport) {
        groupMei_->show();
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }

    if (fn == QModbusPdu::ReadExceptionStatus || fn == QModbusPdu::GetCommEventCounter
        || fn == QModbusPdu::GetCommEventLog || fn == QModbusPdu::ReportServerId) {
        startLabel_->hide();
        startRegisterBox_->hide();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }

    if (fn == QModbusPdu::ReadFifoQueue) {
        startLabel_->setText("Адрес указателя FIFO (start)");
        startLabel_->show();
        startRegisterBox_->show();
        countLabel_->hide();
        countBox_->hide();
        valuesLabel_->hide();
        valuesEdit_->hide();
        return;
    }

    startLabel_->setText("Стартовый регистр / адрес");
    startLabel_->show();
    startRegisterBox_->show();
    countLabel_->show();
    countBox_->show();
    valuesLabel_->show();
    valuesEdit_->show();

    if (isCustom) {
        countBox_->setEnabled(true);
        valuesEdit_->setEnabled(true);
        return;
    }
    countBox_->setEnabled(isRead);
    valuesEdit_->setEnabled(isWrite);
}

void EditMessageDialog::updateValidationState() {
    updateFieldAvailability();
    QString errorText;
    bool valid = true;
    if (addCommand_ && templateName().isEmpty()) {
        valid = false;
        errorText = "Название не должно быть пустым.";
    } else if (!validateByFunction(&errorText)) {
        valid = false;
    }

    validationLabel_->setText(valid ? QString() : errorText);
    if (auto *okBtn = buttonBox_->button(QDialogButtonBox::Ok)) {
        okBtn->setEnabled(valid);
    }
}
