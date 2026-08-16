# 🗃️ LIMO DB — Let's Build an In-Memory Database

---

## What Are We Building?

Imagine you have a million rows of student data. You want to ask questions like:

> *"What's the average CGPA of CSE students with CGPA above 8?"*

A normal approach would be: load data from disk, scan every row, compute the answer. **Slow.**

**LIMO DB** does it differently:

1. **All data lives in RAM** — no disk reads during queries.
2. **Data is stored column-by-column** (not row-by-row) — this makes analytical queries blazing fast.
3. **Repeated queries are cached** — ask the same question twice, get an instant answer.
4. **Data survives crashes** — we save snapshots and log every change.

By the end, you'll have a working database with:
- A C++ backend that handles real OLAP queries
- An HTTP API that accepts JSON
- A browser dashboard to run queries visually
- Caching, persistence, and multi-threaded request handling

And you'll be able to explain every design decision in an interview. Let's go.

---

## What We Are NOT Building

This is important. We are NOT building PostgreSQL or Redis. We're building something **small, complete, and clean** that demonstrates real database concepts.

No SQL parser. No joins. No distributed systems. No Kubernetes.  
Just a focused project where every line of code teaches something.

---

## Before We Start — Fix Your Compiler

> [!CAUTION]
> Right now you have **GCC 6.3.0**. That's from 2016. It can't do what we need.
> 
> We need C++17 for things like `variant` (a value that can be int OR string OR double), `optional` (a value that might not exist), and `shared_mutex` (lets multiple readers read at the same time).

**Here's what to do:**

1. Go to https://www.msys2.org/ and download the installer
2. Run it, then open the **MSYS2 UCRT64** terminal
3. Type these commands:
   ```bash
   pacman -Syu
   pacman -S mingw-w64-ucrt-x86_64-gcc
   ```
4. Add `C:\msys64\ucrt64\bin` to your system PATH (put it **above** `C:\MinGW\bin`)
5. Open a new terminal and check:
   ```
   g++ --version
   ```
   You should see **GCC 13** or newer.

**Tell me once this is done and we'll start coding.**

---

## The Big Picture

Here's how everything connects:

```
    You (browser)
        │
        │  clicks "Run Query"
        ▼
   ┌──────────┐
   │ Frontend  │  index.html + app.js
   │ (browser) │  sends JSON over HTTP
   └─────┬─────┘
         │
         ▼
   ┌──────────┐
   │  HTTP     │  receives request
   │  Server   │  dispatches to a worker thread
   └─────┬─────┘
         │
         ▼
   ┌──────────┐     cache HIT?
   │  Query    │──── yes ──→ return cached result instantly
   │  Service  │
   └─────┬─────┘
         │ no (cache MISS)
         ▼
   ┌──────────┐
   │  OLAP     │  filter → group → aggregate → sort → limit
   │  Engine   │
   └─────┬─────┘
         │
         ▼
   ┌──────────┐
   │  Column   │  data stored as columns in RAM
   │  Store    │  id: [1,2,3,4,5]   name: ["A","B","C","D","E"]
   └─────┬─────┘
         │
         ▼
   ┌──────────┐
   │ Persist  │  snapshot (full save) + WAL (change log)
   │  Layer   │  so data survives restarts
   └──────────┘
```

---

## Project Structure

```
d:\LIMO DB\
│
├── Makefile                    ← one command to build everything
│
├── external/                   ← two libraries we download (not write)
│   ├── httplib.h               ← HTTP server, single file
│   └── json.hpp                ← JSON parsing, single file
│
├── src/                        ← our C++ code lives here
│   ├── main.cpp                ← starts the database
│   ├── types.hpp               ← basic types (int, double, string, bool)
│   ├── column.hpp              ← Column class (the core idea)
│   ├── table.hpp + table.cpp   ← Table = collection of columns
│   ├── database.hpp + .cpp     ← Database = collection of tables
│   ├── query_engine.hpp + .cpp ← the operators that process queries
│   ├── cache.hpp + cache.cpp   ← LRU cache for query results
│   ├── persistence.hpp + .cpp  ← save to disk, recover from crash
│   └── server.hpp + server.cpp ← HTTP server + thread pool
│
├── frontend/                   ← the browser UI (plain HTML, no React)
│   ├── index.html
│   ├── style.css
│   └── app.js
│
└── data/
    └── students.csv            ← sample data to play with
```

