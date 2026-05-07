#include <QCoreApplication>
#include <QEventLoop>
#include <QModbusDataUnit>
#include <QModbusReply>
#include <QModbusTcpClient>
#include <QTimer>
#include <QVariant>
#include <iostream>

int main(int argc, char *argv[]) {
    QCoreApplication app(argc, argv);

    QModbusTcpClient client;
    client.setConnectionParameter(QModbusDevice::NetworkAddressParameter, QVariant("127.0.0.1"));
    client.setConnectionParameter(QModbusDevice::NetworkPortParameter, QVariant(1502));
    client.setTimeout(1000);
    client.setNumberOfRetries(1);

    if (!client.connectDevice()) {
        std::cerr << "ошибка подключения: " << client.errorString().toStdString() << "\n";
        return 1;
    }

    if (client.state() != QModbusDevice::ConnectedState) {
        QEventLoop connectLoop;
        QTimer connectTimeout;
        connectTimeout.setSingleShot(true);
        QObject::connect(&connectTimeout, &QTimer::timeout, &connectLoop, &QEventLoop::quit);
        QObject::connect(&client, &QModbusClient::stateChanged, &connectLoop, [&](QModbusDevice::State st) {
            if (st == QModbusDevice::ConnectedState) {
                connectLoop.quit();
            }
        });
        connectTimeout.start(3000);
        connectLoop.exec();
        if (!connectTimeout.isActive()) {
            std::cerr << "таймаут подключения\n";
            return 4;
        }
    }

    QModbusDataUnit req(QModbusDataUnit::HoldingRegisters, 0, 4);
    auto *reply = client.sendReadRequest(req, 1);
    if (!reply) {
        std::cerr << "ошибка sendReadRequest\n";
        return 2;
    }

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QModbusReply::finished, &loop, &QEventLoop::quit);
    timeout.start(3000);
    loop.exec();

    if (timeout.isActive() && reply->error() == QModbusDevice::NoError) {
        auto result = reply->result();
        std::cout << "ok значения:";
        for (uint i = 0; i < result.valueCount(); ++i) {
            std::cout << " " << result.value(i);
        }
        std::cout << "\n";
        reply->deleteLater();
        client.disconnectDevice();
        return 0;
    }

    std::cerr << "ошибка чтения: " << reply->errorString().toStdString() << "\n";
    reply->deleteLater();
    client.disconnectDevice();
    return 3;
}
