#include "table.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <mutex>

using namespace std;

namespace limodb {

Table::Table(const string& name) : name_(name) {}

string Table::getName() const {
    return name_;
}

size_t Table::rowCount() const {
    shared_lock<shared_mutex> lock(mutex_);
    if (columnOrder_.empty()) return 0;
    auto it = columns_.find(columnOrder_[0]);
    if (it == columns_.end() || !it->second) return 0;
    return it->second->size();
}

vector<string> Table::columnNames() const {
    shared_lock<shared_mutex> lock(mutex_);
    return columnOrder_;
}

bool Table::hasColumn(const string& colName) const {
    shared_lock<shared_mutex> lock(mutex_);
    return columns_.find(colName) != columns_.end();
}

DataType Table::columnType(const string& colName) const {
    shared_lock<shared_mutex> lock(mutex_);
    auto it = columns_.find(colName);
    if (it == columns_.end()) {
        throw runtime_error("Column not found: " + colName);
    }
    return it->second->type();
}

shared_ptr<Column> Table::getColumn(const string& colName) const {
    shared_lock<shared_mutex> lock(mutex_);
    auto it = columns_.find(colName);
    if (it == columns_.end()) {
        throw runtime_error("Column not found: " + colName);
    }
    return it->second;
}

void Table::addColumn(const string& name, DataType type) {
    unique_lock<shared_mutex> lock(mutex_);
    if (columns_.find(name) != columns_.end()) {
        throw runtime_error("Column already exists: " + name);
    }
    columnOrder_.push_back(name);
    columns_[name] = createColumn(type);
}

void Table::addRow(const nlohmann::json& rowData) {
    unique_lock<shared_mutex> lock(mutex_);
    for (const string& colName : columnOrder_) {
        shared_ptr<Column> col = columns_[colName];
        if (rowData.contains(colName)) {
            const auto& val = rowData[colName];
            if (val.is_number_integer()) {
                col->addValue(Value(static_cast<int64_t>(val.get<int64_t>())));
            } else if (val.is_number_float()) {
                col->addValue(Value(val.get<double>()));
            } else if (val.is_boolean()) {
                col->addValue(Value(val.get<bool>()));
            } else if (val.is_string()) {
                col->addValue(Value(val.get<string>()));
            } else {
                col->addValue(Value(val.dump()));
            }
        } else {
            // Default value per type
            switch (col->type()) {
                case DataType::INT:    col->addValue(Value(int64_t(0))); break;
                case DataType::DOUBLE: col->addValue(Value(0.0)); break;
                case DataType::STRING: col->addValue(Value(string(""))); break;
                case DataType::BOOL:   col->addValue(Value(false)); break;
            }
        }
    }
}

void Table::addRowValues(const vector<Value>& values) {
    unique_lock<shared_mutex> lock(mutex_);
    if (values.size() != columnOrder_.size()) {
        throw runtime_error("Column count mismatch in addRowValues");
    }
    for (size_t i = 0; i < columnOrder_.size(); ++i) {
        columns_[columnOrder_[i]]->addValue(values[i]);
    }
}

void Table::updateRow(size_t rowIndex, const nlohmann::json& updates) {
    unique_lock<shared_mutex> lock(mutex_);
    for (const auto& item : updates.items()) {
        const string& colName = item.key();
        auto it = columns_.find(colName);
        if (it != columns_.end()) {
            const auto& val = item.value();
            if (val.is_number_integer()) {
                it->second->updateValueAt(rowIndex, Value(static_cast<int64_t>(val.get<int64_t>())));
            } else if (val.is_number_float()) {
                it->second->updateValueAt(rowIndex, Value(val.get<double>()));
            } else if (val.is_boolean()) {
                it->second->updateValueAt(rowIndex, Value(val.get<bool>()));
            } else if (val.is_string()) {
                it->second->updateValueAt(rowIndex, Value(val.get<string>()));
            } else {
                it->second->updateValueAt(rowIndex, Value(val.dump()));
            }
        }
    }
}

void Table::deleteRow(size_t rowIndex) {
    unique_lock<shared_mutex> lock(mutex_);
    for (const string& colName : columnOrder_) {
        columns_[colName]->removeAt(rowIndex);
    }
}

nlohmann::json Table::getRowAsJson(size_t rowIndex) const {
    shared_lock<shared_mutex> lock(mutex_);
    nlohmann::json obj;
    for (const string& colName : columnOrder_) {
        Value v = columns_.at(colName)->getValueAt(rowIndex);
        visit([&obj, &colName](const auto& val) {
            obj[colName] = val;
        }, v);
    }
    return obj;
}

void Table::clear() {
    unique_lock<shared_mutex> lock(mutex_);
    for (auto& pair : columns_) {
        pair.second->clear();
    }
}

nlohmann::json Table::getSchemaJson() const {
    shared_lock<shared_mutex> lock(mutex_);
    nlohmann::json schema = nlohmann::json::array();
    for (const string& name : columnOrder_) {
        nlohmann::json colInfo;
        colInfo["name"] = name;
        colInfo["type"] = dataTypeToString(columns_.at(name)->type());
        schema.push_back(colInfo);
    }
    return schema;
}

// Helper to trim whitespace
static string trim(const string& str) {
    size_t first = str.find_first_not_of(" \t\r\n");
    if (first == string::npos) return "";
    size_t last = str.find_last_not_of(" \t\r\n");
    return str.substr(first, (last - first + 1));
}

// Infer data type from sample string token
static DataType inferDataType(const string& val) {
    if (val.empty()) return DataType::STRING;
    if (val == "true" || val == "false" || val == "TRUE" || val == "FALSE") return DataType::BOOL;

    bool hasDot = false;
    bool isNumeric = true;
    size_t start = (val[0] == '-' || val[0] == '+') ? 1 : 0;
    if (start >= val.size()) isNumeric = false;

    for (size_t i = start; i < val.size(); ++i) {
        if (val[i] == '.') {
            if (hasDot) { isNumeric = false; break; }
            hasDot = true;
        } else if (!isdigit(val[i])) {
            isNumeric = false;
            break;
        }
    }

    if (isNumeric) {
        return hasDot ? DataType::DOUBLE : DataType::INT;
    }
    return DataType::STRING;
}

void Table::loadFromCSV(const string& filePath) {
    ifstream file(filePath);
    if (!file.is_open()) {
        throw runtime_error("Failed to open CSV file: " + filePath);
    }

    string line;
    if (!getline(file, line)) {
        return; // Empty file
    }

    // Read header line
    vector<string> headers;
    stringstream ss(line);
    string token;
    while (getline(ss, token, ',')) {
        headers.push_back(trim(token));
    }

    if (headers.empty()) return;

    // Read all data rows into memory first to infer types
    vector<vector<string>> dataRows;
    while (getline(file, line)) {
        line = trim(line);
        if (line.empty()) continue;
        stringstream rowSS(line);
        vector<string> rowValues;
        while (getline(rowSS, token, ',')) {
            rowValues.push_back(trim(token));
        }
        while (rowValues.size() < headers.size()) {
            rowValues.push_back("");
        }
        dataRows.push_back(rowValues);
    }

    unique_lock<shared_mutex> lock(mutex_);
    columnOrder_.clear();
    columns_.clear();

    // Infer column types based on first non-empty value in each column
    for (size_t c = 0; c < headers.size(); ++c) {
        DataType inferred = DataType::STRING;
        for (const auto& r : dataRows) {
            if (!r[c].empty()) {
                inferred = inferDataType(r[c]);
                break;
            }
        }
        columnOrder_.push_back(headers[c]);
        columns_[headers[c]] = createColumn(inferred);
    }

    // Populate columns
    for (const auto& r : dataRows) {
        for (size_t c = 0; c < headers.size(); ++c) {
            const string& raw = r[c];
            shared_ptr<Column> col = columns_[headers[c]];
            if (raw.empty()) {
                switch (col->type()) {
                    case DataType::INT:    col->addValue(Value(int64_t(0))); break;
                    case DataType::DOUBLE: col->addValue(Value(0.0)); break;
                    case DataType::STRING: col->addValue(Value(string(""))); break;
                    case DataType::BOOL:   col->addValue(Value(false)); break;
                }
            } else {
                switch (col->type()) {
                    case DataType::INT: {
                        try { col->addValue(Value(static_cast<int64_t>(stoll(raw)))); }
                        catch (...) { col->addValue(Value(int64_t(0))); }
                        break;
                    }
                    case DataType::DOUBLE: {
                        try { col->addValue(Value(stod(raw))); }
                        catch (...) { col->addValue(Value(0.0)); }
                        break;
                    }
                    case DataType::BOOL: {
                        bool b = (raw == "true" || raw == "1" || raw == "TRUE");
                        col->addValue(Value(b));
                        break;
                    }
                    case DataType::STRING: {
                        col->addValue(Value(raw));
                        break;
                    }
                }
            }
        }
    }
}

} // namespace limodb