**That's the whole project. ~15 files we write. ~2500 lines of C++. ~500 lines of frontend.**

---

## How We'll Build It (6 Phases)

We build bottom-up. Each phase produces something that compiles and works.

```
Phase 1 → Data Model      (column, table, database)
Phase 2 → Query Engine     (filter, group, sort, limit)
Phase 3 → Cache            (LRU + TTL)
Phase 4 → Persistence      (snapshot + WAL)
Phase 5 → Server           (HTTP + thread pool + main.cpp)
Phase 6 → Frontend         (HTML + CSS + JS dashboard)
```

---

# Phase 1 — The Data Model

## Why Columnar Storage?

Traditional databases store data **row by row**:

```
Row 1: { id: 1, name: "Alice", branch: "CSE", cgpa: 9.2 }
Row 2: { id: 2, name: "Bob",   branch: "ECE", cgpa: 8.7 }
Row 3: { id: 3, name: "Carol", branch: "CSE", cgpa: 8.9 }
```

To compute `AVG(cgpa)`, you have to touch EVERY row, skipping over `id`, `name`, `branch` each time. Wasteful.

**Columnar storage** stores data **column by column**:

```
id:     [1,       2,       3      ]
name:   ["Alice", "Bob",   "Carol"]
branch: ["CSE",   "ECE",   "CSE"  ]
cgpa:   [9.2,     8.7,     8.9    ]
```

Now to compute `AVG(cgpa)`, you just scan the `cgpa` array. Nothing else. That's why analytical databases (OLAP) use columnar storage — they process **millions of values** in a single column without touching anything else.

---

### `src/types.hpp` — Our basic building blocks

Every column holds one type of data. Let's define what those types are.

```cpp
#pragma once

#include <string>
#include <variant>
#include <vector>
#include <stdexcept>

using namespace std;

namespace limodb {

// What types can a column hold?
enum class DataType {
    INT,
    DOUBLE,
    STRING,
    BOOL
};

// A "Value" is a box that can hold any one of our types.
// variant<int64_t, double, string, bool> means:
//   "this variable holds EITHER an int64_t OR a double OR a string OR a bool"
using Value = variant<int64_t, double, string, bool>;

// Helper: convert DataType to a human-readable string
string dataTypeToString(DataType type) {
    switch (type) {
        case DataType::INT:    return "INT";
        case DataType::DOUBLE: return "DOUBLE";
        case DataType::STRING: return "STRING";
        case DataType::BOOL:   return "BOOL";
    }
    return "UNKNOWN";
}

// Helper: convert a string like "INT" back to DataType
DataType dataTypeFromString(const string& s) {
    if (s == "INT")    return DataType::INT;
    if (s == "DOUBLE") return DataType::DOUBLE;
    if (s == "STRING") return DataType::STRING;
    if (s == "BOOL")   return DataType::BOOL;
    throw runtime_error("Unknown data type: " + s);
}

// Helper: convert any Value to a displayable string
string valueToString(const Value& value) {
    // visit() looks inside the variant and calls the right code
    return visit([](const auto& v) -> string {
        using T = decay_t<decltype(v)>;
        if constexpr (is_same_v<T, string>)  return v;
        if constexpr (is_same_v<T, bool>)    return v ? "true" : "false";
        else                                  return to_string(v);
    }, value);
}

// Helper: compare two Values (for filtering)
// Returns: -1 if a < b, 0 if a == b, +1 if a > b
int compareValues(const Value& a, const Value& b) {
    if (a.index() != b.index()) {
        throw runtime_error("Cannot compare values of different types");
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
```

---

### `src/column.hpp` — The heart of columnar storage

This is where the magic happens. Each column is just a `vector<T>` wrapped in a polymorphic interface.

