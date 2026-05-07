#include "LogTextProxyModel.h"
#include "DbInterface.h"

#include <QAbstractItemModel>

LogTextProxyModel::LogTextProxyModel(Mode mode, QObject *parent) : QIdentityProxyModel(parent), mode_(mode) {}

QVariant LogTextProxyModel::data(const QModelIndex &index, int role) const {
    if (role != Qt::DisplayRole || !index.isValid()) {
        return QIdentityProxyModel::data(index, role);
    }
    const auto *src = sourceModel();
    if (!src) {
        return {};
    }
    const int row = index.row();
    const QString ts = src->index(row, DbInterface::Timestamp).data().toString();
    const QString dir = src->index(row, DbInterface::Direction).data().toString();
    const QString raw = src->index(row, DbInterface::RawHex).data().toString();
    const QString decoded = src->index(row, DbInterface::Decoded).data().toString();

    if (mode_ == Mode::Raw) {
        return QString("[%1] %2 %3").arg(ts, dir, raw);
    }
    if (mode_ == Mode::Decoded) {
        return QString("[%1] %2").arg(ts, decoded);
    }
    const QString line = (dir == "TX") ? QString("КОМАНДА TX: %1").arg(decoded)
                                        : QString("ОТВЕТ RX: %1").arg(decoded);
    return QString("[%1] %2").arg(ts, line);
}
