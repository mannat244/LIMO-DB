#pragma once

#include "table.hpp"
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <shared_mutex>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  DATABASE: The top-level root container for all tables
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Database {
private:
    map<string, shared_ptr<Table>> tables_;
    mutable shared_mutex mutex_;

public:
    Database() = default;

    shared_ptr<Table> createTable(const string& name);
    shared_ptr<Table> getTable(const string& name) const;
    bool hasTable(const string& name) const;
    vector<string> listTables() const;
    void dropTable(const string& name);
    void clear();

    // Summary metadata
    size_t totalRows() const;
};

} // namespace limodb