```cpp
#pragma once

#include "types.hpp"
#include <memory>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  BASE CLASS — "What can ANY column do?"
//
//  This is an ABSTRACT class. You can't create a Column directly.
//  You create an IntColumn or a StringColumn, but you talk to it
//  through this interface. That's POLYMORPHISM.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Column {
public:
    virtual ~Column() = default;

    virtual DataType type() const = 0;              // what type of data?
    virtual size_t size() const = 0;                // how many values?
    virtual Value getValueAt(size_t index) const = 0;
    virtual void addValue(const Value& value) = 0;
    virtual void removeAt(size_t index) = 0;
    virtual void updateValueAt(size_t index, const Value& value) = 0;
    virtual void clear() = 0;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  TYPED COLUMN — the actual storage
//
//  TypedColumn<int64_t>  → stores integers:  [1, 2, 3, 4, 5]
//  TypedColumn<double>   → stores decimals:  [9.2, 8.7, 8.9]
//  TypedColumn<string>   → stores text:      ["CSE", "ECE", "CSE"]
//
//  Internally, it's just a vector<T>. That's it.
//  That IS the columnar storage.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
template <typename T>
class TypedColumn : public Column {
private:
    DataType dataType_;
    vector<T> data_;       // ← THIS is the column. A simple vector.

public:
    TypedColumn(DataType type) : dataType_(type) {}

    DataType type() const override {
        return dataType_;
    }

    size_t size() const override {
        return data_.size();
    }

    Value getValueAt(size_t index) const override {
        if (index >= data_.size()) {
            throw out_of_range("Column index " + to_string(index) + " out of range");
        }
        return Value(data_[index]);
    }

    void addValue(const Value& value) override {
        data_.push_back(get<T>(value));
    }

    void removeAt(size_t index) override {
        if (index >= data_.size()) {
            throw out_of_range("Column index out of range");
        }
        data_.erase(data_.begin() + index);
    }

    void updateValueAt(size_t index, const Value& value) override {
        if (index >= data_.size()) {
            throw out_of_range("Column index out of range");
        }
        data_[index] = get<T>(value);
    }

    void clear() override {
        data_.clear();
    }

    // Direct access to the underlying vector
    // (useful for the engine to avoid variant overhead in tight loops)
    const vector<T>& rawData() const { return data_; }
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  FACTORY FUNCTION
//
//  Why not just write `new TypedColumn<int64_t>(DataType::INT)`?
//  Because the caller might not KNOW the type at compile time.
//  They have a DataType enum value that came from a JSON config.
//
//  The factory converts a runtime DataType → correct C++ type.
//  This is the FACTORY PATTERN.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
shared_ptr<Column> createColumn(DataType type) {
    switch (type) {
        case DataType::INT:    return make_shared<TypedColumn<int64_t>>(type);
        case DataType::DOUBLE: return make_shared<TypedColumn<double>>(type);
        case DataType::STRING: return make_shared<TypedColumn<string>>(type);
        case DataType::BOOL:   return make_shared<TypedColumn<bool>>(type);
    }
    throw runtime_error("Unknown DataType");
}

} // namespace limodb
```

---

### `src/table.hpp` — A table is a collection of columns

```cpp
#pragma once

#include "column.hpp"
#include <map>
#include <shared_mutex>
#include <fstream>
#include <sstream>

using namespace std;

namespace limodb {

// A Table has a name and owns several named columns.
//
// Example: "students" table
//   columns["id"]     → TypedColumn<int64_t>:  [1, 2, 3, 4, 5]
//   columns["name"]   → TypedColumn<string>:   ["A", "B", "C", "D", "E"]
//   columns["branch"] → TypedColumn<string>:   ["CSE", "ECE", "CSE", "ME", "CSE"]
//   columns["cgpa"]   → TypedColumn<double>:   [9.2, 8.7, 8.9, 7.8, 9.5]

class Table {
private:
    string name_;
    vector<string> columnOrder_;                     // keeps columns in order
    map<string, shared_ptr<Column>> columns_;        // name → column
    mutable shared_mutex mutex_;                     // thread safety

public:
    Table(const string& name);

    string getName() const;
    size_t rowCount() const;
    vector<string> columnNames() const;
    DataType columnType(const string& colName) const;
    shared_ptr<Column> getColumn(const string& colName) const;

    // Schema
    void addColumn(const string& name, DataType type);

    // Data mutations (these get logged to WAL)
    void addRow(const nlohmann::json& rowData);
    void updateRow(size_t rowIndex, const nlohmann::json& updates);
    void deleteRow(size_t rowIndex);

    // Bulk load from CSV file
    void loadFromCSV(const string& filePath);
};

} // namespace limodb
```

