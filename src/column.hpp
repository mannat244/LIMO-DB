#pragma once

#include "types.hpp"
#include <memory>
#include <vector>
#include <stdexcept>
#include <type_traits>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  ABSTRACT BASE CLASS: Column
//
//  Demonstrates Object-Oriented Polymorphism:
//  The rest of the database interacts with this interface,
//  regardless of whether it's an IntColumn, StringColumn, etc.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Column {
public:
    virtual ~Column() = default;

    virtual DataType type() const = 0;
    virtual size_t size() const = 0;
    virtual Value getValueAt(size_t index) const = 0;
    virtual void addValue(const Value& value) = 0;
    virtual void removeAt(size_t index) = 0;
    virtual void updateValueAt(size_t index, const Value& value) = 0;
    virtual void clear() = 0;
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  CONCRETE CLASS TEMPLATE: TypedColumn<T>
//
//  This represents COLUMNAR STORAGE in RAM.
//  Data is stored sequentially in a vector<T> (cache-friendly).
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
template <typename T>
class TypedColumn : public Column {
private:
    DataType dataType_;
    vector<T> data_;

public:
    explicit TypedColumn(DataType type) : dataType_(type) {}

    DataType type() const override {
        return dataType_;
    }

    size_t size() const override {
        return data_.size();
    }

    Value getValueAt(size_t index) const override {
        if (index >= data_.size()) {
            throw out_of_range("Column index " + to_string(index) + " out of bounds");
        }
        return Value(data_[index]);
    }

    void addValue(const Value& value) override {
        visit([this](const auto& v) {
            using V = decay_t<decltype(v)>;
            if constexpr (is_same_v<T, V>) {
                data_.push_back(v);
            } else if constexpr (is_same_v<T, double>) {
                if constexpr (is_same_v<V, int64_t>) data_.push_back(static_cast<double>(v));
                else if constexpr (is_same_v<V, bool>) data_.push_back(v ? 1.0 : 0.0);
                else {
                    try { data_.push_back(stod(v)); } catch (...) { data_.push_back(0.0); }
                }
            } else if constexpr (is_same_v<T, int64_t>) {
                if constexpr (is_same_v<V, double>) data_.push_back(static_cast<int64_t>(v));
                else if constexpr (is_same_v<V, bool>) data_.push_back(v ? 1 : 0);
                else {
                    try { data_.push_back(static_cast<int64_t>(stoll(v))); } catch (...) { data_.push_back(0); }
                }
            } else if constexpr (is_same_v<T, string>) {
                if constexpr (is_same_v<V, bool>) data_.push_back(v ? "true" : "false");
                else data_.push_back(to_string(v));
            } else if constexpr (is_same_v<T, bool>) {
                if constexpr (is_same_v<V, string>) data_.push_back(v == "true" || v == "1" || v == "TRUE");
                else data_.push_back(v != 0);
            }
        }, value);
    }

    void removeAt(size_t index) override {
        if (index >= data_.size()) {
            throw out_of_range("Column index " + to_string(index) + " out of bounds");
        }
        data_.erase(data_.begin() + index);
    }

    void updateValueAt(size_t index, const Value& value) override {
        if (index >= data_.size()) {
            throw out_of_range("Column index " + to_string(index) + " out of bounds");
        }
        visit([this, index](const auto& v) {
            using V = decay_t<decltype(v)>;
            if constexpr (is_same_v<T, V>) {
                data_[index] = v;
            } else if constexpr (is_same_v<T, double>) {
                if constexpr (is_same_v<V, int64_t>) data_[index] = static_cast<double>(v);
                else if constexpr (is_same_v<V, bool>) data_[index] = (v ? 1.0 : 0.0);
                else {
                    try { data_[index] = stod(v); } catch (...) { data_[index] = 0.0; }
                }
            } else if constexpr (is_same_v<T, int64_t>) {
                if constexpr (is_same_v<V, double>) data_[index] = static_cast<int64_t>(v);
                else if constexpr (is_same_v<V, bool>) data_[index] = (v ? 1 : 0);
                else {
                    try { data_[index] = static_cast<int64_t>(stoll(v)); } catch (...) { data_[index] = 0; }
                }
            } else if constexpr (is_same_v<T, string>) {
                if constexpr (is_same_v<V, bool>) data_[index] = (v ? "true" : "false");
                else data_[index] = to_string(v);
            } else if constexpr (is_same_v<T, bool>) {
                if constexpr (is_same_v<V, string>) data_[index] = (v == "true" || v == "1" || v == "TRUE");
                else data_[index] = (v != 0);
            }
        }, value);
    }

    void clear() override {
        data_.clear();
    }

    const vector<T>& rawData() const {
        return data_;
    }

    vector<T>& mutableRawData() {
        return data_;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  FACTORY FUNCTION (Factory Pattern)
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
inline shared_ptr<Column> createColumn(DataType type) {
    switch (type) {
        case DataType::INT:    return make_shared<TypedColumn<int64_t>>(type);
        case DataType::DOUBLE: return make_shared<TypedColumn<double>>(type);
        case DataType::STRING: return make_shared<TypedColumn<string>>(type);
        case DataType::BOOL:   return make_shared<TypedColumn<bool>>(type);
    }
    throw runtime_error("Unsupported column type");
}

} // namespace limodb
