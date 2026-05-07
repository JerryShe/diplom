#pragma once

#include <QDialog>
#include <QModbusPdu>

class QLineEdit;
class QTextEdit;
class QSpinBox;
class QComboBox;
class QLabel;
class QDialogButtonBox;
class QWidget;

class EditMessageDialog : public QDialog {
    Q_OBJECT
public:
    explicit EditMessageDialog(QWidget *parent = nullptr, bool addCommand = true);

    QString templateName() const;
    QString templateDescription() const;
    QString templateData() const;
    void setTemplateFields(const QString &name, const QString &description, const QString &data);

private:
    QModbusPdu::FunctionCode currentFunctionCode() const;
    bool validateByFunction(QString *errorText = nullptr) const;
    void updateFieldAvailability();
    void updateValidationState();

    QLineEdit *nameEdit_{};
    QTextEdit *descriptionEdit_{};
    QComboBox *functionBox_{};
    QSpinBox *customFunctionBox_{};
    QLabel *startLabel_{};
    QSpinBox *startRegisterBox_{};
    QLabel *countLabel_{};
    QSpinBox *countBox_{};
    QLabel *valuesLabel_{};
    QLineEdit *valuesEdit_{};

    QWidget *groupRw_{};
    QLabel *rwReadStartLabel_{};
    QSpinBox *readStartSpin_{};
    QLabel *rwReadCountLabel_{};
    QSpinBox *readCountSpin_{};
    QLabel *rwWriteStartLabel_{};
    QSpinBox *writeStartSpin_{};

    QWidget *groupMask_{};
    QSpinBox *maskAndSpin_{};
    QSpinBox *maskOrSpin_{};

    QWidget *groupFileRead_{};
    QSpinBox *fileReadFileSpin_{};
    QSpinBox *fileReadRecordSpin_{};
    QSpinBox *fileReadLengthSpin_{};

    QWidget *groupFileWrite_{};
    QSpinBox *fileWriteFileSpin_{};
    QSpinBox *fileWriteRecordSpin_{};

    QWidget *groupDiag_{};
    QSpinBox *diagSubSpin_{};
    QLineEdit *diagHexEdit_{};

    QWidget *groupMei_{};
    QSpinBox *meiTypeSpin_{};
    QSpinBox *readDeviceIdSpin_{};
    QSpinBox *objectIdSpin_{};

    QLabel *validationLabel_{};
    QDialogButtonBox *buttonBox_{};
    bool addCommand_{true};
};
