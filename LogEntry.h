#pragma once

#include <QString>

struct LogEntry {
    QString timestamp;
    QString direction;
    QString rawHex;
    QString decoded;
};