### `src/table.cpp` — Implementation

Key things happening here:
- `loadFromCSV()` reads a CSV file, auto-detects column types, and populates the columnar storage
- `addRow()` takes a JSON object and appends one value to each column
- `shared_mutex` means multiple queries can READ the table at the same time, but writes get exclusive access

---

### `src/database.hpp` + `src/database.cpp` — The top-level container

```cpp
#pragma once

#include "table.hpp"

using namespace std;

namespace limodb {

// The Database owns all tables.
// It's the single entry point for the rest of the system.

class Database {
private:
    map<string, shared_ptr<Table>> tables_;
    mutable shared_mutex mutex_;

public:
    shared_ptr<Table> createTable(const string& name);
    shared_ptr<Table> getTable(const string& name) const;
    vector<string> listTables() const;
    void dropTable(const string& name);
};

} // namespace limodb
```

**After Phase 1, you can:** create a database, add tables, load a CSV, and read data back. The foundation is solid.

---

# Phase 2 — The OLAP Query Engine

## How Queries Work

The frontend sends a JSON query. No SQL. No parsing. Just structured data:

```json
{
    "table": "students",
    "select": ["branch", { "function": "AVG", "column": "cgpa" }],
    "filter": { "column": "cgpa", "operator": ">", "value": 8.0 },
    "groupBy": ["branch"],
    "orderBy": { "column": "AVG(cgpa)", "direction": "DESC" },
    "limit": 10
}
```

The engine processes this through a **pipeline** of operators:

```
ScanOperator       → read columns from the table
       ↓
FilterOperator     → keep rows where cgpa > 8.0
       ↓
GroupByOperator     → group by branch, compute AVG(cgpa)
       ↓
SortOperator       → sort by AVG(cgpa) descending
       ↓
LimitOperator      → keep only first 10 rows
       ↓
ProjectOperator    → select only the requested columns
       ↓
Result!
```

Each operator takes a `ResultSet` in and produces a `ResultSet` out. Like UNIX pipes.

---

### `src/query_engine.hpp` + `src/query_engine.cpp`

