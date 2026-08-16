#pragma once

#include "query_engine.hpp"
#include <list>
#include <unordered_map>
#include <optional>
#include <shared_mutex>
#include <chrono>
#include <memory>
#include <atomic>

using namespace std;

namespace limodb {

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  EVICTION POLICY INTERFACE (Strategy Pattern)
//
//  Decouples the cache container from the eviction algorithm.
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class EvictionPolicy {
public:
    virtual ~EvictionPolicy() = default;

    virtual void onAccess(const string& key) = 0;
    virtual string evict() = 0;
    virtual void onRemove(const string& key) = 0;
    virtual size_t size() const = 0;
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  LRU POLICY: Doubly-linked list + hash map (O(1) access & eviction)
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class LRUPolicy : public EvictionPolicy {
private:
    list<string> order_;                                // front = MRU, back = LRU
    unordered_map<string, list<string>::iterator> map_; // key -> list iterator

public:
    void onAccess(const string& key) override;
    string evict() override;
    void onRemove(const string& key) override;
    size_t size() const override;
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  CACHE STATS
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
struct CacheStats {
    uint64_t hits = 0;
    uint64_t misses = 0;
    uint64_t evictions = 0;
    size_t currentSize = 0;
    size_t maxSize = 0;
    double hitRate = 0.0;

    nlohmann::json toJson() const {
        nlohmann::json j;
        j["hits"] = hits;
        j["misses"] = misses;
        j["evictions"] = evictions;
        j["currentSize"] = currentSize;
        j["maxSize"] = maxSize;
        j["hitRate"] = hitRate;
        return j;
    }
};

// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
//  QUERY CACHE: Result cache with TTL & LRU
// ━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━━
class QueryCache {
private:
    struct CacheEntry {
        QueryResult result;
        chrono::steady_clock::time_point insertedAt;
        chrono::seconds ttl;
    };

    unordered_map<string, CacheEntry> store_;
    unique_ptr<EvictionPolicy> policy_;
    size_t maxSize_;
    chrono::seconds defaultTTL_;
    mutable shared_mutex mutex_;

    atomic<uint64_t> hits_{0};
    atomic<uint64_t> misses_{0};
    atomic<uint64_t> evictions_{0};

public:
    QueryCache(size_t maxSize = 1000, chrono::seconds defaultTTL = chrono::seconds(300));

    optional<QueryResult> get(const string& queryHash);
    void put(const string& queryHash, const QueryResult& result);
    void clear();
    CacheStats getStats() const;

    // Helper: produce a deterministic hash string from a JSON query
    static string hashQuery(const nlohmann::json& query);
};

} // namespace limodb
