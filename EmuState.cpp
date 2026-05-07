#include "EmuState.h"

void EmuState::touchCommEvent(quint16 code) {
    commEventCounter = quint16((int(commEventCounter) + 1) % 65536);
    commEventBuffer.push_back(code);
    if (commEventBuffer.size() > 64) {
        commEventBuffer.remove(0, commEventBuffer.size() - 64);
    }
}

QString EmuState::fileKey(quint16 fileNo, quint16 recordNo) const {
    return QString("%1:%2").arg(fileNo).arg(recordNo);
}
