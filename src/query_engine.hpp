#pragma once

#include "database.hpp"
#include "../external/json.hpp"
#include <string>
#include <vector>
#include <memory>
#include <chrono>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  RESULT SET: The data structure passing between operators
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct ResultSet {
    vector<string> columnNames;
    vector<DataType> columnTypes;
    vector<vector<Value>> rows;

    size_t rowCount() const { return rows.size(); }
    size_t colCount() const { return columnNames.size(); }

    int getColumnIndex(const string& name) const {
        for (size_t i = 0; i < columnNames.size(); ++i) {
            if (columnNames[i] == name) return static_cast<int>(i);
        }
        return -1;
    }

    nlohmann::json toJson() const {
        nlohmann::json root;
        nlohmann::json cols = nlohmann::json::array();
        for (size_t i = 0; i < columnNames.size(); ++i) {
            nlohmann::json c;
            c["name"] = columnNames[i];
            c["type"] = dataTypeToString(columnTypes[i]);
            cols.push_back(c);
        }
        root["columns"] = cols;

        nlohmann::json rowArray = nlohmann::json::array();
        for (const auto& r : rows) {
            nlohmann::json rowObj;
            for (size_t i = 0; i < columnNames.size(); ++i) {
                visit([&rowObj, &colName = columnNames[i]](const auto& val) {
                    rowObj[colName] = val;
                }, r[i]);
            }
            rowArray.push_back(rowObj);
        }
        root["rows"] = rowArray;
        return root;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  OPERATOR: Base Interface (Strategy Pattern)
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Operator {
public:
    virtual ~Operator() = default;
    virtual ResultSet execute(const ResultSet& input) = 0;
};

// ── ScanOperator: reads from a Table ──
class ScanOperator : public Operator {
private:
    shared_ptr<Table> table_;
public:
    explicit ScanOperator(shared_ptr<Table> table);
    ResultSet execute(const ResultSet& input) override;
};

// ── FilterOperator: applies WHERE conditions ──
class FilterOperator : public Operator {
private:
    string column_;
    string op_; // "=", "!=", ">", "<", ">=", "<=", "LIKE"
    Value compareValue_;
public:
    FilterOperator(const string& column, const string& op, const Value& value);
    ResultSet execute(const ResultSet& input) override;
};

// ── ProjectOperator: selects specific columns ──
class ProjectOperator : public Operator {
private:
    vector<string> selectedColumns_;
public:
    explicit ProjectOperator(const vector<string>& columns);
    ResultSet execute(const ResultSet& input) override;
};

// ── Aggregation Specification ──
struct AggregationSpec {
    string function;  // "COUNT", "SUM", "AVG", "MIN", "MAX"
    string column;    // column to aggregate on (or "*" for COUNT)
    string alias;     // e.g. "AVG(cgpa)" or custom alias
};

// ── GroupByOperator: groups by columns and computes aggregations ──
class GroupByOperator : public Operator {
private:
    vector<string> groupColumns_;
    vector<AggregationSpec> aggregations_;
public:
    GroupByOperator(const vector<string>& groupCols, const vector<AggregationSpec>& aggs);
    ResultSet execute(const ResultSet& input) override;
};

// ── SortOperator: orders rows ──
class SortOperator : public Operator {
private:
    string column_;
    bool ascending_;
public:
    SortOperator(const string& column, bool ascending);
    ResultSet execute(const ResultSet& input) override;
};

// ── LimitOperator: truncates output ──
class LimitOperator : public Operator {
private:
    size_t limit_;
public:
    explicit LimitOperator(size_t limit);
    ResultSet execute(const ResultSet& input) override;
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY RESULT: Returned to client
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct QueryResult {
    ResultSet data;
    double executionTimeMs = 0.0;
    size_t rowsScanned = 0;
    size_t rowsReturned = 0;
    bool cacheHit = false;

    nlohmann::json toJson() const {
        nlohmann::json res = data.toJson();
        res["executionTimeMs"] = executionTimeMs;
        res["rowsScanned"] = rowsScanned;
        res["rowsReturned"] = rowsReturned;
        res["cacheHit"] = cacheHit;
        return res;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY EXECUTOR: Translates JSON into an Operator Pipeline
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryExecutor {
public:
    QueryResult execute(const nlohmann::json& query, const Database& db);

private:
    Value jsonToValue(const nlohmann::json& j);
};

} // namespace limodb
