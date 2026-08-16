#include "query_engine.hpp"
#include <algorithm>
#include <map>
#include <sstream>
#include <cmath>
#include <iostream>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// ScanOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
ScanOperator::ScanOperator(shared_ptr<Table> table) : table_(table) {}

ResultSet ScanOperator::execute(const ResultSet& /*input*/) {
    ResultSet rs;
    if (!table_) return rs;

    vector<string> colNames = table_->columnNames();
    rs.columnNames = colNames;
    for (const string& colName : colNames) {
        rs.columnTypes.push_back(table_->columnType(colName));
    }

    size_t count = table_->rowCount();
    rs.rows.resize(count);
    for (size_t r = 0; r < count; ++r) {
        rs.rows[r].resize(colNames.size());
    }

    // Read columnar vectors and populate result rows
    for (size_t c = 0; c < colNames.size(); ++c) {
        shared_ptr<Column> col = table_->getColumn(colNames[c]);
        for (size_t r = 0; r < count; ++r) {
            rs.rows[r][c] = col->getValueAt(r);
        }
    }

    return rs;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// FilterOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
FilterOperator::FilterOperator(const string& column, const string& op, const Value& value)
    : column_(column), op_(op), compareValue_(value) {}

static bool matchLike(const string& text, const string& pattern) {
    // Simple substring or prefix/suffix check for SQL-like matching
    if (pattern.empty()) return text.empty();
    if (pattern.front() == '%' && pattern.back() == '%') {
        string sub = pattern.substr(1, pattern.size() - 2);
        return text.find(sub) != string::npos;
    } else if (pattern.back() == '%') {
        string prefix = pattern.substr(0, pattern.size() - 1);
        return text.rfind(prefix, 0) == 0;
    } else if (pattern.front() == '%') {
        string suffix = pattern.substr(1);
        if (text.size() < suffix.size()) return false;
        return text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
    return text == pattern;
}

ResultSet FilterOperator::execute(const ResultSet& input) {
    ResultSet output;
    output.columnNames = input.columnNames;
    output.columnTypes = input.columnTypes;

    int colIdx = input.getColumnIndex(column_);
    if (colIdx < 0) {
        throw runtime_error("Filter column not found: " + column_);
    }

    for (const auto& row : input.rows) {
        const Value& cellVal = row[colIdx];
        bool keep = false;

        if (op_ == "LIKE" || op_ == "like") {
            string s1 = valueToString(cellVal);
            string s2 = valueToString(compareValue_);
            keep = matchLike(s1, s2);
        } else {
            int cmp = 0;
            try {
                cmp = compareValues(cellVal, compareValue_);
            } catch (...) {
                continue;
            }

            if (op_ == "=" || op_ == "==") {
                keep = (cmp == 0);
            } else if (op_ == "!=" || op_ == "<>") {
                keep = (cmp != 0);
            } else if (op_ == ">") {
                keep = (cmp > 0);
            } else if (op_ == "<") {
                keep = (cmp < 0);
            } else if (op_ == ">=") {
                keep = (cmp >= 0);
            } else if (op_ == "<=") {
                keep = (cmp <= 0);
            }
        }

        if (keep) {
            output.rows.push_back(row);
        }
    }

    return output;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// ProjectOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
ProjectOperator::ProjectOperator(const vector<string>& columns)
    : selectedColumns_(columns) {}

ResultSet ProjectOperator::execute(const ResultSet& input) {
    ResultSet output;
    vector<int> colIndices;

    for (const string& colName : selectedColumns_) {
        int idx = input.getColumnIndex(colName);
        if (idx < 0) {
            throw runtime_error("Projection column not found: " + colName);
        }
        colIndices.push_back(idx);
        output.columnNames.push_back(colName);
        output.columnTypes.push_back(input.columnTypes[idx]);
    }

    output.rows.reserve(input.rows.size());
    for (const auto& row : input.rows) {
        vector<Value> projectedRow;
        projectedRow.reserve(colIndices.size());
        for (int idx : colIndices) {
            projectedRow.push_back(row[idx]);
        }
        output.rows.push_back(move(projectedRow));
    }

    return output;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// GroupByOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
GroupByOperator::GroupByOperator(const vector<string>& groupCols, const vector<AggregationSpec>& aggs)
    : groupColumns_(groupCols), aggregations_(aggs) {}

ResultSet GroupByOperator::execute(const ResultSet& input) {
    ResultSet output;

    // Resolve column indices for group columns
    vector<int> groupIndices;
    for (const string& gc : groupColumns_) {
        int idx = input.getColumnIndex(gc);
        if (idx < 0) {
            throw runtime_error("Group by column not found: " + gc);
        }
        groupIndices.push_back(idx);
        output.columnNames.push_back(gc);
        output.columnTypes.push_back(input.columnTypes[idx]);
    }

    // Set up output schema for aggregations
    for (const auto& agg : aggregations_) {
        string colTitle = agg.alias.empty() ? (agg.function + "(" + agg.column + ")") : agg.alias;
        output.columnNames.push_back(colTitle);
        if (agg.function == "COUNT") {
            output.columnTypes.push_back(DataType::INT);
        } else if (agg.function == "AVG" || agg.function == "SUM") {
            output.columnTypes.push_back(DataType::DOUBLE);
        } else {
            // MIN, MAX inherit the type of the target column
            int colIdx = input.getColumnIndex(agg.column);
            if (colIdx >= 0) {
                output.columnTypes.push_back(input.columnTypes[colIdx]);
            } else {
                output.columnTypes.push_back(DataType::DOUBLE);
            }
        }
    }

    // Grouping structure: Map serialized group key -> vector of row indices
    map<string, vector<size_t>> groups;
    map<string, vector<Value>> groupKeyValues;

    for (size_t r = 0; r < input.rows.size(); ++r) {
        string key;
        vector<Value> keyVals;
        for (int idx : groupIndices) {
            string vStr = valueToString(input.rows[r][idx]);
            key += vStr + "\x1f"; // Unit separator
            keyVals.push_back(input.rows[r][idx]);
        }
        groups[key].push_back(r);
        if (groupKeyValues.find(key) == groupKeyValues.end()) {
            groupKeyValues[key] = keyVals;
        }
    }

    // Handle case where no group columns are given but aggregations exist (global aggregation)
    if (groupColumns_.empty() && !aggregations_.empty() && groups.empty()) {
        groups[""] = {};
        groupKeyValues[""] = {};
    }

    // Compute aggregations for each group
    for (const auto& pair : groups) {
        const auto& rowIndices = pair.second;
        vector<Value> resultRow = groupKeyValues[pair.first];

        for (const auto& agg : aggregations_) {
            string fn = agg.function;
            transform(fn.begin(), fn.end(), fn.begin(), ::toupper);

            int targetIdx = (agg.column == "*") ? -1 : input.getColumnIndex(agg.column);

            if (fn == "COUNT") {
                resultRow.push_back(static_cast<int64_t>(rowIndices.size()));
            } else if (fn == "SUM") {
                double sum = 0.0;
                for (size_t idx : rowIndices) {
                    if (targetIdx >= 0) sum += valueToDouble(input.rows[idx][targetIdx]);
                }
                resultRow.push_back(sum);
            } else if (fn == "AVG") {
                double sum = 0.0;
                for (size_t idx : rowIndices) {
                    if (targetIdx >= 0) sum += valueToDouble(input.rows[idx][targetIdx]);
                }
                double avg = rowIndices.empty() ? 0.0 : (sum / rowIndices.size());
                resultRow.push_back(avg);
            } else if (fn == "MIN") {
                if (rowIndices.empty()) {
                    resultRow.push_back(0.0);
                } else {
                    Value minVal = input.rows[rowIndices[0]][targetIdx];
                    for (size_t i = 1; i < rowIndices.size(); ++i) {
                        const Value& curr = input.rows[rowIndices[i]][targetIdx];
                        if (compareValues(curr, minVal) < 0) {
                            minVal = curr;
                        }
                    }
                    resultRow.push_back(minVal);
                }
            } else if (fn == "MAX") {
                if (rowIndices.empty()) {
                    resultRow.push_back(0.0);
                } else {
                    Value maxVal = input.rows[rowIndices[0]][targetIdx];
                    for (size_t i = 1; i < rowIndices.size(); ++i) {
                        const Value& curr = input.rows[rowIndices[i]][targetIdx];
                        if (compareValues(curr, maxVal) > 0) {
                            maxVal = curr;
                        }
                    }
                    resultRow.push_back(maxVal);
                }
            } else {
                throw runtime_error("Unsupported aggregation function: " + agg.function);
            }
        }

        output.rows.push_back(move(resultRow));
    }

    return output;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// SortOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
SortOperator::SortOperator(const string& column, bool ascending)
    : column_(column), ascending_(ascending) {}

ResultSet SortOperator::execute(const ResultSet& input) {
    ResultSet output = input;
    int colIdx = output.getColumnIndex(column_);
    if (colIdx < 0) {
        throw runtime_error("Sort column not found: " + column_);
    }

    stable_sort(output.rows.begin(), output.rows.end(),
        [colIdx, this](const vector<Value>& r1, const vector<Value>& r2) {
            int cmp = compareValues(r1[colIdx], r2[colIdx]);
            return ascending_ ? (cmp < 0) : (cmp > 0);
        });

    return output;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// LimitOperator Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
LimitOperator::LimitOperator(size_t limit) : limit_(limit) {}

ResultSet LimitOperator::execute(const ResultSet& input) {
    ResultSet output;
    output.columnNames = input.columnNames;
    output.columnTypes = input.columnTypes;

    size_t count = min(limit_, input.rows.size());
    output.rows.reserve(count);
    for (size_t i = 0; i < count; ++i) {
        output.rows.push_back(input.rows[i]);
    }

    return output;
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// QueryExecutor Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
Value QueryExecutor::jsonToValue(const nlohmann::json& j) {
    if (j.is_number_integer()) return static_cast<int64_t>(j.get<int64_t>());
    if (j.is_number_float()) return j.get<double>();
    if (j.is_boolean()) return j.get<bool>();
    if (j.is_string()) return j.get<string>();
    return j.dump();
}

QueryResult QueryExecutor::execute(const nlohmann::json& query, const Database& db) {
    auto startTime = chrono::high_resolution_clock::now();

    if (!query.contains("table") || !query["table"].is_string()) {
        throw runtime_error("Query must specify a 'table' string property");
    }

    string tableName = query["table"].get<string>();
    shared_ptr<Table> table = db.getTable(tableName);

    size_t initialRowCount = table->rowCount();

    // Pipeline Step 1: Scan
    ScanOperator scanOp(table);
    ResultSet current = scanOp.execute(ResultSet{});

    // Pipeline Step 2: Filter (support single object or array of filters)
    if (query.contains("filter") && !query["filter"].is_null()) {
        const auto& f = query["filter"];
        if (f.is_array()) {
            for (const auto& item : f) {
                string col = item["column"].get<string>();
                string op = item["operator"].get<string>();
                Value val = jsonToValue(item["value"]);
                FilterOperator filterOp(col, op, val);
                current = filterOp.execute(current);
            }
        } else if (f.is_object()) {
            string col = f["column"].get<string>();
            string op = f["operator"].get<string>();
            Value val = jsonToValue(f["value"]);
            FilterOperator filterOp(col, op, val);
            current = filterOp.execute(current);
        }
    }

    // Pipeline Step 3: Group By & Aggregation
    bool hasGroupBy = query.contains("groupBy") && query["groupBy"].is_array() && !query["groupBy"].empty();
    bool hasAggregations = false;
    vector<AggregationSpec> aggs;

    if (query.contains("select") && query["select"].is_array()) {
        for (const auto& item : query["select"]) {
            if (item.is_object() && item.contains("function")) {
                hasAggregations = true;
                AggregationSpec agg;
                agg.function = item["function"].get<string>();
                agg.column = item.contains("column") ? item["column"].get<string>() : "*";
                if (item.contains("alias")) agg.alias = item["alias"].get<string>();
                aggs.push_back(agg);
            }
        }
    }

    if (hasGroupBy || hasAggregations) {
        vector<string> groupCols;
        if (hasGroupBy) {
            for (const auto& gc : query["groupBy"]) {
                groupCols.push_back(gc.get<string>());
            }
        }
        GroupByOperator groupByOp(groupCols, aggs);
        current = groupByOp.execute(current);
    } else if (query.contains("select") && query["select"].is_array() && !query["select"].empty()) {
        // Simple projection (no aggregations)
        vector<string> projCols;
        for (const auto& c : query["select"]) {
            if (c.is_string()) {
                projCols.push_back(c.get<string>());
            }
        }
        if (!projCols.empty()) {
            ProjectOperator projectOp(projCols);
            current = projectOp.execute(current);
        }
    }

    // Pipeline Step 4: Sort (orderBy)
    if (query.contains("orderBy") && !query["orderBy"].is_null()) {
        const auto& ob = query["orderBy"];
        string sortCol;
        bool asc = true;
        if (ob.is_string()) {
            sortCol = ob.get<string>();
        } else if (ob.is_object()) {
            sortCol = ob["column"].get<string>();
            if (ob.contains("direction")) {
                string dir = ob["direction"].get<string>();
                if (dir == "DESC" || dir == "desc") asc = false;
            }
        }
        if (!sortCol.empty()) {
            SortOperator sortOp(sortCol, asc);
            current = sortOp.execute(current);
        }
    }

    // Pipeline Step 5: Limit
    if (query.contains("limit") && query["limit"].is_number_integer()) {
        size_t lim = query["limit"].get<size_t>();
        LimitOperator limitOp(lim);
        current = limitOp.execute(current);
    }

    auto endTime = chrono::high_resolution_clock::now();
    double durationMs = chrono::duration<double, milli>(endTime - startTime).count();

    QueryResult result;
    result.data = move(current);
    result.executionTimeMs = durationMs;
    result.rowsScanned = initialRowCount;
    result.rowsReturned = result.data.rowCount();
    result.cacheHit = false;

    return result;
}

} // namespace limodb
