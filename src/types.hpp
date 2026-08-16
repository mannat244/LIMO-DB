#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>
#include <stdexcept>
#include <type_traits>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// What types of data can a column hold?
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
enum class DataType {
    INT,
    DOUBLE,
    STRING,
    BOOL
};

// A "Value" is a box that can hold any one of our supported types.
using Value = variant<int64_t, double, string, bool>;

// Convert a DataType enum to a human-readable string (e.g. for JSON output)
inline string dataTypeToString(DataType type) {
    switch (type) {
        case DataType::INT:    return "INT";
        case DataType::DOUBLE: return "DOUBLE";
        case DataType::STRING: return "STRING";
        case DataType::BOOL:   return "BOOL";
    }
    return "UNKNOWN";
}

// Convert a string like "INT" or "double" back to DataType
inline DataType dataTypeFromString(const string& str) {
    if (str == "INT" || str == "int" || str == "INTEGER" || str == "integer") return DataType::INT;
    if (str == "DOUBLE" || str == "double" || str == "FLOAT" || str == "float") return DataType::DOUBLE;
    if (str == "STRING" || str == "string" || str == "TEXT" || str == "text") return DataType::STRING;
    if (str == "BOOL" || str == "bool" || str == "BOOLEAN" || str == "boolean") return DataType::BOOL;
    throw runtime_error("Unknown data type: " + str);
}

// Convert any Value to a printable string
inline string valueToString(const Value& value) {
    return visit([](const auto& v) -> string {
        using T = decay_t<decltype(v)>;
        if constexpr (is_same_v<T, string>) {
            return v;
        } else if constexpr (is_same_v<T, bool>) {
            return v ? "true" : "false";
        } else {
            return to_string(v);
        }
    }, value);
}

// Convert a Value to a double (for mathematical aggregations like SUM, AVG)
inline double valueToDouble(const Value& value) {
    return visit([](const auto& v) -> double {
        using T = decay_t<decltype(v)>;
        if constexpr (is_same_v<T, double>) {
            return v;
        } else if constexpr (is_same_v<T, int64_t>) {
            return static_cast<double>(v);
        } else if constexpr (is_same_v<T, bool>) {
            return v ? 1.0 : 0.0;
        } else {
            try {
                return stod(v);
            } catch (...) {
                return 0.0;
            }
        }
    }, value);
}

// Compare two Values for filtering and sorting
// Returns: -1 if a < b, 0 if a == b, +1 if a > b
inline int compareValues(const Value& a, const Value& b) {
    if (a.index() != b.index()) {
        // Cross-type numerical comparison (e.g. INT vs DOUBLE)
        if ((holds_alternative<int64_t>(a) || holds_alternative<double>(a)) &&
            (holds_alternative<int64_t>(b) || holds_alternative<double>(b))) {
            double da = valueToDouble(a);
            double db = valueToDouble(b);
            if (da < db) return -1;
            if (da > db) return 1;
            return 0;
        }
        throw runtime_error("Cannot compare incompatible value types");
    }

    return visit([&b](const auto& aVal) -> int {
        using T = decay_t<decltype(aVal)>;
        const T& bVal = get<T>(b);
        if (aVal < bVal) return -1;
        if (aVal > bVal) return 1;
        return 0;
    }, a);
}

} // namespace limodb
