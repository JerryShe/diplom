#include "DbInterface.h"
#include <QFile>
#include <QSqlQuery>
#include <QSqlRecord>
#include <QSqlTableModel>
#include <QTextStream>
#include <QVariant>

DbInterface::DbInterface() = default;

DbInterface::~DbInterface() { if (db_.isOpen()) db_.close(); }

bool DbInterface::init(const QString &dbPath) {
    db_ = QSqlDatabase::addDatabase("QSQLITE", "modbus_cache_connection");
    db_.setDatabaseName(dbPath);
    if (!db_.open()) return false;
    QSqlQuery q(db_);
    const bool created = q.exec("CREATE TABLE IF NOT EXISTS message_log (id INTEGER PRIMARY KEY AUTOINCREMENT, ts TEXT NOT NULL, direction TEXT NOT NULL, raw_hex TEXT NOT NULL, decoded TEXT NOT NULL)");
    if (!created) {
        return false;
    }
    if (!logModel_) {
        logModel_ = new QSqlTableModel(nullptr, db_);
        logModel_->setTable("message_log");
        logModel_->setEditStrategy(QSqlTableModel::OnManualSubmit);
        logModel_->setSort(0, Qt::AscendingOrder);
    }
    return logModel_->select();
}

bool DbInterface::insert(const LogEntry &message) {
    if (!db_.isOpen() || !logModel_) return false;
    QSqlRecord record = logModel_->record();
    record.setValue("ts", message.timestamp);
    record.setValue("direction", message.direction);
    record.setValue("raw_hex", message.rawHex);
    record.setValue("decoded", message.decoded);
    if (!logModel_->insertRecord(-1, record)) {
        return false;
    }
    return logModel_->submitAll();
}

QSqlTableModel *DbInterface::logModel() const {
    return logModel_;
}

bool DbInterface::exportToCsv(const QString &filePath) const {
    const auto messages = allMessages();
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }

    auto escapeCsv = [](const QString &value) {
        QString escaped = value;
        escaped.replace("\"", "\"\"");
        return "\"" + escaped + "\"";
    };

    QTextStream out(&file);
    out << "timestamp,direction,rawHex,decoded\n";
    for (const auto &msg : messages) {
        out << escapeCsv(msg.timestamp) << ","
            << escapeCsv(msg.direction) << ","
            << escapeCsv(msg.rawHex) << ","
            << escapeCsv(msg.decoded) << "\n";
    }
    file.close();
    return true;
}

QList<LogEntry> DbInterface::allMessages() const {
    QList<LogEntry> out;
    if (!db_.isOpen()) return out;
    QSqlQuery q(db_);
    q.prepare("SELECT ts, direction, raw_hex, decoded FROM message_log ORDER BY id ASC");
    if (!q.exec()) return out;
    while (q.next()) {
        LogEntry m;
        m.timestamp = q.value(0).toString();
        m.direction = q.value(1).toString();
        m.rawHex = q.value(2).toString();
        m.decoded = q.value(3).toString();
        out.push_back(m);
    }
    return out;
}

bool DbInterface::clearAll() {
    if (!db_.isOpen()) return false;
    QSqlQuery q(db_);
    return q.exec("DELETE FROM message_log");
}