```cpp
#pragma once

#include "database.hpp"
#include "../external/json.hpp"
#include <chrono>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  RESULT SET — what flows between operators
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct ResultSet {
    vector<string> columnNames;
    vector<DataType> columnTypes;
    vector<vector<Value>> rows;      // each row = vector of values

    size_t rowCount() const { return rows.size(); }
    size_t colCount() const { return columnNames.size(); }
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  OPERATOR — base class (Strategy Pattern)
//
//  Every operator does ONE thing to the data.
//  This is the STRATEGY PATTERN: the executor doesn't know
//  which operators are in the pipeline. It just calls execute()
//  on each one and passes the result to the next.
//
//  Want to add a new operation? Just create a new class
//  that inherits from Operator. You don't touch any existing code.
//  That's the OPEN/CLOSED PRINCIPLE.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class Operator {
public:
    virtual ~Operator() = default;
    virtual ResultSet execute(const ResultSet& input) = 0;
};


// ── Reads raw columns from a Table into a ResultSet ──
class ScanOperator : public Operator {
private:
    shared_ptr<Table> table_;
public:
    ScanOperator(shared_ptr<Table> table);
    ResultSet execute(const ResultSet& input) override;
};


// ── Keeps only rows matching a condition ──
// Example: column="cgpa", op=">", value=8.0
class FilterOperator : public Operator {
private:
    string columnName_;
    string op_;          // "=", "!=", ">", "<", ">=", "<="
    Value compareValue_;
public:
    FilterOperator(const string& column, const string& op, const Value& value);
    ResultSet execute(const ResultSet& input) override;
};


// ── Keeps only selected columns ──
class ProjectOperator : public Operator {
private:
    vector<string> selectedColumns_;
public:
    ProjectOperator(const vector<string>& columns);
    ResultSet execute(const ResultSet& input) override;
};


// ── Groups rows and computes aggregations ──
// Handles: COUNT, SUM, AVG, MIN, MAX
class GroupByOperator : public Operator {
private:
    vector<string> groupColumns_;

    struct Aggregation {
        string function;   // "SUM", "AVG", "COUNT", "MIN", "MAX"
        string column;     // which column to aggregate
    };
    vector<Aggregation> aggregations_;

public:
    GroupByOperator(const vector<string>& groupCols,
                    const vector<Aggregation>& aggs);
    ResultSet execute(const ResultSet& input) override;
};


// ── Sorts rows by a column ──
class SortOperator : public Operator {
private:
    string columnName_;
    bool ascending_;
public:
    SortOperator(const string& column, bool ascending);
    ResultSet execute(const ResultSet& input) override;
};


// ── Returns only the first N rows ──
class LimitOperator : public Operator {
private:
    size_t limit_;
public:
    LimitOperator(size_t limit);
    ResultSet execute(const ResultSet& input) override;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY RESULT — what we return to the user
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct QueryResult {
    ResultSet data;
    double executionTimeMs;
    size_t rowsScanned;
    size_t rowsReturned;
    bool cacheHit;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY EXECUTOR — the orchestrator
//
//  Takes a JSON query → builds the right operator pipeline → runs it
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryExecutor {
public:
    QueryResult execute(const nlohmann::json& query, Database& db);

private:
    // Parse the JSON and build a vector of operators in order
    vector<unique_ptr<Operator>> buildPipeline(
        const nlohmann::json& query, Database& db);
};

} // namespace limodb
```

**After Phase 2, you can:** load data and run real analytical queries — filter, group, aggregate, sort, limit.

---

# Phase 3 — The Query Cache

## Why Cache?

If someone runs the same query twice, why compute it again? We store the result and return it instantly on the second call. This is how Redis works at a basic level.

## The Strategy Pattern (for real this time)

The cache needs to decide: **"When I'm full, which entry should I throw out?"**

That decision is the **eviction policy**. We make it an abstract class so we can swap strategies without changing the cache code. Today it's LRU ("least recently used goes out"). Tomorrow we could add LFU ("least frequently used") and the cache wouldn't know the difference.

This is also **Dependency Inversion** — the cache depends on an abstraction (`EvictionPolicy`), not a concrete class (`LRUPolicy`).

---

### `src/cache.hpp` + `src/cache.cpp`

