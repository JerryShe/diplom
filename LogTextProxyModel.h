#pragma once

#include <QIdentityProxyModel>

class LogTextProxyModel : public QIdentityProxyModel {
    Q_OBJECT
public:
    enum class Mode {
        Raw,
        Decoded,
        Exchange
    };

    explicit LogTextProxyModel(Mode mode, QObject *parent = nullptr);
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
    Mode mode_;
};
