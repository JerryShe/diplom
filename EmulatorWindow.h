#pragma once

#include <QMainWindow>
#include <QModbusServer>

#include "EmuState.h"

class QComboBox;
class QPushButton;
class QSpinBox;
class QPlainTextEdit;
class QLabel;
class QTableWidget;
class QTabWidget;
class QCheckBox;
class QLineEdit;

class EmulatorWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit EmulatorWindow(QWidget *parent = nullptr);

private:
    void setupUi();
    void log(const QString &line);
    void updateRegisterValues();
    void refreshDataTable(QModbusDataUnit::RegisterType tableType, QTableWidget *table);
    void refreshAllTables();
    void setupServerMap();
    void setupServerSignals();
    void destroyServer();
    void applyFileRecordFromUi();

    QModbusServer *server_{};
    EmuState emuState_;

    QComboBox *modeBox_{};
    QComboBox *comPortBox_{};
    QSpinBox *portBox_{};
    QSpinBox *slaveBox_{};
    QPushButton *startBtn_{};
    QPushButton *stopBtn_{};
    QLabel *statusLabel_{};

    QTabWidget *dataTabs_{};
    QTableWidget *holdingTable_{};
    QTableWidget *inputTable_{};
    QTableWidget *coilTable_{};
    QTableWidget *discreteTable_{};

    QWidget *specialTab_{};
    QSpinBox *exceptionByteSpin_{};
    QSpinBox *diagnosticRegSpin_{};
    QCheckBox *listenOnlyCheck_{};
    QLineEdit *serverIdEdit_{};
    QSpinBox *runIndicatorSpin_{};
    QSpinBox *fileWriteFileSpin_{};
    QSpinBox *fileWriteRecordSpin_{};
    QLineEdit *fileWriteValuesEdit_{};
    QPushButton *fileWriteApplyBtn_{};
    QTableWidget *deviceIdTable_{};

    QPlainTextEdit *logView_{};
};