```cpp
#pragma once

#include "query_engine.hpp"
#include <list>
#include <unordered_map>
#include <optional>
#include <shared_mutex>
#include <chrono>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  EVICTION POLICY — abstract base (Strategy Pattern)
//
//  "When the cache is full, WHO gets evicted?"
//  We define the interface here. The actual algorithm
//  lives in the concrete class (LRUPolicy).
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class EvictionPolicy {
public:
    virtual ~EvictionPolicy() = default;

    virtual void onAccess(const string& key) = 0;    // "this key was just used"
    virtual string evict() = 0;                       // "who should be removed?"
    virtual void onRemove(const string& key) = 0;     // "this key was removed"
    virtual size_t size() const = 0;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  LRU POLICY — "Least Recently Used"
//
//  Uses a doubly-linked list + hash map.
//  - Access a key? Move it to the FRONT of the list.
//  - Need to evict? Remove from the BACK (that's the least recently used).
//  - Both operations are O(1). That's the clever part.
//
//  list:   [newest] ↔ [...] ↔ [...] ↔ [oldest]
//  map:    key → pointer into the list
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class LRUPolicy : public EvictionPolicy {
private:
    list<string> order_;                                  // front = newest
    unordered_map<string, list<string>::iterator> map_;   // key → list position

public:
    void onAccess(const string& key) override;
    string evict() override;
    void onRemove(const string& key) override;
    size_t size() const override;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  CACHE STATS — for the metrics dashboard
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct CacheStats {
    uint64_t hits;
    uint64_t misses;
    uint64_t evictions;
    size_t currentSize;
    size_t maxSize;
    double hitRate;        // hits / (hits + misses)
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY CACHE
//
//  How it works:
//  1. Normalize the query JSON (sort keys alphabetically)
//  2. Hash it → that's our cache key
//  3. Look up the hash:
//     - Found + not expired? → cache HIT, return stored result
//     - Not found or expired? → cache MISS, run query, store result
//
//  Thread-safe: shared_mutex lets multiple readers read the cache
//  at the same time, but only one writer can modify it.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryCache {
private:
    struct CacheEntry {
        ResultSet result;
        chrono::steady_clock::time_point insertedAt;
        chrono::seconds ttl;                  // time-to-live
    };

    unordered_map<string, CacheEntry> store_;
    unique_ptr<EvictionPolicy> policy_;       // ← injected (Dependency Inversion)
    size_t maxSize_;
    chrono::seconds defaultTTL_;
    mutable shared_mutex mutex_;

    // Stats
    atomic<uint64_t> hits_{0};
    atomic<uint64_t> misses_{0};
    atomic<uint64_t> evictions_{0};

public:
    QueryCache(size_t maxSize, chrono::seconds defaultTTL);

    optional<ResultSet> get(const string& queryHash);
    void put(const string& queryHash, const ResultSet& result);
    void clear();                  // called when data changes
    CacheStats getStats() const;

    // Hash a query JSON into a string key
    static string hashQuery(const nlohmann::json& query);
};

} // namespace limodb
```

**After Phase 3, you can:** run a query, get the result, run it again, and see it come back instantly from cache.

---

# Phase 4 — Persistence (Survive Crashes)

## The Problem

Everything is in RAM. If the process dies, all data is lost. We fix this with two mechanisms:

1. **Snapshot** — periodically save the ENTIRE database to a binary file
2. **WAL (Write-Ahead Log)** — log every mutation (insert/update/delete) as it happens

On startup:
```
Load last snapshot (gets you 90% of the way)
    ↓
Replay WAL (applies changes since the snapshot)
    ↓
Database is fully recovered!
```

---

### `src/persistence.hpp` + `src/persistence.cpp`

```cpp
#pragma once

#include "database.hpp"

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  SNAPSHOT MANAGER
//
//  Saves the entire database to a binary file.
//  Format:
//    [MAGIC: "LIMODB"] [VERSION: 1]
//    [number of tables]
//    for each table:
//      [table name] [number of columns] [number of rows]
//      for each column:
//        [column name] [data type] [all values...]
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class SnapshotManager {
public:
    void save(const Database& db, const string& filePath);
    void loadInto(Database& db, const string& filePath);
    bool exists(const string& filePath) const;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  WAL MANAGER (Write-Ahead Log)
//
//  Every mutation gets appended as a line of text:
//
//    1692345600 INSERT students {"id":101,"name":"Eve",...}
//    1692345601 UPDATE students 3 {"cgpa":9.1}
//    1692345602 DELETE students 5
//    1692345603 CREATE_TABLE courses {"columns":[...]}
//    1692345604 DROP_TABLE temp
//
//  On startup, we replay these lines to reconstruct
//  any changes that happened after the last snapshot.
//
//  After a successful snapshot, we truncate (clear) the WAL
//  because those changes are now in the snapshot.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class WALManager {
private:
    string filePath_;
    mutex writeMutex_;     // only one thread writes to the log at a time

public:
    WALManager(const string& filePath);

    // Log mutations
    void logInsert(const string& tableName, const nlohmann::json& row);
    void logUpdate(const string& tableName, size_t rowId,
                   const nlohmann::json& changes);
    void logDelete(const string& tableName, size_t rowId);
    void logCreateTable(const string& tableName, const nlohmann::json& schema);
    void logDropTable(const string& tableName);

    // Replay all logged mutations into the database
    void replay(Database& db);

    // Clear the log (call after a successful snapshot)
    void truncate();
};

} // namespace limodb
```

**After Phase 4, you can:** load data, mutate it, kill the process, restart, and all your data is still there.

---

# Phase 5 — Server (HTTP + Thread Pool)

