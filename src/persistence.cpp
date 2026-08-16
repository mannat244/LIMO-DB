#include "persistence.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <chrono>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// SnapshotManager Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
bool SnapshotManager::exists(const string& filePath) const {
    ifstream f(filePath);
    return f.good();
}

void SnapshotManager::save(const Database& db, const string& filePath) {
    nlohmann::json root;
    root["version"] = 1;
    root["timestamp"] = chrono::duration_cast<chrono::seconds>(
        chrono::system_clock::now().time_since_epoch()).count();

    nlohmann::json tablesJson = nlohmann::json::object();
    for (const string& tableName : db.listTables()) {
        shared_ptr<Table> tbl = db.getTable(tableName);
        nlohmann::json tblObj;
        tblObj["name"] = tableName;
        tblObj["schema"] = tbl->getSchemaJson();

        nlohmann::json rows = nlohmann::json::array();
        size_t count = tbl->rowCount();
        for (size_t r = 0; r < count; ++r) {
            rows.push_back(tbl->getRowAsJson(r));
        }
        tblObj["rows"] = rows;
        tablesJson[tableName] = tblObj;
    }
    root["tables"] = tablesJson;

    ofstream out(filePath);
    if (!out.is_open()) {
        throw runtime_error("Failed to write snapshot file: " + filePath);
    }
    out << root.dump(2);
}

void SnapshotManager::loadInto(Database& db, const string& filePath) {
    ifstream in(filePath);
    if (!in.is_open()) {
        throw runtime_error("Failed to read snapshot file: " + filePath);
    }

    nlohmann::json root;
    in >> root;

    if (!root.contains("tables") || !root["tables"].is_object()) {
        return;
    }

    for (const auto& item : root["tables"].items()) {
        string tableName = item.key();
        const auto& tblObj = item.value();

        shared_ptr<Table> tbl = db.createTable(tableName);
        tbl->clear();

        if (tblObj.contains("schema") && tblObj["schema"].is_array()) {
            for (const auto& colInfo : tblObj["schema"]) {
                string cName = colInfo["name"].get<string>();
                DataType cType = dataTypeFromString(colInfo["type"].get<string>());
                if (!tbl->hasColumn(cName)) {
                    tbl->addColumn(cName, cType);
                }
            }
        }

        if (tblObj.contains("rows") && tblObj["rows"].is_array()) {
            for (const auto& rowJson : tblObj["rows"]) {
                tbl->addRow(rowJson);
            }
        }
    }
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// WALManager Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
WALManager::WALManager(const string& filePath) : filePath_(filePath) {}

void WALManager::logInsert(const string& tableName, const nlohmann::json& row) {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::app);
    if (out.is_open()) {
        out << "INSERT\t" << tableName << "\t" << row.dump() << "\n";
    }
}

void WALManager::logUpdate(const string& tableName, size_t rowId, const nlohmann::json& updates) {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::app);
    if (out.is_open()) {
        out << "UPDATE\t" << tableName << "\t" << rowId << "\t" << updates.dump() << "\n";
    }
}

void WALManager::logDelete(const string& tableName, size_t rowId) {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::app);
    if (out.is_open()) {
        out << "DELETE\t" << tableName << "\t" << rowId << "\n";
    }
}

void WALManager::logCreateTable(const string& tableName, const nlohmann::json& schema) {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::app);
    if (out.is_open()) {
        out << "CREATE_TABLE\t" << tableName << "\t" << schema.dump() << "\n";
    }
}

void WALManager::logDropTable(const string& tableName) {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::app);
    if (out.is_open()) {
        out << "DROP_TABLE\t" << tableName << "\n";
    }
}

void WALManager::replay(Database& db) {
    lock_guard<mutex> lock(writeMutex_);
    ifstream in(filePath_);
    if (!in.is_open()) {
        return; // No log exists yet
    }

    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string cmd, tableName;
        if (!getline(ss, cmd, '\t') || !getline(ss, tableName, '\t')) {
            continue;
        }

        try {
            if (cmd == "INSERT") {
                string rowStr;
                if (getline(ss, rowStr)) {
                    shared_ptr<Table> tbl = db.getTable(tableName);
                    tbl->addRow(nlohmann::json::parse(rowStr));
                }
            } else if (cmd == "UPDATE") {
                string rowIdStr, updatesStr;
                if (getline(ss, rowIdStr, '\t') && getline(ss, updatesStr)) {
                    size_t rowId = stoul(rowIdStr);
                    shared_ptr<Table> tbl = db.getTable(tableName);
                    tbl->updateRow(rowId, nlohmann::json::parse(updatesStr));
                }
            } else if (cmd == "DELETE") {
                string rowIdStr;
                if (getline(ss, rowIdStr)) {
                    size_t rowId = stoul(rowIdStr);
                    shared_ptr<Table> tbl = db.getTable(tableName);
                    tbl->deleteRow(rowId);
                }
            } else if (cmd == "CREATE_TABLE") {
                string schemaStr;
                if (getline(ss, schemaStr)) {
                    shared_ptr<Table> tbl = db.createTable(tableName);
                    auto schema = nlohmann::json::parse(schemaStr);
                    for (const auto& colInfo : schema) {
                        tbl->addColumn(colInfo["name"].get<string>(),
                                       dataTypeFromString(colInfo["type"].get<string>()));
                    }
                }
            } else if (cmd == "DROP_TABLE") {
                db.dropTable(tableName);
            }
        } catch (const exception& ex) {
            cerr << "[WAL Replay Warning] Error replaying entry: " << ex.what() << endl;
        }
    }
}

void WALManager::truncate() {
    lock_guard<mutex> lock(writeMutex_);
    ofstream out(filePath_, ios::trunc);
    // Empties the file
}

} // namespace limodb
