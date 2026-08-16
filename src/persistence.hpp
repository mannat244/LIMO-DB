#pragma once

#include "database.hpp"
#include <string>
#include <mutex>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  SNAPSHOT MANAGER: Save & load full database state
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class SnapshotManager {
public:
    void save(const Database& db, const string& filePath);
    void loadInto(Database& db, const string& filePath);
    bool exists(const string& filePath) const;
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  WAL MANAGER: Append-only transaction log
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class WALManager {
private:
    string filePath_;
    mutable mutex writeMutex_;

public:
    explicit WALManager(const string& filePath);

    void logInsert(const string& tableName, const nlohmann::json& row);
    void logUpdate(const string& tableName, size_t rowId, const nlohmann::json& updates);
    void logDelete(const string& tableName, size_t rowId);
    void logCreateTable(const string& tableName, const nlohmann::json& schema);
    void logDropTable(const string& tableName);

    // Replay log to recover uncommitted transactions
    void replay(Database& db);

    // Truncate WAL after snapshot
    void truncate();
};

} // namespace limodb
