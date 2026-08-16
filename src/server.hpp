#pragma once

#define WIN32_LEAN_AND_MEAN
#define _HAS_STD_BYTE 0

#include "../external/httplib.h"
#include "query_engine.hpp"
#include "cache.hpp"
#include "persistence.hpp"
#include <thread>
#include <queue>
#include <future>
#include <functional>
#include <mutex>
#include <condition_variable>
#include <atomic>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  THREAD POOL: Fixed pool of worker threads
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class ThreadPool {
private:
    vector<thread> workers_;
    queue<function<void()>> tasks_;
    mutex queueMutex_;
    condition_variable cv_;
    atomic<bool> stop_{false};

public:
    explicit ThreadPool(size_t numThreads = thread::hardware_concurrency());
    ~ThreadPool();

    template <class F, class... Args>
    auto enqueue(F&& f, Args&&... args) 
        -> future<typename invoke_result<F, Args...>::type> {
        using return_type = typename invoke_result<F, Args...>::type;

        auto task = make_shared<packaged_task<return_type()>>(
            bind(forward<F>(f), forward<Args>(args)...)
        );
        future<return_type> res = task->get_future();
        {
            unique_lock<mutex> lock(queueMutex_);
            if (stop_) {
                throw runtime_error("Enqueue on stopped ThreadPool");
            }
            tasks_.emplace([task]() { (*task)(); });
        }
        cv_.notify_one();
        return res;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  METRICS COLLECTOR: Tracks query statistics
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class MetricsCollector {
private:
    atomic<uint64_t> totalQueries_{0};
    atomic<uint64_t> totalLatencyUs_{0};

public:
    void recordQuery(double latencyMs) {
        totalQueries_++;
        totalLatencyUs_ += static_cast<uint64_t>(latencyMs * 1000.0);
    }

    nlohmann::json getMetricsJson(const QueryCache& cache, const Database& db) const {
        nlohmann::json m;
        uint64_t count = totalQueries_.load();
        uint64_t totalUs = totalLatencyUs_.load();

        m["totalQueries"] = count;
        m["avgLatencyMs"] = (count == 0) ? 0.0 : ((totalUs / 1000.0) / count);
        m["totalTables"] = db.listTables().size();
        m["totalRows"] = db.totalRows();

        CacheStats cStats = cache.getStats();
        m["cache"] = cStats.toJson();

        return m;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY SERVICE: Orchestrates Cache, Engine & WAL
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryService {
private:
    Database& db_;
    QueryCache& cache_;
    WALManager& wal_;
    MetricsCollector& metrics_;
    QueryExecutor executor_;

public:
    QueryService(Database& db, QueryCache& cache, WALManager& wal, MetricsCollector& metrics);

    QueryResult executeQuery(const nlohmann::json& query);
    void addRow(const string& table, const nlohmann::json& row);
    void updateRow(const string& table, size_t rowId, const nlohmann::json& updates);
    void deleteRow(const string& table, size_t rowId);
    void loadCSV(const string& table, const string& filePath);
    void takeSnapshot(const string& filePath);

    Database& getDatabase() { return db_; }
    QueryCache& getCache() { return cache_; }
    MetricsCollector& getMetrics() { return metrics_; }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  HTTP SERVER: REST API & static file hosting
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class HttpServer {
private:
    httplib::Server server_;
    QueryService& service_;
    int port_;
    ThreadPool pool_;

    void setupRoutes();

public:
    HttpServer(QueryService& service, int port = 8080);
    void start();
    void stop();
};

} // namespace limodb
