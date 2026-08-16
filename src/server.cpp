#include "server.hpp"
#include <iostream>
#include <fstream>
#include <sstream>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// ThreadPool Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
ThreadPool::ThreadPool(size_t numThreads) {
    if (numThreads == 0) numThreads = 4;
    for (size_t i = 0; i < numThreads; ++i) {
        workers_.emplace_back([this]() {
            while (true) {
                function<void()> task;
                {
                    unique_lock<mutex> lock(this->queueMutex_);
                    this->cv_.wait(lock, [this]() {
                        return this->stop_ || !this->tasks_.empty();
                    });
                    if (this->stop_ && this->tasks_.empty()) {
                        return;
                    }
                    task = move(this->tasks_.front());
                    this->tasks_.pop();
                }
                task();
            }
        });
    }
}

ThreadPool::~ThreadPool() {
    stop_ = true;
    cv_.notify_all();
    for (thread& worker : workers_) {
        if (worker.joinable()) {
            worker.join();
        }
    }
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// QueryService Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
QueryService::QueryService(Database& db, QueryCache& cache, WALManager& wal, MetricsCollector& metrics)
    : db_(db), cache_(cache), wal_(wal), metrics_(metrics) {}

QueryResult QueryService::executeQuery(const nlohmann::json& query) {
    string key = QueryCache::hashQuery(query);

    // 1. Check Query Cache
    auto cached = cache_.get(key);
    if (cached.has_value()) {
        metrics_.recordQuery(cached->executionTimeMs);
        return cached.value();
    }

    // 2. Cache MISS: Run through OLAP Engine
    QueryResult result = executor_.execute(query, db_);

    // 3. Save into Query Cache
    cache_.put(key, result);

    metrics_.recordQuery(result.executionTimeMs);
    return result;
}

void QueryService::addRow(const string& table, const nlohmann::json& row) {
    shared_ptr<Table> tbl = db_.getTable(table);
    tbl->addRow(row);
    wal_.logInsert(table, row);
    cache_.clear(); // Invalidate cache on write
}

void QueryService::updateRow(const string& table, size_t rowId, const nlohmann::json& updates) {
    shared_ptr<Table> tbl = db_.getTable(table);
    tbl->updateRow(rowId, updates);
    wal_.logUpdate(table, rowId, updates);
    cache_.clear();
}

void QueryService::deleteRow(const string& table, size_t rowId) {
    shared_ptr<Table> tbl = db_.getTable(table);
    tbl->deleteRow(rowId);
    wal_.logDelete(table, rowId);
    cache_.clear();
}

void QueryService::loadCSV(const string& table, const string& filePath) {
    shared_ptr<Table> tbl = db_.createTable(table);
    tbl->loadFromCSV(filePath);
    cache_.clear();
}

void QueryService::takeSnapshot(const string& filePath) {
    SnapshotManager snap;
    snap.save(db_, filePath);
    wal_.truncate();
}

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
// HttpServer Implementation
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
HttpServer::HttpServer(QueryService& service, int port)
    : service_(service), port_(port), pool_(4) {
    setupRoutes();
}

static void setCorsHeaders(httplib::Response& res) {
    res.set_header("Access-Control-Allow-Origin", "*");
    res.set_header("Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    res.set_header("Access-Control-Allow-Headers", "Content-Type, Authorization");
}

void HttpServer::setupRoutes() {
    // OPTIONS handler for CORS preflight
    server_.Options(".*", [](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        res.status = 204;
    });

    // GET /api/datasets
    server_.Get("/api/datasets", [this](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        try {
            nlohmann::json arr = nlohmann::json::array();
            for (const string& tName : service_.getDatabase().listTables()) {
                shared_ptr<Table> tbl = service_.getDatabase().getTable(tName);
                nlohmann::json tObj;
                tObj["name"] = tName;
                tObj["rows"] = tbl->rowCount();
                tObj["schema"] = tbl->getSchemaJson();
                arr.push_back(tObj);
            }
            res.set_content(arr.dump(2), "application/json");
        } catch (const exception& e) {
            res.status = 500;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // GET /api/datasets/:name
    server_.Get(R"(/api/datasets/([^/]+))", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        string name = req.matches[1];
        try {
            shared_ptr<Table> tbl = service_.getDatabase().getTable(name);
            nlohmann::json tObj;
            tObj["name"] = name;
            tObj["rows"] = tbl->rowCount();
            tObj["schema"] = tbl->getSchemaJson();

            // Preview first 10 rows
            nlohmann::json preview = nlohmann::json::array();
            size_t count = min(size_t(10), tbl->rowCount());
            for (size_t r = 0; r < count; ++r) {
                preview.push_back(tbl->getRowAsJson(r));
            }
            tObj["preview"] = preview;

            res.set_content(tObj.dump(2), "application/json");
        } catch (const exception& e) {
            res.status = 404;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // POST /api/datasets/load
    server_.Post("/api/datasets/load", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        try {
            auto body = nlohmann::json::parse(req.body);
            string name = body["name"].get<string>();
            string filePath = body["filePath"].get<string>();
            service_.loadCSV(name, filePath);
            res.set_content(nlohmann::json({{"status", "success"}, {"message", "Dataset loaded"}}).dump(), "application/json");
        } catch (const exception& e) {
            res.status = 400;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // POST /api/query
    server_.Post("/api/query", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        try {
            auto queryJson = nlohmann::json::parse(req.body);
            // Run asynchronously via ThreadPool
            auto future = pool_.enqueue([this, queryJson]() {
                return service_.executeQuery(queryJson);
            });
            QueryResult qr = future.get();
            res.set_content(qr.toJson().dump(2), "application/json");
        } catch (const exception& e) {
            res.status = 400;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // POST /api/table/:name/rows
    server_.Post(R"(/api/table/([^/]+)/rows)", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        string name = req.matches[1];
        try {
            auto rowJson = nlohmann::json::parse(req.body);
            service_.addRow(name, rowJson);
            res.set_content(nlohmann::json({{"status", "success"}, {"message", "Row inserted"}}).dump(), "application/json");
        } catch (const exception& e) {
            res.status = 400;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // PUT /api/table/:name/rows/:id
    server_.Put(R"(/api/table/([^/]+)/rows/(\d+))", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        string name = req.matches[1];
        size_t rowId = stoul(req.matches[2]);
        try {
            auto updates = nlohmann::json::parse(req.body);
            service_.updateRow(name, rowId, updates);
            res.set_content(nlohmann::json({{"status", "success"}, {"message", "Row updated"}}).dump(), "application/json");
        } catch (const exception& e) {
            res.status = 400;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // DELETE /api/table/:name/rows/:id
    server_.Delete(R"(/api/table/([^/]+)/rows/(\d+))", [this](const httplib::Request& req, httplib::Response& res) {
        setCorsHeaders(res);
        string name = req.matches[1];
        size_t rowId = stoul(req.matches[2]);
        try {
            service_.deleteRow(name, rowId);
            res.set_content(nlohmann::json({{"status", "success"}, {"message", "Row deleted"}}).dump(), "application/json");
        } catch (const exception& e) {
            res.status = 400;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // GET /api/metrics
    server_.Get("/api/metrics", [this](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        auto mJson = service_.getMetrics().getMetricsJson(service_.getCache(), service_.getDatabase());
        res.set_content(mJson.dump(2), "application/json");
    });

    // GET /api/cache/stats
    server_.Get("/api/cache/stats", [this](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        auto s = service_.getCache().getStats();
        res.set_content(s.toJson().dump(2), "application/json");
    });

    // POST /api/cache/clear
    server_.Post("/api/cache/clear", [this](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        service_.getCache().clear();
        res.set_content(nlohmann::json({{"status", "success"}, {"message", "Cache cleared"}}).dump(), "application/json");
    });

    // POST /api/snapshot
    server_.Post("/api/snapshot", [this](const httplib::Request&, httplib::Response& res) {
        setCorsHeaders(res);
        try {
            service_.takeSnapshot("data/snapshot.ldb");
            res.set_content(nlohmann::json({{"status", "success"}, {"message", "Snapshot saved successfully"}}).dump(), "application/json");
        } catch (const exception& e) {
            res.status = 500;
            res.set_content(nlohmann::json({{"error", e.what()}}).dump(), "application/json");
        }
    });

    // Serve Frontend Static Files
    server_.set_mount_point("/", "./frontend");
}

void HttpServer::start() {
    cout << "🚀 [LIMO DB] Server listening on http://localhost:" << port_ << endl;
    cout << "🌐 Open http://localhost:" << port_ << " in your web browser to use the dashboard." << endl;
    server_.listen("0.0.0.0", port_);
}

void HttpServer::stop() {
    server_.stop();
}

} // namespace limodb
