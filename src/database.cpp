#include "database.hpp"
#include <mutex>

using namespace std;

namespace limodb {

shared_ptr<Table> Database::createTable(const string& name) {
    unique_lock<shared_mutex> lock(mutex_);
    auto it = tables_.find(name);
    if (it != tables_.end()) {
        return it->second;
    }
    auto tbl = make_shared<Table>(name);
    tables_[name] = tbl;
    return tbl;
}

shared_ptr<Table> Database::getTable(const string& name) const {
    shared_lock<shared_mutex> lock(mutex_);
    auto it = tables_.find(name);
    if (it == tables_.end()) {
        throw runtime_error("Table not found: " + name);
    }
    return it->second;
}

bool Database::hasTable(const string& name) const {
    shared_lock<shared_mutex> lock(mutex_);
    return tables_.find(name) != tables_.end();
}

vector<string> Database::listTables() const {
    shared_lock<shared_mutex> lock(mutex_);
    vector<string> names;
    names.reserve(tables_.size());
    for (const auto& pair : tables_) {
        names.push_back(pair.first);
    }
    return names;
}

void Database::dropTable(const string& name) {
    unique_lock<shared_mutex> lock(mutex_);
    tables_.erase(name);
}

void Database::clear() {
    unique_lock<shared_mutex> lock(mutex_);
    tables_.clear();
}

size_t Database::totalRows() const {
    shared_lock<shared_mutex> lock(mutex_);
    size_t total = 0;
    for (const auto& pair : tables_) {
        if (pair.second) {
            total += pair.second->rowCount();
        }
    }
    return total;
}

} // namespace limodb