## Thread Pool — Why?

When 10 users send queries at the same time, we don't want to create 10 new threads (expensive!). Instead, we keep a **fixed pool** of worker threads. When a request comes in, it goes into a queue. The next available worker picks it up.

```
Request 1 ──→ ┌──────────┐
Request 2 ──→ │  Queue   │ ──→  Worker 1
Request 3 ──→ │          │ ──→  Worker 2
Request 4 ──→ │          │ ──→  Worker 3
Request 5 ──→ └──────────┘ ──→  Worker 4
```

---

### `src/server.hpp` + `src/server.cpp`

```cpp
#pragma once

#include "query_engine.hpp"
#include "cache.hpp"
#include "persistence.hpp"
#include "../external/httplib.h"

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  THREAD POOL
//
//  A fixed set of worker threads that pull tasks from a queue.
//  enqueue() adds a task and returns a future you can wait on.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class ThreadPool {
private:
    vector<thread> workers_;
    queue<function<void()>> tasks_;
    mutex queueMutex_;
    condition_variable condition_;
    bool stopping_ = false;

public:
    ThreadPool(size_t numWorkers);
    ~ThreadPool();     // sets stopping_ = true, wakes all workers, joins them

    // Add a task. Returns a future with the result.
    template <typename F>
    auto enqueue(F&& task) -> future<decltype(task())>;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  METRICS COLLECTOR
//
//  Tracks: how many queries, average latency, cache hit rate.
//  Uses atomic counters so it's safe from any thread.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct Metrics {
    uint64_t totalQueries;
    double avgLatencyMs;
    uint64_t cacheHits;
    uint64_t cacheMisses;
    double cacheHitRate;
};

class MetricsCollector {
private:
    atomic<uint64_t> totalQueries_{0};
    atomic<uint64_t> totalLatencyUs_{0};

public:
    void recordQuery(double latencyMs);
    Metrics getMetrics() const;
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY SERVICE
//
//  The "glue" between HTTP and everything else:
//  1. Check cache for the query
//  2. If cache MISS → run the query through the engine
//  3. Store result in cache
//  4. Log mutations to WAL
//  5. Clear cache when data changes
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryService {
private:
    Database& db_;
    QueryCache& cache_;
    WALManager& wal_;
    MetricsCollector& metrics_;
    QueryExecutor executor_;

public:
    QueryService(Database& db, QueryCache& cache,
                 WALManager& wal, MetricsCollector& metrics);

    QueryResult executeQuery(const nlohmann::json& query);
    void insertRow(const string& table, const nlohmann::json& row);
    void updateRow(const string& table, size_t rowId,
                   const nlohmann::json& changes);
    void deleteRow(const string& table, size_t rowId);
};


// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  HTTP SERVER
//
//  Routes:
//    GET  /api/datasets          → list all tables
//    GET  /api/datasets/:name    → table info + sample rows
//    POST /api/datasets          → load a CSV file
//    POST /api/query             → run an OLAP query
//    POST /api/table/:name/rows  → insert a row
//    PUT  /api/table/:name/rows/:id   → update a row
//    DELETE /api/table/:name/rows/:id → delete a row
//    GET  /api/metrics           → query stats
//    GET  /api/cache/stats       → cache stats
//    POST /api/snapshot          → save snapshot now
//
//  Also serves frontend/ as static files.
//  So you just open http://localhost:8080 and everything works.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class HttpServer {
private:
    httplib::Server server_;
    QueryService& service_;
    int port_;

    void setupRoutes();
    void addCorsHeaders(httplib::Response& res);

public:
    HttpServer(QueryService& service, int port = 8080);
    void start();    // blocking — runs forever
    void stop();
};

} // namespace limodb
```

---

### `src/main.cpp` — Everything comes together

