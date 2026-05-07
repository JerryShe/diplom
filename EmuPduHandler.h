#pragma once

#include <QModbusPdu>
#include <QModbusResponse>
#include <optional>

class EmuState;
class QModbusServer;

void emuPushDeviceIdentificationFromState(QModbusServer *srv, const EmuState *state);

std::optional<QModbusResponse> emuTryHandleSpecialPdu(QModbusServer *server, const QModbusPdu &request, EmuState *state);
