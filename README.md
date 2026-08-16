# ⚡ LIMO DB — Lightweight In-Memory OLAP Database

<div align="center">

### A Fast, In-Memory Columnar Database Engine in Modern C++

[![C++17](https://img.shields.io/badge/C%2B%2B-17-00599C?logo=c%2B%2B&logoColor=white)](https://en.cppreference.com/w/cpp/17)
[![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-blue)](#-quickstart-in-30-seconds)
[![Benchmarks](https://img.shields.io/badge/Benchmarks-Verified%20Real-brightgreen.svg)](#-verified-benchmarks)
[![Copyright](https://img.shields.io/badge/Copyright-All%20Rights%20Reserved-red.svg)](#-copyright--usage-terms)

<br />

**LIMO DB** is a lightweight, analytical (OLAP) database engine that runs **100% in RAM**.  
It stores data **column-by-column** for blazing-fast aggregations, caches frequent queries in **$O(1)$ time**, logs changes to survive restarts, and comes with an **interactive web console**.

[🚀 Quickstart](#-quickstart-in-30-seconds) • [💡 Why LIMO DB?](#-why-limo-db) • [⚡ Benchmarks](#-verified-benchmarks) • [🏗️ Architecture](#-how-it-works) • [📡 API Reference](#-rest-api) • [📘 Interview Guide](INTERVIEW_GUIDE.md)

</div>

---

## 💡 Why LIMO DB?

### The Problem: Row Stores are Slow for Analytics
Traditional databases store records row-by-row:
```
Row 1: { id: 101, name: "Alice", branch: "CSE",  cgpa: 9.4, email: "..." }
Row 2: { id: 102, name: "Bob",   branch: "ECE",  cgpa: 8.7, email: "..." }
Row 3: { id: 103, name: "Carol", branch: "CSE",  cgpa: 9.1, email: "..." }
```
When you ask: **`"What is the average CGPA of CSE students?"`**, a row-store loads the *entire row* into memory—wasting CPU cache on names, IDs, and emails that you never asked for.

---

### The Solution: Columnar Storage
LIMO DB groups data by column instead of row:
```
id:     [ 101,     102,     103   ]   ──> vector<int64_t>
name:   [ "Alice", "Bob",   "Carol"]  ──> vector<string>
branch: [ "CSE",   "ECE",   "CSE" ]   ──> vector<string>
cgpa:   [ 9.4,     8.7,     9.1   ]   ──> vector<double>  ✨ Only touch this!
```

To compute `AVG(cgpa)`, LIMO DB streams **only the `cgpa` vector** directly into CPU cache lines.  
Result? **Zero wasted memory bandwidth, up to 9.6× faster scans.**

---

## ✨ What Makes LIMO DB Special?

| Feature | How It Works | Why You'll Love It |
| :--- | :--- | :--- |
| 🏎️ **Columnar in RAM** | Data lives in contiguous `vector<T>` arrays | Queries run in microseconds without disk lag |
| 🪈 **Pipeline Engine** | `Scan ➔ Filter ➔ GroupBy ➔ Sort ➔ Limit` | Modular, extensible UNIX-pipe-style execution |
| ⚡ **O(1) Query Cache** | Doubly-linked list + hash map + TTL | Repeated queries return in **~1.7 microseconds** |
| 🛡️ **Crash-Proof** | Binary Snapshot (`.ldb`) + Write-Ahead Log | Data survives server restarts without losing writes |
| 🧵 **Multi-Threaded** | Built-in Worker ThreadPool + `shared_mutex` | Parallel queries without blocking each other |
| 🖥️ **Web Dashboard** | Clean dark-mode dashboard included | Run queries visually, upload CSVs, view live stats |

---

## 🚀 Quickstart in 30 Seconds

### 1. Compile
```bash
# Clone repository
git clone https://github.com/your-username/limodb.git
cd limodb

# Build executable with single command
make
```

### 2. Run
```bash
./limodb.exe    # Windows
./limodb        # Linux / macOS
```

### 3. Open Dashboard
Open your browser to:
👉 **`http://localhost:8080`**

You'll see the live dashboard preloaded with the sample dataset, ready to query!

---

## ⚡ Verified Benchmarks

### 🖥️ Test Hardware Environment
- **Device:** `Acer_Aspire_7`
- **Processor:** 12th Gen Intel(R) Core(TM) i5-12450H (8 Cores: 4P + 4E, 12 Threads @ 2.00 GHz base, Turbo up to 4.40 GHz)
- **RAM:** 16.0 GB (15.7 GB usable)
- **OS:** 64-bit Windows 11 (x64-based processor)
- **Compiler:** GCC 16.1.0 (MSYS2 UCRT64) with `-std=c++17 -O2` optimization

---

### 1. Single-Column Scan: `AVG(cgpa)`
| Rows | Row-Store Baseline | LIMO DB (Columnar) | Real Speedup |
| :--- | :--- | :--- | :--- |
| **100,000** | `0.445 ms` | **`0.061 ms`** | 🚀 **7.3× faster** |
| **500,000** | `2.368 ms` | **`0.262 ms`** | 🚀 **9.0× faster** |
| **1,000,000** | `4.826 ms` | **`0.500 ms`** | 🚀 **9.6× faster** |

---

### 2. Filtered Aggregation: `cgpa > 8.0 ➔ AVG(cgpa)`
| Rows | Row-Store Baseline | LIMO DB (Columnar) | Real Speedup |
| :--- | :--- | :--- | :--- |
| **100,000** | `0.786 ms` | **`0.365 ms`** | ⚡ **2.1× faster** |
| **500,000** | `3.860 ms` | **`1.805 ms`** | ⚡ **2.1× faster** |
| **1,000,000** | `8.231 ms` | **`3.819 ms`** | ⚡ **2.2× faster** |

---

### 3. $O(1)$ Query Result Cache
```
  Cold Query Execution (100k rows)   ████████████████████████████ 30.5 ms
  Warm Query Cache Hit               █ 0.0017 ms (1.7 µs)  ──>  17,900x faster!
```
- **Cache Hit Latency:** **`~1.7 microseconds`** (0.0017 ms)
- **Cache Throughput:** **`> 580,000 Queries / Second`**

Want to verify on your own machine? Run:
```bash
make bench
```

---

## 🏗️ How It Works

Here is how a request travels through LIMO DB:

```
                   ┌───────────────────────────────────┐
                   │    Web Console / REST Client      │
                   └─────────────────┬─────────────────┘
                                     │ JSON Query
                                     ▼
                   ┌───────────────────────────────────┐
                   │       HTTP Server & Pool          │
                   └─────────────────┬─────────────────┘
                                     │
                                     ▼
                   ┌───────────────────────────────────┐
                   │           Query Service           │
                   └──────┬─────────────────────┬──────┘
                          │                     │
                Cache Hit │ (Instant)           │ Log Mutation
                          ▼                     ▼
              ┌───────────────────────┐  ┌─────────────┐
              │    LRU Cache (TTL)    │  │   WAL Log   │
              │  1.7 µs response time │  │  durability │
              └───────────────────────┘  └─────────────┘
                          │ (Cache Miss)
                          ▼
              ┌────────────────────────────────────────┐
              │          OLAP Pipeline Engine          │
              │  Scan ➔ Filter ➔ GroupBy ➔ Sort ➔ Limit│
              └──────────────────┬─────────────────────┘
                                 │
                                 ▼
              ┌────────────────────────────────────────┐
              │        In-Memory Column Store          │
              │  vector<int64_t>, vector<double>, ...  │
              └────────────────────────────────────────┘
```

---

## 🔍 How Queries Look

LIMO DB uses clean, readable JSON queries:

```json
{
  "table": "students",
  "filter": {
    "column": "cgpa",
    "operator": ">",
    "value": 8.0
  },
  "groupBy": ["branch"],
  "select": [
    "branch",
    { "function": "AVG", "column": "cgpa", "alias": "avg_cgpa" },
    { "function": "COUNT", "column": "*", "alias": "total_students" }
  ],
  "orderBy": {
    "column": "avg_cgpa",
    "direction": "DESC"
  },
  "limit": 5
}
```

---

## 📡 REST API

| Endpoint | Method | What it does |
| :--- | :--- | :--- |
| `/api/datasets` | `GET` | List all tables in memory |
| `/api/datasets/:name` | `GET` | Get table schema and preview sample rows |
| `/api/datasets` | `POST` | Load a new CSV file into the database |
| `/api/query` | `POST` | Execute an analytical OLAP query |
| `/api/table/:name/rows` | `POST` | Insert a new row (persisted to WAL) |
| `/api/table/:name/rows/:id` | `PUT` | Update a row by index (persisted to WAL) |
| `/api/table/:name/rows/:id` | `DELETE`| Delete a row by index (persisted to WAL) |
| `/api/metrics` | `GET` | Get total queries and average latency |
| `/api/cache/stats` | `GET` | Get cache hit count, miss count, and hit rate |
| `/api/snapshot` | `POST` | Force an instant binary snapshot to disk |

---

## 🧩 Clean Design Patterns Under the Hood

- **Factory Pattern** (`createColumn`): Automatically maps runtime column types to concrete C++ typed vectors.
- **Strategy Pattern** (`Operator` & `EvictionPolicy`): Makes query steps (`Filter`, `Sort`) and cache policies (`LRU`) completely pluggable.
- **Dependency Inversion** (`QueryCache`): The cache container depends on an abstract policy interface rather than hardcoded logic.
- **Pipeline Architecture** (`QueryExecutor`): Chained operators stream data through transformations with zero temp-disk overhead.
- **Reader-Writer Locks** (`std::shared_mutex`): Multiple users can query in parallel without waiting, while mutations are safely isolated.

---

## 📂 Project Structure

```
limodb/
├── Makefile                 # One-command build & bench script
├── benchmark.cpp            # Real hardware performance harness
├── external/                # Single-header dependencies (httplib, json)
├── src/                     # C++17 Core Engine
│   ├── column.hpp           # TypedColumn<T> in-memory vectors
│   ├── table.hpp / .cpp     # Table abstraction & CSV loader
│   ├── database.hpp / .cpp  # Database root container
│   ├── query_engine.hpp/.cpp# Scan, Filter, GroupBy, Sort, Limit
│   ├── cache.hpp / .cpp     # O(1) LRU Cache with TTL
│   ├── persistence.hpp/.cpp # Binary Snapshot & WAL crash recovery
│   ├── server.hpp / .cpp    # Multi-threaded HTTP REST API
│   └── main.cpp             # Entry point & bootstrap
├── frontend/                # Interactive Web Console
│   ├── index.html           # UI layout
│   ├── style.css            # Dark glassmorphism styling
│   └── app.js               # Query builder & live metrics
└── data/
    └── students.csv         # Sample dataset
```

---

## 🎓 Preparing for Interviews?

LIMO DB comes with a complete companion guide:
📖 **[`INTERVIEW_GUIDE.md`](INTERVIEW_GUIDE.md)**

It includes:
- A 60-second elevator pitch
- 30 technical Q&As with word-for-word answers
- Deep-dives on concurrency, memory layout, and crash recovery
- Resume bullet points and architecture defense tips

---

## 🔒 Copyright & Usage Terms

© 2026 Mannat. All Rights Reserved.

This project is a personal engineering showcase created strictly for **portfolio demonstration and technical interview evaluation**.

- **No Unauthorized Distribution:** You may not copy, rehost, or distribute this codebase or its derivative works as your own.
- **No Commercial Use:** Commercial deployment or resale is strictly prohibited.
- **Evaluation Only:** Code review by recruiters, hiring managers, and academic evaluators for hiring assessment is permitted.