```cpp
#include "database.hpp"
#include "cache.hpp"
#include "persistence.hpp"
#include "server.hpp"
#include <iostream>

using namespace std;
using namespace limodb;

int main() {
    cout << endl;
    cout << "  ╔═══════════════════════════╗" << endl;
    cout << "  ║        LIMO DB            ║" << endl;
    cout << "  ║  In-Memory OLAP Database  ║" << endl;
    cout << "  ╚═══════════════════════════╝" << endl;
    cout << endl;

    // Step 1: Create our core components
    Database db;
    QueryCache cache(1000, chrono::seconds(300));    // max 1000 entries, 5 min TTL
    WALManager wal("data/wal.log");
    MetricsCollector metrics;

    // Step 2: Recover from previous run
    SnapshotManager snapshot;
    if (snapshot.exists("data/snapshot.ldb")) {
        cout << "[Recovery] Loading snapshot..." << endl;
        snapshot.loadInto(db, "data/snapshot.ldb");
    }
    cout << "[Recovery] Replaying WAL..." << endl;
    wal.replay(db);

    // Step 3: Load sample data if database is empty
    if (db.listTables().empty()) {
        cout << "[Setup] Loading sample data..." << endl;
        auto students = db.createTable("students");
        students->loadFromCSV("data/students.csv");
        cout << "[Setup] Loaded " << students->rowCount() << " rows" << endl;
    }

    // Step 4: Start the server
    QueryService service(db, cache, wal, metrics);
    HttpServer server(service, 8080);

    cout << endl;
    cout << "  Server running at http://localhost:8080" << endl;
    cout << "  Press Ctrl+C to stop" << endl;
    cout << endl;

    server.start();

    return 0;
}
```

**After Phase 5, you can:** start the server, hit it with HTTP requests, and get real query results back as JSON.

---

# Phase 6 — The Frontend

Three files. No React, no npm, no build step. Open the browser and it works.

| File | What | Lines |
|------|------|-------|
| `frontend/index.html` | Page structure: header, dataset sidebar, query builder, results, metrics | ~80 |
| `frontend/style.css` | Dark theme, glassmorphism cards, Inter font, micro-animations | ~200 |
| `frontend/app.js` | API calls, dynamic query form, result table rendering, live metrics | ~300 |

**Features:**
- Pick a table → see its columns and types
- Build a query by selecting columns, filters, aggregations, groupBy, sort, limit
- Hit "Run" → see results in a table with execution time and cache status
- Live metrics panel showing query count, latency, cache hit rate
- Upload CSV button to load new datasets

**After Phase 6:** The full system works end-to-end in the browser.

---

## Build & Run

```makefile
CXX      = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -Iexternal -Isrc
SRCS     = $(wildcard src/*.cpp)
OBJS     = $(SRCS:.cpp=.o)

limodb: $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $^

clean:
	rm -f src/*.o limodb
```

```bash
make              # build
./limodb.exe      # run
# open http://localhost:8080
```

---

## What This Demonstrates

| Interview Topic | Where in LIMO DB |
|-----------------|-----------------|
| Columnar storage | `TypedColumn<T>` — a vector per column |
| OLAP operations | Filter, GroupBy, Aggregate, Sort, Limit operators |
| Polymorphism | `Column` base → `TypedColumn<int>`, `TypedColumn<string>`, ... |
| Strategy Pattern | `EvictionPolicy` → `LRUPolicy`; `Operator` → concrete ops |
| Factory Pattern | `createColumn(DataType::INT)` → `TypedColumn<int64_t>` |
| Dependency Inversion | `QueryCache` depends on `EvictionPolicy` interface |
| Open/Closed | Add `LFUPolicy` without touching `QueryCache` |
| Single Responsibility | Each class does ONE thing |
| Thread pool | Fixed workers + task queue |
| Reader/writer lock | `shared_mutex` on Table and Database |
| Crash recovery | Snapshot + WAL replay |
| Caching with TTL | LRU eviction + time-based expiry |

---

## The Interview Pitch

> *"I built LIMO DB, a C++ in-memory analytical database. Data is stored in columnar format using typed vectors. Queries are executed through a pipeline of pluggable operators — filter, group-by, aggregate, sort, limit. Frequently repeated queries are served from an LRU cache with TTL. Mutations are persisted through snapshots and a write-ahead log so data survives crashes. The backend uses a thread pool for concurrent requests and exposes a JSON API that a browser dashboard consumes."*

Every word of that is backed by working code.
