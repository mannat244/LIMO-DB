#pragma once

#include "column.hpp"
#include "../external/json.hpp"
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <shared_mutex>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  TABLE: A collection of named columnar storage vectors
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Table {
private:
    string name_;
    vector<string> columnOrder_;
    map<string, shared_ptr<Column>> columns_;
    mutable shared_mutex mutex_;

public:
    explicit Table(const string& name);

    string getName() const;
    size_t rowCount() const;
    vector<string> columnNames() const;
    bool hasColumn(const string& colName) const;
    DataType columnType(const string& colName) const;
    shared_ptr<Column> getColumn(const string& colName) const;

    // Schema definition
    void addColumn(const string& name, DataType type);

    // Row operations
    void addRow(const nlohmann::json& rowData);
    void addRowValues(const vector<Value>& values);
    void updateRow(size_t rowIndex, const nlohmann::json& updates);
    void deleteRow(size_t rowIndex);

    // Fetch a single row as JSON
    nlohmann::json getRowAsJson(size_t rowIndex) const;

    // Bulk load dataset from CSV
    void loadFromCSV(const string& filePath);

    // Clear all rows
    void clear();

    // Export schema description
    nlohmann::json getSchemaJson() const;
};

} // namespace limodb
