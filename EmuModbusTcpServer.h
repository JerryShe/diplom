#pragma once

#include <QModbusPdu>
#include <QModbusResponse>
#include <QModbusTcpServer>

#include "EmuPduHandler.h"
#include "EmuState.h"

class EmuModbusTcpServer : public QModbusTcpServer {
public:
    explicit EmuModbusTcpServer(EmuState *state, QObject *parent = nullptr)
        : QModbusTcpServer(parent), state_(state) {}

protected:
    QModbusResponse processRequest(const QModbusPdu &request) override {
        if (state_) {
            if (auto r = emuTryHandleSpecialPdu(this, request, state_)) {
                return *r;
            }
            const auto fc = request.functionCode();
            if (fc == QModbusPdu::ReadFifoQueue) {
                state_->touchCommEvent(0x18);
            } else if (fc == QModbusPdu::MaskWriteRegister) {
                state_->touchCommEvent(0x16);
            } else if (fc == QModbusPdu::EncapsulatedInterfaceTransport) {
                state_->touchCommEvent(0x2B);
                emuPushDeviceIdentificationFromState(this, state_);
            }
        }
        return QModbusTcpServer::processRequest(request);
    }

private:
    EmuState *state_ = nullptr;
};
