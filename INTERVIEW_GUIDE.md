# 🎯 LIMO DB — The Complete Interview Guide

> **Who this is for:** You're a final year B.Tech student. You've grinded LeetCode in C++. You know `vector`, `map`, `unordered_map`, recursion, DP, graphs. But you've never built a *real* C++ project. LIMO DB is your first.
>
> This guide will make sure you can **explain every decision** in this project like you designed it yourself. Because after reading this, you basically did.

---

## Table of Contents

1. [From LeetCode to Systems — What Changed?](#1-from-leetcode-to-systems--what-changed)
2. [The 60-Second Pitch](#2-the-60-second-pitch)
3. [Architecture Walkthrough](#3-architecture-walkthrough)
4. [Concept-by-Concept Deep Dive](#4-concept-by-concept-deep-dive)
5. [C++ Features You Used (And Why)](#5-c-features-you-used-and-why)
6. [Design Patterns Cheat Sheet](#6-design-patterns-cheat-sheet)
7. [The 30 Questions They WILL Ask](#7-the-30-questions-they-will-ask)
8. [How to Present This Project](#8-how-to-present-this-project)
9. [What to Say When You Don't Know](#9-what-to-say-when-you-dont-know)
10. [Bonus: The "I Built a Database" Effect](#10-bonus-the-i-built-a-database-effect)

---

# 1. From LeetCode to Systems — What Changed?

You already know more C++ than you think. Here's the bridge:

| What you did on LeetCode | What it became in LIMO DB |
|--------------------------|--------------------------|
| `vector<int>` for arrays | `vector<int64_t>` — that IS a database column |
| `unordered_map<string, int>` for counting | `unordered_map<string, CacheEntry>` — that's the cache store |
| LRU Cache (LC #146) | Literally the same thing, powering query caching |
| `sort()` with custom comparator | `SortOperator` — sorting query results |
| Filtering arrays with conditions | `FilterOperator` — the WHERE clause |
| Group anagrams (LC #49) | `GroupByOperator` — GROUP BY in databases |
| `map<string, T>` for key-value storage | `map<string, shared_ptr<Table>>` — that's the database |
| `queue<T>` in BFS | `queue<function<void()>>` — that's the thread pool task queue |

**The data structures are identical. The difference is: on LeetCode you solve puzzles. Here you connect them into a system.**

---

# 2. The 60-Second Pitch

Memorize this. Say it naturally. Practice it in the mirror.

> *"I built LIMO DB, an in-memory analytical database in C++. The core idea is columnar storage — instead of storing data row by row, each column is stored as a contiguous vector. This makes analytical queries like SUM, AVG, and GROUP BY much faster because you only touch the columns you need.*
>
> *Queries go through a pipeline of operators — scan, filter, group-by, aggregate, sort, limit — each one transforms the data and passes it to the next. Like UNIX pipes.*
>
> *Repeated queries are cached using an LRU cache with TTL, so the second time you ask the same question, it's instant. When data changes, the cache is invalidated.*
>
> *For durability, I implemented snapshots and a write-ahead log. On startup, the system loads the last snapshot and replays any mutations that happened after it.*
>
> *The backend is multi-threaded using a thread pool, exposes a REST API, and there's a browser dashboard to run queries visually."*

**That's ~45 seconds. Every sentence is backed by code you can show.**

---

# 3. Architecture Walkthrough

When they say *"Walk me through the architecture"*, draw this (on paper or whiteboard):

```
    Browser (dashboard)
         │
         │  HTTP + JSON
         ▼
    ┌─────────────────┐
    │   HTTP Server    │  ← receives request, dispatches to thread pool
    │   (httplib.h)    │
    └────────┬────────┘
             │
             ▼
    ┌─────────────────┐     cache HIT?
    │  Query Service   │────  yes → return instantly
    │  (orchestrator)  │
    └────────┬────────┘
             │ no (cache MISS)
             ▼
    ┌─────────────────┐
    │  Query Engine    │  Scan → Filter → GroupBy → Sort → Limit
    │  (pipeline)      │
    └────────┬────────┘
             │
             ▼
    ┌─────────────────┐
    │  Column Store    │  vector<int64_t>, vector<double>, vector<string>
    │  (in RAM)        │
    └────────┬────────┘
             │
             ▼
    ┌─────────────────┐
    │  Persistence     │  Snapshot (.ldb) + WAL (wal.log)
    │  (on disk)       │
    └─────────────────┘
```

Then say: *"Data flows top-down for reads. Mutations also flow down but additionally go through the WAL for durability and invalidate the cache."*

---

# 4. Concept-by-Concept Deep Dive

## 4.1 Columnar Storage

### What is it?

Traditional databases store data **row by row**:

```
Row 0: { id: 1, name: "Alice", branch: "CSE", cgpa: 9.2 }
Row 1: { id: 2, name: "Bob",   branch: "ECE", cgpa: 8.7 }
Row 2: { id: 3, name: "Carol", branch: "CSE", cgpa: 8.9 }
```

To compute `AVG(cgpa)`, you scan every row, skip `id`, `name`, `branch`, and read `cgpa`. You're touching **75% useless data**.

**Columnar storage** stores each column separately:

```
id:     [1,       2,       3      ]     ← vector<int64_t>
name:   ["Alice", "Bob",   "Carol"]     ← vector<string>
branch: ["CSE",   "ECE",   "CSE"  ]     ← vector<string>
cgpa:   [9.2,     8.7,     8.9    ]     ← vector<double>
```

Now `AVG(cgpa)` just scans one array. **Zero wasted reads.**

### Why is this faster? (CPU cache explanation)

Modern CPUs don't read one value at a time. They load **cache lines** (64 bytes). When you scan `[9.2, 8.7, 8.9, ...]`, those doubles are **contiguous in memory** — one cache line gives you 8 values. This is called **spatial locality**.

Row storage scatters `cgpa` values across memory (between `name`, `branch`, etc.), causing **cache misses** on every row.

> **Interview-ready answer:** *"Columnar storage exploits spatial locality. When computing an aggregate on one column, all values are contiguous in a vector, so the CPU prefetcher loads them efficiently. Row storage would scatter them across memory, causing cache misses on every access."*

### Where is this in our code?

```
src/column.hpp → TypedColumn<T> → data_ is literally a vector<T>
```

That `vector<T>` IS the columnar storage. There's nothing more to it.

---

## 4.2 Polymorphism & Templates

### The problem

We need columns that store different types (`int`, `double`, `string`, `bool`). But the rest of the system (Table, Query Engine) shouldn't care about the type. They should just say *"give me the value at index 5"*.

### The solution (two C++ mechanisms working together)

**1. Abstract base class — `Column`** (runtime polymorphism)

```cpp
class Column {
public:
    virtual Value getValueAt(size_t index) const = 0;  // pure virtual
    virtual void addValue(const Value& value) = 0;
    // ...
};
```

This says: *"I don't know what type I hold. But I can get/set values."*

**2. Template class — `TypedColumn<T>`** (compile-time polymorphism)

```cpp
template <typename T>
class TypedColumn : public Column {
    vector<T> data_;   // the ACTUAL storage
    // ...
};
```

This says: *"I know EXACTLY what I hold. It's a `vector<T>`."*

### How they work together

The Table stores `map<string, shared_ptr<Column>>`. It doesn't know (or care) that `"cgpa"` is a `TypedColumn<double>`. It just calls `getValueAt()`.

But the **Query Engine**, when it needs raw performance, can `dynamic_cast` to the concrete type and access `rawData()` directly.

> **Interview-ready answer:** *"I used polymorphism so the Table and Database layers work with any column type through the abstract Column interface. The actual storage is a typed vector inside TypedColumn<T>. This separates the 'what' (interface) from the 'how' (implementation)."*

### Your LeetCode connection

You've used `virtual` in LC maybe never. But you've used templates — `vector<int>`, `vector<string>`, `priority_queue<pair<int,int>>`. `TypedColumn<T>` is the same idea — a container parameterized by type.

---

## 4.3 Factory Pattern

### The problem

When loading a CSV, we read a header that says `"INT"`. We need to create a `TypedColumn<int64_t>`. But we can't write `new TypedColumn<int64_t>` because the type is decided **at runtime** (from a string), not at compile time.

### The solution

```cpp
shared_ptr<Column> createColumn(DataType type) {
    switch (type) {
        case DataType::INT:    return make_shared<TypedColumn<int64_t>>(type);
        case DataType::DOUBLE: return make_shared<TypedColumn<double>>(type);
        case DataType::STRING: return make_shared<TypedColumn<string>>(type);
        case DataType::BOOL:   return make_shared<TypedColumn<bool>>(type);
    }
    throw runtime_error("Unsupported column type");
}
```

One function. Takes a runtime enum. Returns the right object. Caller doesn't know (or care) which concrete type was created.

> **Interview-ready answer:** *"I used the Factory Pattern in createColumn(). The caller provides a runtime DataType enum, and the factory returns the correct TypedColumn<T>. This decouples object creation from usage — the Table layer never mentions concrete column types."*

### Why not just use `variant` or `any`?

You could. But `vector<variant<int64_t, double, string, bool>>` is **row-oriented** thinking disguised as columns. Every access would require a `visit()` or `get<>()`. By using `TypedColumn<int64_t>` with a raw `vector<int64_t>`, we get direct array access — the whole point of columnar storage.

---

## 4.4 Strategy Pattern

### The problem

The cache needs an eviction policy. Today it's LRU. Tomorrow you might want LFU (least frequently used) or FIFO. You don't want to rewrite the cache every time.

### The solution

Define an **interface** for eviction:

```cpp
class EvictionPolicy {
public:
    virtual void onAccess(const string& key) = 0;   // "this key was used"
    virtual string evict() = 0;                      // "who should I remove?"
    virtual void onRemove(const string& key) = 0;    // "this key was removed"
    virtual size_t size() const = 0;
};
```

Now implement LRU:

```cpp
class LRUPolicy : public EvictionPolicy {
    list<string> order_;                                  // doubly-linked list
    unordered_map<string, list<string>::iterator> map_;   // key → position
    // ...
};
```

The cache uses `unique_ptr<EvictionPolicy>`. It doesn't know it's LRU. It just calls `evict()` when full.

### Where else do we use Strategy?

The Query Engine! Each `Operator` (Filter, Sort, GroupBy, Limit) is a strategy:

```cpp
class Operator {
public:
    virtual ResultSet execute(const ResultSet& input) = 0;
};
```

The executor builds a `vector<unique_ptr<Operator>>` and runs them in sequence. It doesn't know (or care) what each operator does internally.

> **Interview-ready answer:** *"Strategy Pattern appears twice. In the cache: EvictionPolicy is the interface, LRUPolicy is the strategy — I can swap to LFU without touching the cache. In the query engine: each Operator is a strategy that transforms data. The executor doesn't know which operators are in the pipeline; it just calls execute() on each."*

---

## 4.5 LRU Cache (Your LeetCode Bridge!)

### You already solved this

LeetCode #146. LRU Cache. You probably solved it with a doubly-linked list + hash map. **That's exactly what we built.**

```cpp
class LRUPolicy : public EvictionPolicy {
    list<string> order_;                                  // front = most recent
    unordered_map<string, list<string>::iterator> map_;   // O(1) lookup
};
```

### How it works here

```
1. Query comes in: { table: "students", filter: cgpa > 8 }
2. Hash the JSON query → "a7f3b2c1..."
3. Check cache: cache.get("a7f3b2c1...")
   → Found + not expired? Return cached result (CACHE HIT)
   → Not found? Run query, store result (CACHE MISS)
4. On data mutation (INSERT/UPDATE/DELETE): cache.clear()
```

### What's the TTL part?

Each cache entry has an expiration time:

```cpp
struct CacheEntry {
    QueryResult result;
    chrono::steady_clock::time_point insertedAt;
    chrono::seconds ttl;    // default: 300 seconds (5 minutes)
};
```

On `get()`, we check: `if (now - insertedAt > ttl) → expired → remove → cache MISS`.

### Why clear cache on mutations?

If someone inserts a new student, cached query results are **stale**. The simplest correct approach: invalidate everything. A production database would track which queries are affected by which table mutations — that's too complex for us.

> **Interview-ready answer:** *"The cache is LRU with TTL. The LRU part is the classic list + hashmap, O(1) access and eviction. TTL ensures stale data expires even without eviction pressure. When data is mutated, we invalidate the entire cache — simple and correct, though a production system might do finer-grained invalidation."*

---

## 4.6 Thread Pool & Concurrency

### Why not just create a thread per request?

Thread creation is expensive (~1ms). If 100 requests come in, you'd create 100 threads, each consuming ~1MB stack space. That's 100MB just for stacks. And when they finish, you destroy them. Next 100 requests? Create 100 more.

A thread pool creates **N threads once** and reuses them forever.

### How it works

```
Main thread creates 4 workers (or however many CPU cores you have)

Request 1 →  ┌─────────────────┐  → Worker 1 picks it up
Request 2 →  │   Task Queue     │  → Worker 2 picks it up
Request 3 →  │   (thread-safe)  │  → Worker 3 picks it up
Request 4 →  └─────────────────┘  → Worker 4 picks it up
Request 5 → waits in queue until a worker is free
```

### The code (simplified)

```cpp
class ThreadPool {
    vector<thread> workers_;           // fixed set of threads
    queue<function<void()>> tasks_;    // pending work
    mutex queueMutex_;                // protects the queue
    condition_variable cv_;           // wakes sleeping workers
    atomic<bool> stop_{false};
};
```

Each worker runs a loop:

```cpp
while (true) {
    // 1. Lock the queue
    // 2. Wait until there's a task OR we're stopping
    // 3. Pop the task
    // 4. Unlock
    // 5. Execute the task
}
```

### Your LeetCode connection

You used `queue<T>` in BFS. This is the same — except instead of storing graph nodes, we store **functions** (tasks). And instead of one thread popping from the queue, multiple worker threads compete to pop.

### The reader-writer lock

```cpp
mutable shared_mutex mutex_;
```

In the Table and Database classes:

- **Multiple queries** can read the table **simultaneously** (`shared_lock`)
- **Mutations** (insert/update/delete) get **exclusive access** (`unique_lock`)

This is crucial for an analytics database — reads are far more common than writes.

> **Interview-ready answer:** *"I used a fixed-size thread pool to avoid the overhead of creating and destroying threads per request. Workers block on a condition variable until tasks arrive. For data access, I used shared_mutex — multiple readers can query simultaneously, but writes get exclusive access. This matches the read-heavy workload of an analytics database."*

---

## 4.7 Crash Recovery (WAL + Snapshot)

### The problem

Everything is in RAM. Power goes out. All data is gone.

### Solution: two complementary mechanisms

**1. Snapshot** — Save EVERYTHING to a file periodically

```
snapshot.ldb contains:
    "LIMODB" (magic bytes)
    version: 1
    number of tables: 1
    table "students":
        columns: [id:INT, name:STRING, branch:STRING, cgpa:DOUBLE, ...]
        rows: 50
        data: [1, 2, 3, ...], ["Alice", "Bob", ...], ...
```

**2. WAL (Write-Ahead Log)** — Log every change as it happens

```
data/wal.log:
    1692345600 INSERT students {"id":101,"name":"Eve","branch":"CSE","cgpa":9.1}
    1692345601 UPDATE students 3 {"cgpa":9.5}
    1692345602 DELETE students 5
```

### Recovery on startup

```
1. Load last snapshot (gets you to state at snapshot time)
2. Replay WAL entries (applies changes that happened AFTER the snapshot)
3. Database is fully recovered!
```

### Why both?

- **Snapshot alone** → You'd lose all changes since the last snapshot
- **WAL alone** → Replaying millions of operations is slow
- **Both** → Snapshot gives you 95% instantly, WAL fills in the gap

### Why is it called "Write-AHEAD" Log?

Because we write the log **BEFORE** (ahead of) confirming the mutation to the user. The sequence is:

```
1. Write to WAL file (fsync to disk)
2. Apply mutation to in-memory data
3. Return success to client
```

If the process crashes between steps 1 and 2, the WAL has the entry and replay will fix it.

> **Interview-ready answer:** *"I implemented crash recovery using snapshots and a write-ahead log. Snapshots periodically serialize the entire database to disk. The WAL appends every mutation as a text line. On startup, we load the snapshot first (fast bulk restore), then replay the WAL (applies incremental changes since the snapshot). This is the same approach used by PostgreSQL and Redis."*

---

## 4.8 Pipeline Architecture

### What is it?

Each query goes through a series of **operators**, each one transforming the data:

```
ScanOperator      → read raw columns into a ResultSet
     ↓
FilterOperator    → remove rows that don't match (WHERE cgpa > 8)
     ↓
GroupByOperator   → group + aggregate (GROUP BY branch, AVG(cgpa))
     ↓
SortOperator      → order the results (ORDER BY AVG(cgpa) DESC)
     ↓
LimitOperator     → keep only first N rows (LIMIT 10)
     ↓
ResultSet out!
```

### Why is this good?

1. **Each operator is independent** — `FilterOperator` doesn't know `SortOperator` exists
2. **Easy to add new operators** — write a new class, plug it in (Open/Closed Principle)
3. **Easy to test** — test each operator in isolation
4. **Composable** — any combination of operators works

### Your LeetCode connection

Think of it like function chaining:

```cpp
// LeetCode style:
auto result = limit(sort(groupBy(filter(scan(table), condition), keys), col), n);

// LIMO DB style (same thing, clearer):
vector<unique_ptr<Operator>> pipeline;
pipeline.push_back(make_unique<ScanOperator>(table));
pipeline.push_back(make_unique<FilterOperator>("cgpa", ">", 8.0));
pipeline.push_back(make_unique<GroupByOperator>(keys, aggs));
pipeline.push_back(make_unique<SortOperator>("AVG(cgpa)", false));
pipeline.push_back(make_unique<LimitOperator>(10));

ResultSet result = {};
for (auto& op : pipeline) {
    result = op->execute(result);
}
```

> **Interview-ready answer:** *"Queries are processed through a pipeline of operators. Each operator takes a ResultSet in and produces a ResultSet out. This is the Strategy Pattern applied to query execution — the executor doesn't know which operators are in the pipeline, it just iterates through them. Adding a new operation means writing one new class without touching existing code."*

---

# 5. C++ Features You Used (And Why)

If they ask *"What C++ features did you use?"*, here's your organized answer:

### C++11 features
| Feature | Where | Why |
|---------|-------|-----|
| `shared_ptr` / `unique_ptr` | Column, Table, EvictionPolicy | Automatic memory management, no `delete` calls |
| `auto` | Throughout | Type inference for readability |
| `lambda` | `visit()`, `sort()`, thread pool | Inline functions for callbacks |
| `thread`, `mutex` | ThreadPool, WALManager | Concurrency primitives |
| `condition_variable` | ThreadPool | Workers sleep until tasks arrive |
| `atomic<uint64_t>` | MetricsCollector, CacheStats | Lock-free counters for statistics |
| `chrono` | Cache TTL, query timing | Precise time measurement |

### C++14 features
| Feature | Where | Why |
|---------|-------|-----|
| `make_unique` | Pipeline operators, HttpServer | Safe unique_ptr construction |
| `decay_t`, `is_same_v` | TypedColumn, types.hpp | Template metaprogramming shortcuts |

### C++17 features
| Feature | Where | Why |
|---------|-------|-----|
| `variant<int64_t, double, string, bool>` | `Value` type | Type-safe union (holds one of multiple types) |
| `visit()` | Everywhere `Value` is used | Pattern matching on variant contents |
| `optional<QueryResult>` | Cache::get() | "Might return nothing" without null pointers |
| `shared_mutex` | Table, Database, QueryCache | Multiple readers OR one writer |
| `if constexpr` | TypedColumn | Compile-time branching in templates |

### What to say about `using namespace std;`

> *"I used `using namespace std;` throughout to keep the code readable and concise — this is a standalone application, not a library. In a library or large codebase, I'd use explicit `std::` prefixes or targeted `using` declarations to avoid name collisions."*

---

# 6. Design Patterns Cheat Sheet

Print this. Tape it to your wall. Review it the night before.

| Pattern | What it means | Where in LIMO DB | One-liner |
|---------|--------------|------------------|-----------|
| **Factory** | A function creates objects without exposing the creation logic | `createColumn(DataType::INT)` → `TypedColumn<int64_t>` | *"Runtime type → correct object"* |
| **Strategy** | Define a family of algorithms, make them interchangeable | `EvictionPolicy` → `LRUPolicy`; `Operator` → Filter/Sort/... | *"Same interface, different behavior"* |
| **Template Method** | Base class defines the skeleton, subclasses fill in steps | `Column::getValueAt()` → `TypedColumn<T>::getValueAt()` | *"Contract in base, details in derived"* |
| **Pipeline** | Chain of processors, each transforms data | Scan → Filter → GroupBy → Sort → Limit | *"Data flows through stages"* |
| **Dependency Inversion** | High-level modules don't depend on low-level; both depend on abstractions | `QueryCache` depends on `EvictionPolicy` (interface), not `LRUPolicy` (concrete) | *"Depend on interfaces, not implementations"* |
| **Single Responsibility** | Each class does ONE thing | `FilterOperator` only filters. `SortOperator` only sorts. | *"One reason to change"* |
| **Open/Closed** | Open for extension, closed for modification | Add `LFUPolicy` without touching `QueryCache` | *"Extend, don't modify"* |

---

# 7. The 30 Questions They WILL Ask

## About the project itself

**Q1: What does your project do?**
> Use the 60-second pitch from Section 2.

**Q2: Why columnar storage instead of row storage?**
> *"Analytical queries (SUM, AVG, GROUP BY) typically access a few columns across many rows. Columnar storage keeps each column contiguous in memory, so scanning one column doesn't touch any other data. It also benefits from CPU cache line prefetching due to spatial locality."*

**Q3: How does a query get executed?**
> Draw the pipeline. Explain each stage. Mention that the JSON query is parsed and converted into a `vector<unique_ptr<Operator>>`, then executed sequentially.

**Q4: Why not use SQL?**
> *"Building an SQL parser is a project in itself. I used structured JSON queries instead, which maps cleanly to the operator pipeline without parsing complexity. The core OLAP concepts are identical."*

**Q5: How does your cache work?**
> *"It's an LRU cache with TTL. The JSON query is hashed to produce a cache key. On a hit, I check if the TTL has expired. On a miss, I run the query and store the result. When data mutates, the entire cache is invalidated."*

**Q6: What's the time complexity of your cache operations?**
> *"O(1) for both get and put. The LRU ordering uses a doubly-linked list, and a hash map provides O(1) access to list nodes for repositioning."*

**Q7: How do you handle concurrent requests?**
> *"Thread pool with N worker threads. Each HTTP request becomes a task in a queue. Workers pull tasks using a condition variable. Data access is protected by shared_mutex — multiple reads happen in parallel, writes get exclusive access."*

**Q8: What happens if the server crashes?**
> *"On startup, we load the last snapshot file and replay the WAL. The snapshot gives us the bulk of the data instantly. The WAL fills in any mutations that happened after the snapshot."*

---

## About C++ specifics

**Q9: What is `std::variant`?**
> *"A type-safe union. My `Value` type is `variant<int64_t, double, string, bool>` — it holds exactly one of those types at any time. Unlike a C union, variant knows which type it currently holds, and accessing the wrong type throws an exception."*

**Q10: What is `std::visit`?**
> *"A function that performs pattern matching on a variant. You pass it a callable (usually a lambda) and the variant. It calls the lambda with the actual value inside, correctly typed. I use it for serialization, comparison, and type conversion."*

**Q11: What is `std::optional`?**
> *"A container that either holds a value or is empty. My cache's `get()` returns `optional<QueryResult>` — it either has a cached result or it doesn't. This is cleaner than returning a null pointer or using a bool output parameter."*

**Q12: What is `shared_mutex`?**
> *"A reader-writer lock. `shared_lock` lets multiple threads read simultaneously. `unique_lock` gives exclusive write access. I use it on tables because OLAP workloads are read-heavy — multiple queries should run in parallel without blocking each other."*

**Q13: What is `if constexpr`?**
> *"Compile-time if statement. In TypedColumn's addValue(), I need different code paths for different types. `if constexpr` evaluates the condition at compile time and only compiles the matching branch. Regular `if` would try to compile ALL branches, causing type errors."*

**Q14: Why `shared_ptr` for columns and `unique_ptr` for operators?**
> *"Columns are shared between the Table and any ongoing queries — multiple owners. So `shared_ptr` with reference counting. Operators are owned exclusively by the pipeline that created them — one owner. So `unique_ptr` with zero overhead."*

**Q15: Why `make_shared` instead of `new`?**
> *"Two reasons: it's exception-safe (no memory leak if the constructor throws), and it allocates the object and control block together (one allocation instead of two)."*

---

## About design decisions

**Q16: Why did you choose C++ over Python/Java?**
> *"An in-memory database needs maximum control over memory layout. Columnar storage relies on contiguous arrays — in C++, `vector<double>` guarantees that. In Java, an `ArrayList<Double>` stores boxed objects scattered across the heap. Python adds even more indirection. C++ lets me put data exactly where the CPU can access it fastest."*

**Q17: Why header-only libraries (httplib.h, json.hpp)?**
> *"Simplicity. No build system configuration, no linking issues, no dependency management. Just `#include` and it works. For a project this size, it's the right trade-off."*

**Q18: Why not use a database library like SQLite?**
> *"The whole point was to build the database, not use one. Every component — storage, query engine, cache, persistence — is educational."*

**Q19: Your column.hpp has a lot of type conversion code. Isn't that complex?**
> *"Yes, that's the price of type-safe columnar storage. When JSON sends a number, we don't know if it's int or double. The conversion logic in `addValue()` handles all cross-type cases. In a production database, this would be even more complex with nullability, dates, and fixed-precision decimals."*

**Q20: Why invalidate the entire cache on mutation instead of just affected queries?**
> *"Simplicity and correctness. Tracking which cached queries depend on which rows requires a dependency graph — significant complexity for marginal benefit. Full invalidation is O(1) and always correct. I'd optimize this only if profiling showed cache invalidation was a bottleneck."*

---

## Systems design questions

**Q21: How would you scale this to multiple machines?**
> *"For reads: partition tables across machines by column groups (vertical partitioning) or row ranges (horizontal partitioning/sharding). For writes: designate a primary node that replicates WAL entries to replicas. The cache could be shared via a distributed cache like Redis. But honestly, for analytical workloads, a single machine with enough RAM handles surprisingly large datasets."*

**Q22: What's the maximum data size this can handle?**
> *"Limited by RAM. A machine with 64GB RAM could hold ~1 billion double values in a single column (8 bytes each). The columnar format is space-efficient because we don't store field names per row."*

**Q23: How would you add JOIN support?**
> *"I'd add a JoinOperator to the pipeline. The simplest approach is a hash join: build a hash map on the smaller table's join column, then probe with the larger table. This is O(n + m) where n and m are table sizes."*

**Q24: What if two users update the same row simultaneously?**
> *"The shared_mutex ensures only one write happens at a time (exclusive lock). This is pessimistic concurrency control. For higher concurrency, you'd use MVCC (Multi-Version Concurrency Control) — each transaction sees a consistent snapshot, and conflicts are detected at commit time."*

**Q25: How would you add authentication?**
> *"Add a middleware layer in the HTTP server that checks an API key or JWT token before routing to the query service. The token would map to a user with permissions on specific tables."*

---

## Tricky / deep questions

**Q26: Your snapshot writes the entire database. What if it crashes mid-write?**
> *"Good catch. Currently, a crash during snapshot would leave a corrupted file. The fix: write to a temporary file first, then atomically rename it over the old snapshot. Rename is atomic on most file systems. This is called write-ahead with atomic rename."*

**Q27: Is your thread pool implementation lock-free?**
> *"No, it uses a mutex + condition variable. A lock-free queue (like Michael-Scott queue with CAS operations) would have better worst-case latency but is much harder to implement correctly. For HTTP request handling, the mutex-based approach is fine — the lock is held for nanoseconds (just push/pop), while the actual work takes milliseconds."*

**Q28: What's the difference between your WAL and a message queue like Kafka?**
> *"Both are append-only logs. But WAL is local and single-purpose (crash recovery). Kafka is distributed and multi-purpose (event streaming, decoupling producers/consumers, replay). Conceptually similar, vastly different in scope."*

**Q29: Can your cache have inconsistent results if a query runs while data is being mutated?**
> *"No. The shared_mutex ensures read-write exclusion at the table level. A query acquires a shared lock, which blocks until any in-progress write releases its exclusive lock. So a query always sees a consistent snapshot of the data."*

**Q30: If you had to rewrite this project, what would you do differently?**
> *"Three things: (1) Use memory-mapped files for persistence instead of manual serialization — simpler and faster for large datasets. (2) Add a query optimizer that reorders operators (e.g., push filters before sorts to reduce data size early). (3) Implement MVCC instead of shared_mutex for true concurrent reads and writes."*

---

# 8. How to Present This Project

### In a resume (one bullet point)

> **LIMO DB** — Built an in-memory columnar OLAP database in C++ with a pipeline query engine (filter, GROUP BY, aggregation, sort), LRU cache with TTL, crash recovery via snapshots and write-ahead logging, multi-threaded HTTP server, and a browser-based dashboard. (~3000 lines of C++/JS)

### In a cover letter (one paragraph)

> I built LIMO DB to deepen my understanding of database internals and systems programming. It's an in-memory analytical database that stores data in columnar format for fast OLAP queries. The project demonstrates design patterns (Strategy, Factory, Pipeline), concurrency control (thread pool, reader-writer locks), durability (WAL + snapshots), and caching (LRU with TTL). Every component was built from scratch in C++ with no ORM or database library — just raw data structures and algorithms.

### In an interview (structure your answer)

1. **Start with the problem** — *"Analytical queries are slow on row-oriented data"*
2. **State your solution** — *"Columnar storage + in-memory processing"*
3. **Walk through the architecture** — *Draw the diagram from Section 3*
4. **Highlight one deep concept** — *Pick whatever you're most comfortable with*
5. **Mention trade-offs** — *"I chose simplicity over X because..."*
6. **End with what you'd improve** — *Shows maturity*

### Demo script (if they ask you to show it)

1. Open the browser dashboard (`http://localhost:8080`)
2. Show the loaded dataset (students table)
3. Run a simple query: *"Average CGPA by branch for students with CGPA > 8"*
4. Point out the execution time
5. Run the **same query again** — show the cache hit (near-zero time)
6. Insert a new row via the API — mention that cache is now invalidated
7. Run the query again — cache miss, recomputed

---

# 9. What to Say When You Don't Know

This is crucial. Here are templates:

### When asked about something outside your project's scope

> *"I didn't implement that in this project because [reason], but here's how I'd approach it: [brief idea]."*

Example: *"I didn't implement joins because my focus was on single-table analytical queries. But I'd add a HashJoinOperator to the pipeline — build a hash map on the smaller table, probe with the larger one. O(n+m) time."*

### When asked about a concept you haven't studied

> *"I'm not deeply familiar with [concept] yet, but based on what I know about [related concept], I'd guess it works like [reasonable inference]."*

### When they ask "did you write all this yourself?"

Be honest:

> *"I designed the architecture and wrote the implementation with guidance from references and documentation. I can explain every design decision and every line of code because I built it incrementally, phase by phase, understanding each concept before moving to the next."*

Nobody cares if you had help. They care if you **understand** it. This guide ensures you do.

---

# 10. Bonus: The "I Built a Database" Effect

Most B.Tech students put these on their resume:
- TODO app in React
- Weather app using an API
- CRUD app with Node + MongoDB
- Calculator in Java

You put: **"I built an in-memory analytical database from scratch in C++."**

The interviewer's brain immediately categorizes you differently. Not because the project is harder (it's ~3000 lines). But because it shows:

1. **You understand data structures at a systems level** — not just LeetCode puzzles
2. **You understand concurrency** — threads, locks, condition variables
3. **You understand durability** — how data survives crashes
4. **You understand caching** — why it matters, how to invalidate
5. **You understand design patterns** — in context, not from a textbook
6. **You can build end-to-end** — backend, API, frontend

That's the difference between *"I can solve DP problems"* and *"I can build systems."*

Both are valuable. But when companies hire, they're building systems, not solving puzzles.

---

# Quick Reference Card

Cut this out. Keep it in your pocket before the interview.

```
PROJECT:     LIMO DB — In-Memory Columnar OLAP Database
LANGUAGE:    C++17
LINES:       ~3000 (C++ + JS)
PATTERNS:    Factory, Strategy, Pipeline, Dependency Inversion
DATA:        Columnar (vector<T> per column)
QUERY:       JSON → Pipeline (Scan→Filter→GroupBy→Sort→Limit)
CACHE:       LRU + TTL, O(1) get/put
PERSISTENCE: Snapshot (full save) + WAL (incremental log)
CONCURRENCY: Thread pool + shared_mutex (reader-writer)
API:         REST/JSON over HTTP
FRONTEND:    Vanilla HTML/CSS/JS dashboard

KEY INSIGHT: "A column is just a vector<T>. That's the whole idea."
```

---

*You don't need to memorize this entire guide. Read it once fully. Then re-read sections 2, 6, 7, and 8 the night before your interview. You'll walk in knowing more about systems than 95% of candidates at your level.*
